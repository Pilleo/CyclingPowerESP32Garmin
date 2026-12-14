# CyclingPowerGarmin

**CyclingPowerGarmin** is an ESP32 firmware that turns a 16-step motorized exercise bike (advertised as `CX6`) into a BLE cycling power meter compatible with Garmin watches and other BLE Cycling Power Profile (CPP) receivers. Instead of implementing Fitness Machine Service (FTMS), it exposes standard Cycling Power Service (`0x1818`), Cycling Speed and Cadence Service (`0x1816`), and Battery Service (`0x180F`). Power in Watts is estimated from **Cadence (RPM)** and **Resistance Level (1–16)** using a lookup table, and all sensor inputs are read through a single-threaded polling loop.

## Scope & Limitations

* **Read-Only Telemetry:** Publishes power, crank cadence, and virtual speed; does not implement FTMS or actuate trainer resistance (ERG/SIM).
* **Static Battery Placeholder:** Battery Service (`0x180F`, characteristic `0x2A19`) reports a hardcoded `79%` (read and notified once per connection); there is no battery voltage sensing.
* **Open-Loop Resistance Tracking:** Resistance level resets to `1` on power-on or wake from 15-minute idle deep sleep (`CADENCE_SLEEP_TIMEOUT_MS`) until the resistance motor reaches the minimum limit switch (`GPIO 18`).
* **Single Central Connection:** Advertising stops while connected and resumes on disconnect (`BLECyclingPowerService`).

## Architecture & Design

In each iteration of `BikeComputer::update()`, `Cadence::poll()` and `ResistanceLevel::poll()` sample the bike's reed/Hall cadence switch and motorized optical resistance encoder, `Power::calculate()` estimates Watts, and every `510 ms` (`TIME_PERIOD_FOR_SENDING_DATA`) a single `CyclingTelemetry` snapshot is sent to `BLECyclingPowerService::updateData()` while `StatusLed` blinks at the current cadence. Hardware calls and the BLE stack are injected via interfaces (`ISystemWrapper`, `IBleService`, `IBleStackAdapter`) so core logic runs in native host tests, and stateful transitions use C++17 exhaustive state machines (`std::variant` via [src/StateMachine.h](src/StateMachine.h) and enum `switch` checks enforced with `-Werror=switch`).

### Key Components

* **`BikeComputer`** ([src/BikeComputer.h](src/BikeComputer.h)): Coordinates sensor polling, status LED updates, `510 ms` telemetry dispatch, and deep-sleep entry after 15 minutes of inactivity.
* **`Cadence` & `CadenceModel`** ([src/Cadence.h](src/Cadence.h), [src/CadenceModel.h](src/CadenceModel.h)): Counts falling-edge crank pulses with debouncing, natural coasting decay down to a 5 s stop timeout, and sleep-ready state detection.
* **`ResistanceLevel` & `ResistanceModel`** ([src/ResistanceLevel.h](src/ResistanceLevel.h), [src/ResistanceModel.h](src/ResistanceModel.h)): Tracks resistance levels `1–16` by polling 4 signals from the trainer's resistance motor and optical position sensor (`Forward`, `Backward`, `Position`, `Limit`).
* **`Power`** ([src/Power.h](src/Power.h), [src/Power.cpp](src/Power.cpp)): Estimates Watts from discrete resistance levels (`1–16`, clamped at bounds) and cadence using **1D linear interpolation across fractional cadence** (`0 W` below `10` RPM, flat `20` RPM table row for `10–20` RPM, `20–100` RPM LUT, and `+2 W/RPM` extrapolation above `100` RPM).
* **`BLECyclingPowerService` & `CpsControlPoint`** ([src/BLECyclingPowerService.h](src/BLECyclingPowerService.h), [src/CpsControlPoint.h](src/CpsControlPoint.h)): Exposes Cycling Power (`0x1818`, including `0x2A66` Control Point), Cycling Speed and Cadence (`0x1816`, including `0x2A55` Control Point), and Battery (`0x180F`) services from one `CyclingTelemetry` snapshot ([src/CyclingTelemetry.h](src/CyclingTelemetry.h)) and one shared modulo-$2^{32}$ wheel odometer (`Set Cumulative Value` supported on both Control Points).
  * Uses **`BlePacketGenerator`** ([src/BlePacketGenerator.h](src/BlePacketGenerator.h)) and **`CscPacketGenerator`** ([src/CscPacketGenerator.h](src/CscPacketGenerator.h)) to pack CPS (`0x2A63`) and CSC (`0x2A5B`) measurement payloads.
