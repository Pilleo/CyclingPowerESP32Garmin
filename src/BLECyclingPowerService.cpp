//
// Created by leanid on 26.1.24.
//

#include "BLECyclingPowerService.h"
#include "BlePacketGenerator.h"
#include "CscPacketGenerator.h"
#include "ble_constants.h"
#include "config.h"
#include <array>
#include <optional>

// Service and Characteristic UUIDs
static constexpr const char *BATTERY_SERVICE_UUID_STR = "180F";
static constexpr const char *BATTERY_LEVEL_CHAR_UUID_STR = "2A19";
static constexpr const char *CYCLING_POWER_SERVICE_UUID_STR = "1818";
static constexpr const char *CYCLING_POWER_MEASUREMENT_CHAR_UUID_STR = "2A63";
static constexpr const char *CYCLING_POWER_FEATURE_CHAR_UUID_STR = "2A65";
static constexpr const char *CP_CONTROL_POINT_CHAR_UUID_STR = "2A66";
static constexpr const char *SENSOR_LOCATION_CHAR_UUID_STR = "2A5D";
static constexpr const char *CYCLING_SPEED_CADENCE_SERVICE_UUID_STR = "1816";
static constexpr const char *CSC_MEASUREMENT_CHAR_UUID_STR = "2A5B";
static constexpr const char *CSC_FEATURE_CHAR_UUID_STR = "2A5C";
static constexpr const char *SC_CONTROL_POINT_CHAR_UUID_STR = "2A55";

// Appearance
static constexpr uint16_t APPEARANCE_CYCLING_SPEED_AND_CADENCE = 0x0485;

// Battery level (dummy value for now)
static constexpr uint8_t DUMMY_BATTERY_LEVEL = 79;
static constexpr uint8_t CPS_RESPONSE_CODE = 0x20;
static constexpr uint8_t SC_RESPONSE_CODE = 0x10;

BLECyclingPowerService::BLECyclingPowerService(
    IBleStackAdapter &bleStack) noexcept
    : _bleStack(bleStack) {}

void BLECyclingPowerService::start()
{
  _bleStack.init(BLE_DEVICE_NAME);
  _bleStack.setCallbacks(this);

  setupPowerService();
  setupCscService();
  setupBatteryService();
  setupAdvertising();

  _bleStack.startAdvertising();
}

void BLECyclingPowerService::setupCscService()
{
  _bleStack.createService(CYCLING_SPEED_CADENCE_SERVICE_UUID_STR);

  _cscMeasurementCharacteristic = _bleStack.createCharacteristic(
      CYCLING_SPEED_CADENCE_SERVICE_UUID_STR, CSC_MEASUREMENT_CHAR_UUID_STR,
      IBleStackAdapter::PROP_NOTIFY);
  _cscFeatureCharacteristic = _bleStack.createCharacteristic(
      CYCLING_SPEED_CADENCE_SERVICE_UUID_STR, CSC_FEATURE_CHAR_UUID_STR,
      IBleStackAdapter::PROP_READ);
  constexpr uint16_t cscFeatureValue =
      CSCF_WHEEL_REVOLUTION_DATA_SUPPORTED |
      CSCF_CRANK_REVOLUTION_DATA_SUPPORTED;
  _bleStack.setCharacteristicValue(
      _cscFeatureCharacteristic,
      reinterpret_cast<const uint8_t *>(&cscFeatureValue),
      sizeof(cscFeatureValue));

  _cscSensorLocationCharacteristic = _bleStack.createCharacteristic(
      CYCLING_SPEED_CADENCE_SERVICE_UUID_STR, SENSOR_LOCATION_CHAR_UUID_STR,
      IBleStackAdapter::PROP_READ);
  constexpr uint8_t cscLocation = SENSOR_LOCATION_CHAIN_RING;
  _bleStack.setCharacteristicValue(_cscSensorLocationCharacteristic,
                                   &cscLocation, sizeof(cscLocation));

  _cscControlPointCharacteristic = _bleStack.createCharacteristic(
      CYCLING_SPEED_CADENCE_SERVICE_UUID_STR,
      SC_CONTROL_POINT_CHAR_UUID_STR,
      IBleStackAdapter::PROP_WRITE | IBleStackAdapter::PROP_INDICATE);
  _bleStack.setCharacteristicCallbacks(_cscControlPointCharacteristic, this);

  _bleStack.startService(CYCLING_SPEED_CADENCE_SERVICE_UUID_STR);
}

