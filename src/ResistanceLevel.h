#ifndef RESISTANCE_LEVEL_H
#define RESISTANCE_LEVEL_H

#include "SystemWrapper.h"
#include "ResistanceModel.h"
#include "StateMachine.h"
#include <cstdint>
#include <optional>

struct ResistanceLevelPins {
  const uint8_t backwards;
  const uint8_t limit;
  const uint8_t position;
  const uint8_t forwards;
};

auto classifyResistanceDirection(bool forwardActive,
                                 bool backwardActive) -> ResistanceDirection;

struct ResistanceRunDiagnostics {
  ResistanceDirection direction = ResistanceDirection::Stopped;
  uint16_t startCounter = 0;
  uint16_t endCounter = 0;
  uint32_t observedEdges = 0;
  uint32_t invalidDirectionSamples = 0;
  uint32_t stoppedSamplesDuringRun = 0;
  uint32_t maxPollGapMs = 0;
  uint32_t minimumAcceptedEdgeIntervalMs = 0;
};

class ResistanceLevel {
public:
  explicit ResistanceLevel(const ResistanceLevelPins &pins,
                           ISystemWrapper &sys) noexcept;

  void begin(); // Initialize hardware state

  auto getLevel() const -> uint8_t;

  auto getPositionChangeCounter() const -> uint16_t;

  auto level() const -> uint8_t; // // Wrapper returns level
  /**
   * @brief Polling Driver.
   * Reads all resistance pins and triggers events if edges are detected.
   */
  void poll();

  auto takeCompletedRunDiagnostics(ResistanceRunDiagnostics &diagnostics)
      -> bool;

  /**
   * @brief Triggered when the position sensor detects an edge (pulse).
   * Handles debouncing, direction logic, and counter updates.
   *
   * @param timestampMs Current time in milliseconds.
   * @param isMovingForward True if the Forward pin signals movement.
   * @param isMovingBack True if the Backward pin signals movement.
   */
  void onPositionPulse(uint32_t timestampMs, bool isMovingForward,
                       bool isMovingBack);

  /**
   * @brief Triggered when the limit switch is active and movement is not
   * forward. Resets calibration.
   */
  void onLimitReset();

private:
  ISystemWrapper &sys;
  const uint8_t limitPin;
  const uint8_t backwardsPin;
  const uint8_t positionPin;
  const uint8_t forwardsPin;

  bool oldPositionState;

  uint8_t currentLevel;
  uint32_t lastPulseTimestamp;
  bool prevDirectionWasForward;
  uint16_t positionChangeCounter;
  ResistanceModelState _model{};

  struct DiagnosticIdle {};

  struct DiagnosticActiveData {
    ResistanceRunDiagnostics run{};
    std::optional<uint32_t> lastObservedEdgeTimeMs;
  };

  struct DiagnosticMoving {
    DiagnosticActiveData active{};
  };

  struct DiagnosticStopping {
    DiagnosticActiveData active{};
    uint32_t stopStartedTimeMs = 0;
    uint32_t pendingStoppedSamples = 0;
  };

  using DiagnosticRunState =
      std::variant<DiagnosticIdle, DiagnosticMoving, DiagnosticStopping>;

  DiagnosticRunState _diagnosticState{DiagnosticIdle{}};
  std::optional<ResistanceRunDiagnostics> _completedRun;
  std::optional<uint32_t> _lastPollTimeMs;

  void updateRunDiagnostics(ResistanceDirection direction, uint32_t nowMs,
                            uint32_t pollGapMs);
  void recordObservedEdge(uint32_t nowMs);

  static constexpr uint8_t MIN_LEVEL = 1;
  static constexpr unsigned long DEBOUNCE_TIME_MS = 8;
  static constexpr unsigned long RUN_STOP_CONFIRMATION_MS = 100;
};

#endif // RESISTANCE_LEVEL_H