* **`StatusLed`** ([src/StatusLed.h](src/StatusLed.h)): Drives the status LED on `GPIO 27` at a rate proportional to cadence.
* **`IBleService` & `IBleStackAdapter`** ([src/IBleService.h](src/IBleService.h), [src/IBleStackAdapter.h](src/IBleStackAdapter.h)): Abstract the BLE service and stack.
  * **`NimBleStackAdapter`** ([src/NimBleStackAdapter.h](src/NimBleStackAdapter.h)): Concrete ESP32 adapter wrapping `NimBLE-Arduino`.
  * **`MockBleService` & `MockBleStackAdapter`** ([test/common/MockBleService.h](test/common/MockBleService.h), [test/test_ble_protocol/MockBleStackAdapter.h](test/test_ble_protocol/MockBleStackAdapter.h)): Test doubles for native unit and protocol tests.
* **`ISystemWrapper`** ([src/SystemWrapper.h](src/SystemWrapper.h)): Abstracts `millis`, `digitalRead`, `digitalWrite`, `pinMode`, and `enterDeepSleep`.
  * **`ArduinoSystemWrapper`** ([src/SystemWrapper.h](src/SystemWrapper.h)): Concrete ESP32 implementation.
  * **`MockSystemWrapper`** ([test/common/MockSystemWrapper.h](test/common/MockSystemWrapper.h)): Native test mock simulating time, pin states (defaulting unset pins HIGH), and deep-sleep calls.

## Hardware Configuration

The project targets an **ESP32** configured for `lolin32_lite` in [platformio.ini](platformio.ini).

### Pinout (Default)

Pin constants are defined in [src/config.h](src/config.h) and wired into `BikeComputerConfig` ([src/BikeComputer.h](src/BikeComputer.h)) in [src/CyclingPowerGarmin.cpp](src/CyclingPowerGarmin.cpp). Firmware does **not** call `pinMode()` on any of the five sensor input GPIOs; external pull-up/pull-down circuitry and 3.3 V-compatible logic levels are assumed.

| Component | Pin (GPIO) | Trigger / Polarity | Description |
| :--- | :--- | :--- | :--- |
| **Cadence Sensor** | **15** | Falling edge (`HIGH` -> `LOW`) | Input from crank reed/Hall switch; also ESP32 strapping pin. |
| **Resistance Back** | **4** | Active `HIGH` | Input from resistance motor signaling decreasing resistance. |
| **Resistance Fwd** | **19** | Active `HIGH` | Input from resistance motor signaling increasing resistance. |
| **Resistance Pos** | **23** | Both edges (`CHANGE`) | Input from optical encoder pulsing as the resistance mechanism moves. |
| **Resistance Limit** | **18** | Active `HIGH` | Input from minimum-limit switch resetting level to `1` when not moving forward. |
| **LED** | **27** | Output (`HIGH`/`LOW`) | Status LED blinking based on cadence RPM. |
| **Wakeup** | **15** | Inverse of sleep-entry state (`ext0`) | Deep sleep wakeup source tied to `PIN_CADENCE`. |

## BLE Compatibility & Virtual Speed

### BLE Compatibility

* **BLE Stack:** Uses `h2zero/NimBLE-Arduino@^2.6.0` (configured in [platformio.ini](platformio.ini)).
* **Device Name & Pairing:** Advertises as `CX6` (`BLE_DEVICE_NAME` in [src/config.h](src/config.h)) with Cycling Speed and Cadence appearance (`0x0485`). Garmin receivers typically pair the peripheral as a single power meter and read wheel speed from CPS (`0x1818`).
* **Control Point (`0x2A66`) Requirement:** On Garmin Fenix 7 (firmware 26.09), exposing CPS Wheel Revolution Data without Cycling Power Control Point (`0x2A66`) displayed `--` for speed. Implementing `0x2A66` `Set Cumulative Value` (while keeping crank counters and timestamps intact) restored live speed, saved speed, distance, and auto-pause behavior. Both `0x2A66` (CPS) and `0x2A55` (CSC) share one modulo-$2^{32}$ wheel revolution offset.

