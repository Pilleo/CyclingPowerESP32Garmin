#include <unity.h>
#include "../../src/BLECyclingPowerService.h"
#include "MockBleStackAdapter.h"
#include "../../src/Cadence.h" // Needed for updateData signature, though we pass primitives now?
#include <algorithm>
#include <cstring>
// Actually updateData takes primitives now.

MockBleStackAdapter* mockStack;
BLECyclingPowerService* service;

void setUp() {
    mockStack = new MockBleStackAdapter();
    service = new BLECyclingPowerService(*mockStack);
    service->start();
}

void tearDown() {
    delete service;
    delete mockStack;
}

void test_re_advertising_on_disconnect() {
    mockStack->simulateConnect();
    TEST_ASSERT_TRUE(service->isConnected());

    service->updateData({100, 60, 1000});
    mockStack->advertisingStarted = false;

    mockStack->simulateDisconnect();
    TEST_ASSERT_FALSE(service->isConnected());
    TEST_ASSERT_TRUE(mockStack->advertisingStarted);
}

void test_battery_level_update() {
    // 1. Connect
    mockStack->simulateConnect();
    
    // 2. Update Data
    service->updateData({200, 90, 2000});
    
    // 3. Assert Battery Level Set and Notified
    // UUID for Battery Level is "2A19"
    TEST_ASSERT_TRUE(mockStack->wasNotified("2A19"));

    std::vector<uint8_t> val = mockStack->getValue("2A19");
    TEST_ASSERT_EQUAL(1, val.size());
    TEST_ASSERT_EQUAL(79, val[0]);
}

void test_power_measurement_notification() {
    // 1. Connect
    mockStack->simulateConnect();

    // 2. Update Data
    uint16_t power = 250;
    uint32_t revs = 100;
    uint16_t timestamp = 5000;
    service->updateData({power, revs, timestamp});

    // 3. Assert Power Measurement Notified
    // UUID for Power Measurement is "2A63"
    TEST_ASSERT_TRUE(mockStack->wasNotified("2A63"));

    std::vector<uint8_t> val = mockStack->getValue("2A63");
    TEST_ASSERT_NOT_EQUAL(0, val.size());
    // We could verify packet content here if we wanted to test BlePacketGenerator integration
}

void test_power_feature_reports_single_sensor_with_wheel_and_crank_data() {
    const std::vector<uint8_t> value = mockStack->getValue("2A65");
    const uint8_t expected[] = {0x0C, 0x00, 0x10, 0x00};

    TEST_ASSERT_EQUAL(sizeof(expected), value.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, value.data(), sizeof(expected));
}

void test_cps_control_point_sets_cumulative_wheel_value() {
    const auto* controlPoint = mockStack->findCharacteristic("1818", "2A66");
    TEST_ASSERT_NOT_NULL(controlPoint);
    TEST_ASSERT_EQUAL_UINT32(IBleStackAdapter::PROP_WRITE | IBleStackAdapter::PROP_INDICATE,
                             controlPoint->properties);

    mockStack->simulateConnect();
    service->updateData({250, 10, 1024});
    const uint8_t request[] = {0x01, 0x64, 0x00, 0x00, 0x00};
    mockStack->simulateWrite("2A66", request, sizeof(request));
    const uint8_t expectedResponse[] = {0x20, 0x01, 0x01};
    const auto response = mockStack->getValue("2A66");
    TEST_ASSERT_TRUE(mockStack->wasIndicated("2A66"));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expectedResponse, response.data(), 3);

    service->updateData({250, 11, 2048});
    const auto measurement = mockStack->getValue("2A63");
    const uint32_t wheelRevs = static_cast<uint32_t>(measurement[4]) |
                               (static_cast<uint32_t>(measurement[5]) << 8U) |
                               (static_cast<uint32_t>(measurement[6]) << 16U) |
                               (static_cast<uint32_t>(measurement[7]) << 24U);
    TEST_ASSERT_EQUAL_UINT32(103, wheelRevs);
}

void test_csc_service_is_discoverable_and_configured() {
    TEST_ASSERT_NOT_EQUAL(
        mockStack->createdServices.end(),
        std::find(mockStack->createdServices.begin(),
                  mockStack->createdServices.end(), "1816"));
    TEST_ASSERT_NOT_EQUAL(
        mockStack->advertisedServices.end(),
        std::find(mockStack->advertisedServices.begin(),
                  mockStack->advertisedServices.end(), "1816"));

    const auto* measurement = mockStack->findCharacteristic("1816", "2A5B");
    const auto* feature = mockStack->findCharacteristic("1816", "2A5C");
    const auto* location = mockStack->findCharacteristic("1816", "2A5D");
    const auto* controlPoint = mockStack->findCharacteristic("1816", "2A55");

    TEST_ASSERT_NOT_NULL(measurement);
    TEST_ASSERT_EQUAL_UINT32(IBleStackAdapter::PROP_NOTIFY,
                             measurement->properties);
    TEST_ASSERT_NOT_NULL(feature);
    TEST_ASSERT_EQUAL_UINT32(IBleStackAdapter::PROP_READ, feature->properties);
    const uint8_t expectedFeature[] = {0x03, 0x00};
    TEST_ASSERT_EQUAL(sizeof(expectedFeature), feature->value.size());
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expectedFeature, feature->value.data(),
                                 sizeof(expectedFeature));
    TEST_ASSERT_NOT_NULL(location);
    TEST_ASSERT_EQUAL_UINT32(IBleStackAdapter::PROP_READ, location->properties);
    TEST_ASSERT_NOT_NULL(controlPoint);
    TEST_ASSERT_EQUAL_UINT32(0x22, controlPoint->properties);
}

