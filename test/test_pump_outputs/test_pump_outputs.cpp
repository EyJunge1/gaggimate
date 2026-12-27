#include <unity.h>
#include <cmath>
#include <cstring>
#include <memory>
#include "peripherals/PressureTiming.h"
#define PRESSURESENSOR_H
struct PressureSensor {
    bool consumeAverage() { return true; }
    float getAveragedPressure() { return 0; }
    float getSampleTime() { return 0.02f; }
};
#define ESP_LOGV(...)
#define ESP_LOGI(...)
#define xTaskCreate(...)
#define xTaskDelayUntil(...)
using xTaskHandle = void *;
using TickType_t = unsigned;
static unsigned xTaskGetTickCount() { return 0; }
static int64_t esp_timer_get_time() { return 20000; }
#include "SimpleKalmanFilter/SimpleKalmanFilter.cpp"
#include <algorithm>
#define private public
#include "peripherals/DimmedPump.h"
#undef private
#include "PressureController/PressureController.cpp"
#include "peripherals/DimmedPump.cpp"

void setUp() {}
void tearDown() {}
void addon_requires_dimming() {
    TEST_ASSERT_FALSE(supportsGearpumpAddon(false, 0x26));
    TEST_ASSERT_FALSE(supportsGearpumpAddon(true, 0x25));
    TEST_ASSERT_TRUE(supportsGearpumpAddon(true, 0x26));
}
void initial_pressure_and_status() {
    alignas(DimmedPump) unsigned char storage[sizeof(DimmedPump)];
    std::memset(storage, 0x55, sizeof(storage));
    PressureSensor sensor;
    auto *pump = new (storage) DimmedPump(1, 2, &sensor, PressureControlRate::Hz50);
    TEST_ASSERT_EQUAL_FLOAT(0, pump->_pressureController._previousPressure);
    Pump &base = *pump;
    base.setPower(60);
    TEST_ASSERT_EQUAL_FLOAT(60, base.getPowerTarget());
    pump->~DimmedPump();
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(addon_requires_dimming);
    RUN_TEST(initial_pressure_and_status);
    return UNITY_END();
}
