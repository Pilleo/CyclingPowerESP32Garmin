#ifndef BIKECOMPUTER_H
#define BIKECOMPUTER_H

#include <cstdint>
#include "SystemWrapper.h"
#include "Cadence.h"
#include "ResistanceLevel.h"
#include "IBleService.h"
#include "Power.h"
#include "StatusLed.h"
#include "config.h"

struct BikeComputerConfig {
    uint8_t ledPin;
    uint8_t wakeupPin;
    uint8_t cadencePin;
    uint8_t resPositionPin; //This pin is blinking a lot when resistance is changing
    uint8_t resMinLevelLimitPin; //active when resistance is in min state
    uint8_t resBackwardsDirectionIndicatorPin; // supposed to change state rare
    uint8_t resForwardDirectionIndicatorPin; // supposed to change state rare
};

class BikeComputer {
    ISystemWrapper &_sys;
    Cadence &_cadence;
    ResistanceLevel &_resistance;
    IBleService &_bleService;
    BikeComputerConfig _config;
    StatusLed _led;

    unsigned long lastDataSentTimestamp = 0;
    uint16_t currentPower = 0;
    uint8_t lastLevel = 1;

public:
    BikeComputer(ISystemWrapper &sys, Cadence &cad, ResistanceLevel &res, IBleService &ble,
                 BikeComputerConfig config) noexcept
        : _sys(sys), _cadence(cad), _resistance(res), _bleService(ble), _config(config), _led(sys, config.ledPin) {
    }

    void setup() {
        _cadence.begin();
        _resistance.begin();
        _led.setup();
        _bleService.start();
    }

    void update() {
        _cadence.poll();
        _resistance.poll();
        const CadenceReading cadence = _cadence.reading();

#ifndef NATIVE_TEST
        ResistanceRunDiagnostics resistanceRun{};
        if (_resistance.takeCompletedRunDiagnostics(resistanceRun)) {
            char direction = 'B';
            switch (resistanceRun.direction) {
            case ResistanceDirection::Forward:
                direction = 'F';
                break;
            case ResistanceDirection::Backward:
            case ResistanceDirection::Stopped:
            case ResistanceDirection::Invalid:
                direction = 'B';
                break;
            }
            Serial.print("RESISTANCE RUN: dir=");
            Serial.print(direction);
            Serial.print(" start=");
            Serial.print(resistanceRun.startCounter);
            Serial.print(" end=");
            Serial.print(resistanceRun.endCounter);
            Serial.print(" edges=");
            Serial.print(resistanceRun.observedEdges);
            Serial.print(" invalid=");
            Serial.print(resistanceRun.invalidDirectionSamples);
            Serial.print(" stopped=");
            Serial.print(resistanceRun.stoppedSamplesDuringRun);
            Serial.print(" maxPollGapMs=");
            Serial.print(resistanceRun.maxPollGapMs);
            Serial.print(" minEdgeMs=");
            Serial.println(resistanceRun.minimumAcceptedEdgeIntervalMs);
        }
#endif

        _led.update(cadence.rpm);

        const unsigned long ms = _sys.millis();
        const uint8_t l = _resistance.level();
        if (lastLevel != l) {
#ifndef NATIVE_TEST
            // Print Level and the raw Counter value to help debug
            Serial.print("RESISTANCE CHANGE: Level ");
            Serial.print(l);
            Serial.print(" (Raw Counter: ");
            Serial.print(_resistance.getPositionChangeCounter());
            Serial.println(")");
#endif
            lastLevel = l;
        }

        currentPower = Power::calculate({l, cadence.rpm});

        const unsigned long periodSinceLastTransaction = ms - lastDataSentTimestamp;

        if (periodSinceLastTransaction >= TIME_PERIOD_FOR_SENDING_DATA) {
            switch (cadence.phase) {
            case CadencePhase::Starting:
            case CadencePhase::Moving:
            case CadencePhase::Coasting:
            case CadencePhase::Stopped:
                _bleService.updateData({currentPower,
                                        cadence.totalCrankRevolutions,
                                        cadence.lastCrankEventTime1024});
                lastDataSentTimestamp = ms;
                break;
            case CadencePhase::SleepReady: {
                const bool cadenceState = _sys.digitalRead(_config.wakeupPin) != 0;
                _sys.enterDeepSleep(_config.wakeupPin, static_cast<int>(!cadenceState));
                break;
            }
            }
        }
    }
};

#endif //BIKECOMPUTER_H
