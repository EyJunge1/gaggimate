#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <unity.h>
static uint32_t now;
unsigned long millis() { return now; }
unsigned long micros() { return now * 1000; }
static std::function<void()> fakeDelay;
void delay(uint32_t) { fakeDelay(); }
static bool pin, sawHigh;
#define HIGH 1
#define LOW 0
#define pinMode(...)
static void digitalWrite(int channel, int value) {
    if (channel == 1) {
        pin = value;
        sawHigh |= pin;
    }
}
#define PI 3.14159265358979f
#define ESP_LOGV(...)
#define ESP_LOGI(...)
#define ESP_LOGW(...)
#define ESP_LOGE(...)
template <typename T> static T constrain(T v, T lo, T hi) { return std::min(std::max(v, lo), hi); }
#include "Autotune/Autotune.cpp"
#include "SimplePID/SimplePID.cpp"
#include "peripherals/Heater.cpp"
#include "peripherals/HeaterCoordinator.cpp"
float TemperatureSensor::read() { return 20; }
bool TemperatureSensor::isErrorState() { return false; }
void TemperatureSensor::setup() {}
struct Sensor : TemperatureSensor {
    std::function<void()> pause;
    float read() override {
        if (pause)
            pause();
        return 80;
    }
};
void setUp() {
    now = 100000;
    sawHigh = pin = false;
}
void tearDown() { fakeDelay = nullptr; }
void stop_invalidates_sample() {
    for (bool coordinated : {false, true}) {
        Sensor sensor;
        Heater heater(&sensor, 1, nullptr, nullptr), steam(&sensor, 2, nullptr, nullptr);
        std::unique_ptr<HeaterCoordinator> coordinator;
        if (coordinated)
            coordinator = std::make_unique<HeaterCoordinator>(&heater, &steam);
        heater.setup();
        heater.setTunings(100, 0, 0);
        heater.setSetpoint(100);
        sensor.pause = [&] {
            heater.stop();
            heater.setSetpoint(100);
        };
        heater.loop();
        TEST_ASSERT_FALSE(sawHigh);
        sensor.pause = nullptr;
        heater.loop();
        TEST_ASSERT_TRUE(pin);
        heater.stop();
        TEST_ASSERT_FALSE(pin);
        sawHigh = false;
    }
}
void off_clears_duty_before_next_pid_tick() {
    Sensor sensor;
    Heater heater(&sensor, 1, nullptr, nullptr);
    heater.setup();
    heater.setTunings(100, 0, 0);
    heater.setSetpoint(100);
    heater.loop();
    TEST_ASSERT_EQUAL_FLOAT(100, heater.getDutyCycle());
    heater.setSetpoint(0);
    TEST_ASSERT_FALSE(pin);
    TEST_ASSERT_EQUAL_FLOAT(0, heater.getDutyCycle());
    sawHigh = false;
    heater.setSetpoint(60);
    now += 10;
    heater.loop();
    now += 1000;
    heater.loop();
    TEST_ASSERT_FALSE(sawHigh);
    TEST_ASSERT_EQUAL_FLOAT(0, heater.getDutyCycle());
}
void stop_cancels_tuner_window() {
    Sensor sensor;
    Heater heater(&sensor, 1, nullptr, nullptr);
    heater.setup();
    heater.autotune(120, 6, 1000);
    fakeDelay = [&] {
        heater.stop();
        heater.autotune(120, 6, 1000);
        now += 1000;
    };
    heater.loop();
    TEST_ASSERT_TRUE(heater.isAutotuning());
    TEST_ASSERT_FALSE(pin);
    TEST_ASSERT_EQUAL_FLOAT(0, heater.getDutyCycle());
    heater.stop();
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(stop_invalidates_sample);
    RUN_TEST(off_clears_duty_before_next_pid_tick);
    RUN_TEST(stop_cancels_tuner_window);
    return UNITY_END();
}
