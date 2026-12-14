#ifndef RESISTANCE_MODEL_H
#define RESISTANCE_MODEL_H

#include <cstdint>

enum class ResistanceDirection : uint8_t {
  Stopped,
  Forward,
  Backward,
  Invalid
};

struct ResistanceModelState {
  uint16_t counter = 0;
  uint8_t level = 1;
  uint32_t lastAcceptedEdgeTimeMs = 0;
  ResistanceDirection lastValidDirection = ResistanceDirection::Forward;
};

struct ResistanceEvent {
  uint32_t timestampMs;
  ResistanceDirection direction;
  bool positionEdge;
  bool minimumLimitActive;
};

namespace resistance_model_detail {
struct LevelRange {
  uint16_t minimum;
  uint16_t maximum;
  uint8_t level;
};

// Calibrated optical encoder pulse-counter bands per resistance level (1-16).
// Gaps between bands intentionally latch previousLevel to prevent oscillation.
constexpr LevelRange LEVEL_RANGES[] = {
    {0, 29, 1},      {170, 190, 2}, {281, 308, 3}, {360, 374, 4},
    {411, 429, 5},   {461, 476, 6}, {501, 519, 7}, {531, 549, 8},
    {561, 575, 9},   {591, 601, 10},{611, 627, 11},{631, 641, 12},
    {653, 661, 13},  {666, 679, 14},{681, 690, 15},{692, 65535, 16}};

// Edges arriving <= 8 ms after the previous accepted edge are rejected as bounce.
constexpr uint32_t DEBOUNCE_TIME_MS = 8;
// Active motor movement expects edges < 50 ms apart.
constexpr uint32_t MOVEMENT_TIMEOUT_MS = 50;
// Edges > 1700 ms apart start a new movement burst immediately; edges inside
// [50, 1700] ms advance lastAcceptedEdgeTimeMs without changing counter (dead zone).
constexpr uint32_t PAUSE_TIMEOUT_MS = 1700;

enum class EdgeTiming : uint8_t {
  Bounce,
  ActiveMovement,
  DeadZone,
  LongPause
};

constexpr auto classifyEdgeTiming(const uint32_t sampleTimeMs) -> EdgeTiming {
  if (sampleTimeMs <= DEBOUNCE_TIME_MS) {
    return EdgeTiming::Bounce;
  }
  if (sampleTimeMs < MOVEMENT_TIMEOUT_MS) {
    return EdgeTiming::ActiveMovement;
  }
  if (sampleTimeMs > PAUSE_TIMEOUT_MS) {
    return EdgeTiming::LongPause;
  }
  return EdgeTiming::DeadZone;
}

inline auto levelForCounter(const uint16_t counter,
                            const uint8_t previousLevel) -> uint8_t {
  for (const auto &range : LEVEL_RANGES) {
    if (counter >= range.minimum && counter <= range.maximum) {
      return range.level;
    }
  }
  return previousLevel;
}
} // namespace resistance_model_detail

// Reduces active-HIGH forward/backward/limit signals and position edges into resistance state.
inline auto reduceResistance(const ResistanceModelState &current,
                             const ResistanceEvent &event)
    -> ResistanceModelState {
  using namespace resistance_model_detail;
  ResistanceModelState next = current;

  if (event.minimumLimitActive) {
    switch (event.direction) {
    case ResistanceDirection::Forward:
      break;
    case ResistanceDirection::Stopped:
    case ResistanceDirection::Backward:
    case ResistanceDirection::Invalid:
      next.counter = 0;
      next.level = 1;
      break;
    }
  }
  if (!event.positionEdge) {
    return next;
  }

  const EdgeTiming timing =
      classifyEdgeTiming(event.timestampMs - current.lastAcceptedEdgeTimeMs);
  switch (timing) {
  case EdgeTiming::Bounce:
    return next;
  case EdgeTiming::ActiveMovement:
  case EdgeTiming::DeadZone:
  case EdgeTiming::LongPause:
    break;
  }

  next.lastAcceptedEdgeTimeMs = event.timestampMs;

  switch (event.direction) {
  case ResistanceDirection::Forward:
    switch (timing) {
    case EdgeTiming::LongPause:
      ++next.counter;
      break;
    case EdgeTiming::ActiveMovement:
      if (current.lastValidDirection == ResistanceDirection::Forward) {
        ++next.counter;
      }
      break;
    case EdgeTiming::DeadZone:
    case EdgeTiming::Bounce:
      break;
    }
    next.lastValidDirection = ResistanceDirection::Forward;
    break;
  case ResistanceDirection::Backward:
    if (next.counter > 0) {
      switch (timing) {
      case EdgeTiming::LongPause:
        --next.counter;
        break;
      case EdgeTiming::ActiveMovement:
        if (current.lastValidDirection == ResistanceDirection::Backward) {
          --next.counter;
        }
        break;
      case EdgeTiming::DeadZone:
      case EdgeTiming::Bounce:
        break;
      }
    }
    next.lastValidDirection = ResistanceDirection::Backward;
    break;
  case ResistanceDirection::Stopped:
  case ResistanceDirection::Invalid:
    break;
  }

  next.level = levelForCounter(next.counter, next.level);
  return next;
}

#endif // RESISTANCE_MODEL_H