void BLECyclingPowerService::setupPowerService()
{
  _bleStack.createService(CYCLING_POWER_SERVICE_UUID_STR);

  _powerMeasurementCharacteristic = _bleStack.createCharacteristic(
      CYCLING_POWER_SERVICE_UUID_STR, CYCLING_POWER_MEASUREMENT_CHAR_UUID_STR,
      IBleStackAdapter::PROP_NOTIFY);

  _featureCharacteristic = _bleStack.createCharacteristic(
      CYCLING_POWER_SERVICE_UUID_STR, CYCLING_POWER_FEATURE_CHAR_UUID_STR,
      IBleStackAdapter::PROP_READ);

  constexpr uint32_t powerFeatureVal =
      CPF_CRANK_REVOLUTION_DATA_SUPPORTED |
      CPF_WHEEL_REVOLUTION_DATA_SUPPORTED |
      CPF_DISTRIBUTED_SYSTEM_NOT_SUPPORTED;
  _bleStack.setCharacteristicValue(_featureCharacteristic,
                                   reinterpret_cast<const uint8_t *>(
                                       &powerFeatureVal),
                                   sizeof(powerFeatureVal));

  _sensorLocationCharacteristic = _bleStack.createCharacteristic(
      CYCLING_POWER_SERVICE_UUID_STR, SENSOR_LOCATION_CHAR_UUID_STR,
      IBleStackAdapter::PROP_READ);
  static constexpr uint8_t locVal = SENSOR_LOCATION_CHAIN_RING;
  _bleStack.setCharacteristicValue(_sensorLocationCharacteristic, &locVal,
                                   sizeof(locVal));

  _cpsControlPointCharacteristic = _bleStack.createCharacteristic(
      CYCLING_POWER_SERVICE_UUID_STR, CP_CONTROL_POINT_CHAR_UUID_STR,
      IBleStackAdapter::PROP_WRITE | IBleStackAdapter::PROP_INDICATE);
  _bleStack.setCharacteristicCallbacks(_cpsControlPointCharacteristic, this);

  _bleStack.startService(CYCLING_POWER_SERVICE_UUID_STR);
}

void BLECyclingPowerService::setupBatteryService()
{
  _bleStack.createService(BATTERY_SERVICE_UUID_STR);
  _batteryLevelCharacteristic = _bleStack.createCharacteristic(
      BATTERY_SERVICE_UUID_STR, BATTERY_LEVEL_CHAR_UUID_STR,
      IBleStackAdapter::PROP_READ | IBleStackAdapter::PROP_NOTIFY);
  _bleStack.setCharacteristicValue(_batteryLevelCharacteristic,
                                   DUMMY_BATTERY_LEVEL);
  _bleStack.startService(BATTERY_SERVICE_UUID_STR);
}

void BLECyclingPowerService::setupAdvertising() const
{
  _bleStack.addServiceToAdvertising(CYCLING_POWER_SERVICE_UUID_STR);
  _bleStack.addServiceToAdvertising(CYCLING_SPEED_CADENCE_SERVICE_UUID_STR);
  _bleStack.addServiceToAdvertising(BATTERY_SERVICE_UUID_STR);
  _bleStack.setAppearance(APPEARANCE_CYCLING_SPEED_AND_CADENCE);
}