### Virtual Speed

Virtual speed is derived from crank cadence, a fixed firmware gear ratio (`WHEEL_REVOLUTIONS_PER_CRANK_REVOLUTION = 3` in [src/config.h](src/config.h)), and the wheel circumference configured **on the receiver**:

```text
speed_kmh = cadence_rpm × 3 × circumference_m × 0.06
```

With a receiver wheel circumference of `2100 mm` (`2.1 m`), this yields `11.34 km/h` at `30` RPM, `22.68 km/h` at `60` RPM, and `34.02 km/h` at `90` RPM. When pedaling stops, cadence decays until `CADENCE_STOP_TIMEOUT_MS` (`5 s` in [src/CadenceModel.h](src/CadenceModel.h)), allowing receiver auto-pause to trigger. Adjust the receiver's wheel circumference or `WHEEL_REVOLUTIONS_PER_CRANK_REVOLUTION` to scale reported speed.

## Development, Build, and Pairing

### Prerequisites

* **PlatformIO Core** (`pio` CLI) for building and testing.
* **Host C++ toolchain** (`g++` and `gcov`) for `pio test -e native`, plus `lcov`/`genhtml` (e.g., `sudo apt install lcov` on Debian/Ubuntu) if generating HTML coverage reports.

### Build, Test, and Upload

```bash
# Run host unit tests (ignores test_embedded and test_embedded_diagnostics)
pio test -e native

# Build ESP32 firmware
pio run -e lolin32_lite

# Run static analysis
pio check -e lolin32_lite --skip-packages

# Upload firmware and open serial monitor (115200 baud)
pio run -t upload -e lolin32_lite
pio run -t monitor -e lolin32_lite

# Run on-device hardware/signal tests (ESP32 connected over USB)
pio test -e test_embedded -f test_embedded
pio test -e test_embedded -f test_embedded_diagnostics
```

See [test/test_embedded/](test/test_embedded/) and [test/test_embedded_diagnostics/](test/test_embedded_diagnostics/) for on-device test suites.

### Pairing and Hardware Testing

1. **Initial Pairing:** Power the ESP32 and add `CX6` as a Power Meter sensor on your Garmin watch or BLE receiver. Set the receiver's wheel circumference to `2100 mm` to match the `22.68 km/h` at `60` RPM example above (or adjust as needed).
2. **Post-Upgrade Re-Pairing:** After flashing firmware that changes BLE GATT services or characteristics, remove and re-add `CX6` on the receiver so it refreshes its GATT cache.
3. **Power-On / Wake Homing:** After a cold boot or 15-minute deep sleep, dial resistance down to the minimum limit switch (`GPIO 18`) once to synchronize the open-loop counter to Level `1`.
4. **USB-Disconnected Movement Tests:** Disconnect USB when testing physical resistance adjustment (powering the ESP32 from the trainer/external 3.3 V–5 V supply instead of USB), as a connected USB cable was observed to interfere with the trainer electronics during resistance changes. Serial diagnostics (`RESISTANCE RUN:` and `RESISTANCE CHANGE:`) are only available when USB serial is attached.

### Coverage Report

Run the native suite and generate an HTML coverage report under `coverage_report/`:

```bash
rm -f coverage.info coverage_filtered.info
pio run -e native -t clean
pio test -e native
lcov --capture --directory .pio/build/native/ --output-file coverage.info
lcov --remove coverage.info '/usr/*' '*/.pio/*' '*/test/*' --output-file coverage_filtered.info
genhtml coverage_filtered.info --output-directory coverage_report
```

If you skip the `lcov --remove` filtering step, pass `coverage.info` directly to `genhtml`.