void test_advertises_speed_and_cadence_sensor_appearance() {
    TEST_ASSERT_EQUAL_HEX16(0x0485, mockStack->appearance);
}

void test_update_notifies_power_and_csc_measurements() {
    mockStack->simulateConnect();
    service->updateData({250, 100, 5000});

    TEST_ASSERT_TRUE(mockStack->wasNotified("2A63"));
    TEST_ASSERT_TRUE(mockStack->wasNotified("2A5B"));
}

void test_csc_control_point_sets_cumulative_wheel_value() {
    mockStack->simulateConnect();
    service->updateData({250, 10, 1024});
    const uint8_t request[] = {0x01, 0x64, 0x00, 0x00, 0x00};
    mockStack->simulateWrite("2A55", request, sizeof(request));
    const uint8_t expectedResponse[] = {0x10, 0x01, 0x01};
    const auto response = mockStack->getValue("2A55");
    TEST_ASSERT_TRUE(mockStack->wasIndicated("2A55"));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expectedResponse, response.data(), 3);
    service->updateData({250, 11, 2048});
    const auto measurement = mockStack->getValue("2A5B");
    uint32_t wheelRevs = 0;
    std::memcpy(&wheelRevs, measurement.data() + 1, sizeof(wheelRevs));
    TEST_ASSERT_EQUAL_UINT32(103, wheelRevs);
}

void test_on_connect_does_not_restart_advertising() {
    mockStack->advertisingStarted = false;
    mockStack->simulateConnect();
    TEST_ASSERT_TRUE(service->isConnected());
    TEST_ASSERT_FALSE(mockStack->advertisingStarted);
}

void test_battery_level_notified_once_per_connection() {
    mockStack->simulateConnect();
    service->updateData({200, 90, 2000});
    TEST_ASSERT_TRUE(mockStack->wasNotified("2A19"));

    mockStack->clearNotifications();
    service->updateData({200, 91, 3000});
    TEST_ASSERT_FALSE(mockStack->wasNotified("2A19"));

    mockStack->simulateDisconnect();
    mockStack->simulateConnect();
    service->updateData({200, 92, 4000});
    TEST_ASSERT_TRUE(mockStack->wasNotified("2A19"));
}

void test_cps_and_csc_share_canonical_wheel_odometer_offset() {
    mockStack->simulateConnect();
    service->updateData({250, 10, 1024});

    const uint8_t cpsRequest[] = {0x01, 0x64, 0x00, 0x00, 0x00};
    mockStack->simulateWrite("2A66", cpsRequest, sizeof(cpsRequest));
    service->updateData({250, 11, 2048});

    const auto cscMeasurement = mockStack->getValue("2A5B");
    uint32_t cscWheelRevs = 0;
    std::memcpy(&cscWheelRevs, cscMeasurement.data() + 1, sizeof(cscWheelRevs));
    TEST_ASSERT_EQUAL_UINT32(103, cscWheelRevs);

    const uint8_t scRequest[] = {0x01, 0xC8, 0x00, 0x00, 0x00};
    mockStack->simulateWrite("2A55", scRequest, sizeof(scRequest));
    service->updateData({250, 12, 3072});

    const auto cpsMeasurement = mockStack->getValue("2A63");
    uint32_t cpsWheelRevs = 0;
    std::memcpy(&cpsWheelRevs, cpsMeasurement.data() + 4, sizeof(cpsWheelRevs));
    TEST_ASSERT_EQUAL_UINT32(203, cpsWheelRevs);
}

int main(int argc, char **argv) {
    UNITY_BEGIN();
    RUN_TEST(test_re_advertising_on_disconnect);
    RUN_TEST(test_battery_level_update);
    RUN_TEST(test_power_measurement_notification);
    RUN_TEST(test_power_feature_reports_single_sensor_with_wheel_and_crank_data);
    RUN_TEST(test_cps_control_point_sets_cumulative_wheel_value);
    RUN_TEST(test_csc_service_is_discoverable_and_configured);
    RUN_TEST(test_advertises_speed_and_cadence_sensor_appearance);
    RUN_TEST(test_update_notifies_power_and_csc_measurements);
    RUN_TEST(test_csc_control_point_sets_cumulative_wheel_value);
    RUN_TEST(test_on_connect_does_not_restart_advertising);
    RUN_TEST(test_battery_level_notified_once_per_connection);
    RUN_TEST(test_cps_and_csc_share_canonical_wheel_odometer_offset);
    return UNITY_END();
}
