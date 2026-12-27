#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <unity.h>
static std::function<void()> pauseCycle;
#include "peripherals/PressureTiming.h"
#include <cmath>
#include <cstring>
#include <memory>
#define PRESSURESENSOR_H
struct PressureSensor {
    bool hasRecentSample() const { return true; }
    bool consumeAverage() {
        if (pauseCycle)
            pauseCycle();
        return true;
    }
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

#define vTaskDelay(...)
#define pinMode(...)
static int pin, onLevel;
static bool energized;
static void digitalWrite(int, int value) {
    pin = value;
    energized |= value == onLevel;
}
static unsigned long millis() {
    if (pauseCycle)
        pauseCycle();
    return 10;
}
#include "peripherals/SimplePump.cpp"

template <class T> struct TestPump : T {
    using T::T;
    bool stopPending() { return this->stopping != 0; }
};

template <class T> void stopDuringCycle(TestPump<T> &pump) {
    std::thread stop;
    pauseCycle = [&] {
        stop = std::thread([&] { pump.setPower(0); });
        while (!pump.stopPending())
            std::this_thread::yield();
    };
    pump.loop();
    stop.join();
    pauseCycle = nullptr;
    pump.loop();
    TEST_ASSERT_EQUAL_FLOAT(0, pump.getPowerTarget());
}
void stop_preempts_relay_pwm() {
    for (int on : {0, 1}) {
        TestPump<SimplePump> pump(1, on);
        onLevel = on;
        energized = false;
        pump.setPower(50);
        stopDuringCycle(pump);
        TEST_ASSERT_FALSE(energized);
        TEST_ASSERT_EQUAL_INT(!on, pin);
        pump.setPower(100);
        TEST_ASSERT_EQUAL_INT(on, pin);
    }
}
void stop_preempts_pressure_and_binary_drive() {
    PressureSensor sensor;
    for (bool binary : {false, true}) {
        TestPump<DimmedPump> pump(1, 2, &sensor, PressureControlRate::Hz50);
        pump.setBinaryMode(binary);
        pump.setMinPower(50);
        PSM::energized = false;
        pump.setPressureTarget(9, 0);
        stopDuringCycle(pump);
        TEST_ASSERT_FALSE(PSM::energized);
        TEST_ASSERT_EQUAL_INT(0, PSM::power);
        pump.setPower(60);
        TEST_ASSERT_EQUAL_INT(binary ? 100 : 60, PSM::power);
    }
}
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
    RUN_TEST(stop_preempts_relay_pwm);
    RUN_TEST(stop_preempts_pressure_and_binary_drive);
    RUN_TEST(addon_requires_dimming);
    RUN_TEST(initial_pressure_and_status);
    return UNITY_END();
}
