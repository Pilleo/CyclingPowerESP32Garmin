#include "ResistanceLevel.h"

auto classifyResistanceDirection(const bool forwardActive,
                                 const bool backwardActive)
    -> ResistanceDirection {
  if (forwardActive == backwardActive) {
    return forwardActive ? ResistanceDirection::Invalid
                         : ResistanceDirection::Stopped;
  }
  return forwardActive ? ResistanceDirection::Forward
                       : ResistanceDirection::Backward;
}

ResistanceLevel::ResistanceLevel(const ResistanceLevelPins &pins,
                                 ISystemWrapper &sys) noexcept
    : sys(sys), limitPin(pins.limit), backwardsPin(pins.backwards),
      positionPin(pins.position), forwardsPin(pins.forwards),
      oldPositionState(false), currentLevel(MIN_LEVEL), lastPulseTimestamp(0),
      prevDirectionWasForward(true), positionChangeCounter(0) {}

void ResistanceLevel::begin() {
  oldPositionState = (sys.digitalRead(positionPin) != 0);
  _lastPollTimeMs = sys.millis();
}

auto ResistanceLevel::takeCompletedRunDiagnostics(
    ResistanceRunDiagnostics &diagnostics) -> bool {
  if (!_completedRun.has_value()) {
    return false;
  }
  diagnostics = *_completedRun;
  _completedRun.reset();
  return true;
}

void ResistanceLevel::updateRunDiagnostics(
    const ResistanceDirection direction, const uint32_t nowMs,
    const uint32_t pollGapMs) {
  _diagnosticState = match(
      std::move(_diagnosticState),
      [&](DiagnosticIdle) -> DiagnosticRunState {
        switch (direction) {
        case ResistanceDirection::Forward:
        case ResistanceDirection::Backward: {
          DiagnosticActiveData active{};
          active.run.direction = direction;
          active.run.startCounter = positionChangeCounter;
          active.run.maxPollGapMs = pollGapMs;
          return DiagnosticMoving{std::move(active)};
        }
        case ResistanceDirection::Stopped:
        case ResistanceDirection::Invalid:
          return DiagnosticIdle{};
        }
        return DiagnosticIdle{};
      },
      [&](DiagnosticMoving moving) -> DiagnosticRunState {
        switch (direction) {
        case ResistanceDirection::Invalid:
          ++moving.active.run.invalidDirectionSamples;
          return moving;
        case ResistanceDirection::Stopped:
          return DiagnosticStopping{std::move(moving.active), nowMs, 1U};
        case ResistanceDirection::Forward:
        case ResistanceDirection::Backward:
          if (pollGapMs > moving.active.run.maxPollGapMs) {
            moving.active.run.maxPollGapMs = pollGapMs;
          }
          return moving;
        }
        return moving;
      },
      [&](DiagnosticStopping stopping) -> DiagnosticRunState {
        switch (direction) {
        case ResistanceDirection::Invalid:
          ++stopping.active.run.invalidDirectionSamples;
          return stopping;
        case ResistanceDirection::Stopped:
          if (nowMs - stopping.stopStartedTimeMs >= RUN_STOP_CONFIRMATION_MS) {
            stopping.active.run.endCounter = positionChangeCounter;
            _completedRun = stopping.active.run;
            return DiagnosticIdle{};
          }
          ++stopping.pendingStoppedSamples;
          return stopping;
        case ResistanceDirection::Forward:
        case ResistanceDirection::Backward:
          stopping.active.run.stoppedSamplesDuringRun +=
              stopping.pendingStoppedSamples;
          if (pollGapMs > stopping.active.run.maxPollGapMs) {
            stopping.active.run.maxPollGapMs = pollGapMs;
          }
          return DiagnosticMoving{std::move(stopping.active)};
        }
        return stopping;
      });
}

void ResistanceLevel::recordObservedEdge(const uint32_t nowMs) {
  auto recordInto = [&](DiagnosticActiveData &active) {
    ++active.run.observedEdges;
    if (active.lastObservedEdgeTimeMs.has_value()) {
      const uint32_t interval = nowMs - *active.lastObservedEdgeTimeMs;
      if (active.run.minimumAcceptedEdgeIntervalMs == 0 ||
          interval < active.run.minimumAcceptedEdgeIntervalMs) {
        active.run.minimumAcceptedEdgeIntervalMs = interval;
      }
    }
    active.lastObservedEdgeTimeMs = nowMs;
  };

  match(
      _diagnosticState, [](DiagnosticIdle &) {},
      [&](DiagnosticMoving &moving) { recordInto(moving.active); },
      [&](DiagnosticStopping &stopping) { recordInto(stopping.active); });
}

auto ResistanceLevel::level() const -> uint8_t { return getLevel(); }

auto ResistanceLevel::getLevel() const -> uint8_t { return currentLevel; }

auto ResistanceLevel::getPositionChangeCounter() const -> uint16_t {
  return positionChangeCounter;
}

void ResistanceLevel::onLimitReset() {
  _model = reduceResistance(
      _model, {lastPulseTimestamp, ResistanceDirection::Stopped, false, true});
  positionChangeCounter = _model.counter;
  currentLevel = _model.level;
}

void ResistanceLevel::onPositionPulse(const uint32_t timestampMs,
                                      const bool isMovingForward,
                                      const bool isMovingBack) {
  const ResistanceDirection direction =
      classifyResistanceDirection(isMovingForward, isMovingBack);
  _model.counter = positionChangeCounter;
  _model.level = currentLevel;
  _model.lastAcceptedEdgeTimeMs = lastPulseTimestamp;
  _model.lastValidDirection = prevDirectionWasForward
                                  ? ResistanceDirection::Forward
                                  : ResistanceDirection::Backward;
  _model = reduceResistance(_model, {timestampMs, direction, true, false});
  positionChangeCounter = _model.counter;
  currentLevel = _model.level;
  lastPulseTimestamp = _model.lastAcceptedEdgeTimeMs;
  prevDirectionWasForward =
      _model.lastValidDirection == ResistanceDirection::Forward;
}

void ResistanceLevel::poll() {
  // Was update()
  // 1. Read Inputs
  const bool pinBackRaw = (sys.digitalRead(backwardsPin) != 0);
  const bool pinForwardRaw = (sys.digitalRead(forwardsPin) != 0);
  const bool pinPosition = (sys.digitalRead(positionPin) != 0);
  const bool limitActive = (sys.digitalRead(limitPin) != 0);

  const uint32_t now = sys.millis();
  const uint32_t pollGapMs =
      _lastPollTimeMs.has_value() ? (now - *_lastPollTimeMs) : 0;
  _lastPollTimeMs = now;

  // Derived Direction States
  const bool isMovingBack = pinBackRaw && !pinForwardRaw;
  const bool isMovingForward = pinForwardRaw && !pinBackRaw;
  const ResistanceDirection direction =
      classifyResistanceDirection(pinForwardRaw, pinBackRaw);
  updateRunDiagnostics(direction, now, pollGapMs);

  // 2. Handle Limit Reset
  if (!isMovingForward && limitActive) {
    onLimitReset();
  }

  // 3. Detect Edge
  if (pinPosition != oldPositionState) {
    oldPositionState = pinPosition;
    const bool acceptedEdge = now - lastPulseTimestamp > DEBOUNCE_TIME_MS;
    onPositionPulse(now, isMovingForward, isMovingBack);
    if (acceptedEdge) {
      recordObservedEdge(now);
    }
  }
}
