#ifndef CADENCE_H
#define CADENCE_H

#include <cstdint>
#include "SystemWrapper.h"
#include "CadenceModel.h"

class Cadence {
public:
    explicit Cadence(uint8_t pinn, ISystemWrapper &sys) noexcept;

    void begin(); // Initialize hardware state

    /**
     * @brief Polling Driver.
     * Checks the physical pin state. If a falling-edge pulse is detected, triggers onPulse().
     */
    void poll();

    /**
     * @brief Calculates and returns the current Cadence (RPM).
     * Does NOT read hardware pins. Uses internal state.
     */
    auto cadence() -> float;

    auto reading() -> CadenceReading;

    auto lastTimestamp() const -> uint32_t;

    auto getGattLastCrankRevolutionTimestamp() const -> uint16_t;

    auto totalRevs() const -> uint32_t;

    // Core Logic (Public for Tests)
    void onPulse(uint32_t timestampMs);

private:
    ISystemWrapper &sys;
    const uint8_t pin;
    bool oldState; // Used by poll()
    CadenceModelState _state;
};

#endif //CADENCE_H