void BLECyclingPowerService::updateData(const CyclingTelemetry& telemetry)
{
  BleConnectionState state =
      _connectionState.load(std::memory_order_relaxed);
  bool shouldNotifyBattery = false;
  switch (state)
  {
  case BleConnectionState::Advertising:
    return;
  case BleConnectionState::ConnectedPendingBattery:
    if (_connectionState.compare_exchange_strong(
            state, BleConnectionState::ConnectedStreaming,
            std::memory_order_relaxed))
    {
      shouldNotifyBattery = true;
    }
    else if (state == BleConnectionState::Advertising)
    {
      return;
    }
    break;
  case BleConnectionState::ConnectedStreaming:
    break;
  }

  std::array<uint8_t, BlePacketGenerator::MAX_PACKET_SIZE> payload;

  const uint32_t baseWheelRevolutions =
      telemetry.crankRevolutions * WHEEL_REVOLUTIONS_PER_CRANK_REVOLUTION;
  _lastBaseWheelRevolutions.store(baseWheelRevolutions,
                                  std::memory_order_relaxed);
  const uint32_t wheelRevolutions =
      _wheelControlPoint.apply(baseWheelRevolutions);

  // Generate and notify for the Cycling Power Service (Power + Cadence)
  const size_t cppPacketSize = BlePacketGenerator::generatePacketFromWheelRevs(
      telemetry.powerWatts, wheelRevolutions, telemetry.crankRevolutions,
      telemetry.crankEventTime1024, payload.data());

  _bleStack.setCharacteristicValue(_powerMeasurementCharacteristic,
                                   payload.data(), cppPacketSize);
  _bleStack.notify(_powerMeasurementCharacteristic);

  std::array<uint8_t, CscPacketGenerator::MAX_PACKET_SIZE> cscPayload{};
  const size_t cscPacketSize = CscPacketGenerator::generatePacketFromCounts(
      wheelRevolutions, telemetry.crankEventTime1024,
      static_cast<uint16_t>(telemetry.crankRevolutions),
      telemetry.crankEventTime1024,
      cscPayload.data());
  _bleStack.setCharacteristicValue(_cscMeasurementCharacteristic,
                                   cscPayload.data(), cscPacketSize);
  _bleStack.notify(_cscMeasurementCharacteristic);

  if (shouldNotifyBattery)
  {
    _bleStack.setCharacteristicValue(_batteryLevelCharacteristic,
                                     DUMMY_BATTERY_LEVEL);
    _bleStack.notify(_batteryLevelCharacteristic);
  }
}

auto BLECyclingPowerService::isConnected() -> bool
{
  switch (_connectionState.load(std::memory_order_relaxed))
  {
  case BleConnectionState::Advertising:
    return false;
  case BleConnectionState::ConnectedPendingBattery:
  case BleConnectionState::ConnectedStreaming:
    return true;
  }
  return false;
}

void BLECyclingPowerService::onConnect()
{
  _connectionState.store(BleConnectionState::ConnectedPendingBattery,
                         std::memory_order_relaxed);
}

void BLECyclingPowerService::onDisconnect()
{
  _connectionState.store(BleConnectionState::Advertising,
                         std::memory_order_relaxed);
  // Restart advertising to be discoverable again after disconnect.
  _bleStack.startAdvertising();
}

void BLECyclingPowerService::onWrite(void *handle, const uint8_t *data,
                                     size_t length)
{
  if (data == nullptr || length == 0)
  {
    return;
  }

  enum class ControlPointChannel : uint8_t { CyclingPower, SpeedAndCadence };
  std::optional<ControlPointChannel> channel;
  if (handle == _cpsControlPointCharacteristic)
  {
    channel = ControlPointChannel::CyclingPower;
  }
  else if (handle == _cscControlPointCharacteristic)
  {
    channel = ControlPointChannel::SpeedAndCadence;
  }
  if (!channel.has_value())
  {
    return;
  }

  uint8_t responseCode = CPS_RESPONSE_CODE;
  switch (*channel)
  {
  case ControlPointChannel::CyclingPower:
    responseCode = CPS_RESPONSE_CODE;
    break;
  case ControlPointChannel::SpeedAndCadence:
    responseCode = SC_RESPONSE_CODE;
    break;
  }

  const CpsControlPointResponse response = _wheelControlPoint.write(
      data, length, _lastBaseWheelRevolutions.load(std::memory_order_relaxed),
      responseCode);
  _bleStack.setCharacteristicValue(handle, response.bytes,
                                   sizeof(response.bytes));
  _bleStack.indicate(handle);
}
