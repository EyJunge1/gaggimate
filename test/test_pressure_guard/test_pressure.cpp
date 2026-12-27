#include <cstdint>
#include <mutex>
#include <unity.h>
#define ADS_ADC_H
struct ADSAdc {
    template <class F> void registerCallback(F) {}
};
constexpr float ADC_STEP = 0.001f;
static int64_t now;
int64_t esp_timer_get_time() { return now; }
using xTaskHandle = void *;
using TickType_t = int;
using portMUX_TYPE = std::mutex;
#define portMUX_INITIALIZER_UNLOCKED                                                                                             \
    {                                                                                                                            \
    }
#define portENTER_CRITICAL(m) (m)->lock()
#define portEXIT_CRITICAL(m) (m)->unlock()
#define ESP_LOGI(...)
#define ESP_LOGV(...)
#define FALLING 0
#define xTaskCreate(...)
#define xTaskGetTickCount() 0
#define xTaskDelayUntil(...)
#include <PressureController/PressureController.cpp>
#include <SimpleKalmanFilter/SimpleKalmanFilter.cpp>
#include <TwoStateKalmanFilter/TwoStateKalmanFilter.cpp>
#include <peripherals/DimmedPump.cpp>
#include <peripherals/PressureSensor.cpp>
void Pump::setup() {}
void Pump::loop() {}
void Pump::setPower(float) {}
float *Pump::getPumpPowerPtr() { return nullptr; }
void setUp() { now = 1; }
void tearDown() {}
constexpr auto rate = PressureControlRate::Hz50;
void test_freeze() {
    PressureSensor sensor(nullptr, rate, 16, 0, 4);
    DimmedPump pump(1, 2, &sensor, rate);
    pump.setMinPower(30);
    pump.setBinaryMode(true);
    pump.setPressureTarget(9, 0);
    pump.loop();
    TEST_ASSERT_EQUAL(0, PSM::output);
    sensor.onReading(100);
    pump.loop();
    TEST_ASSERT_EQUAL(100, PSM::output);
    for (int i = 1; i <= 5; i++) {
        now += 20000;
        pump.setPressureTarget(9, 0);
        pump.loop();
        TEST_ASSERT_EQUAL(i < 5 ? 100 : 0, PSM::output);
    }
    pump.setFlowTarget(4, 9);
    pump.loop();
    TEST_ASSERT_EQUAL(0, PSM::output);
    TEST_ASSERT_EQUAL_FLOAT(0, *pump.getPumpPowerPtr());
    sensor.onReading(100);
    now += 120000;
    pump.loop();
    TEST_ASSERT_EQUAL(0, PSM::output);
    sensor.onReading(100);
    pump.loop();
    TEST_ASSERT_EQUAL(100, PSM::output);
    pump.setPower(40);
    now += 120000;
    pump.loop();
    TEST_ASSERT_EQUAL_FLOAT(40, *pump.getPumpPowerPtr());
}
void test_scale_change() {
    PressureSensor sensor(nullptr, rate, 16, 0, 4);
    sensor.onReading(1000);
    sensor.setScale(8);
    sensor.onReading(1000);
    TEST_ASSERT_TRUE(sensor.consumeAverage());
    TEST_ASSERT_FLOAT_WITHIN(.001, 2, sensor.getAveragedPressure());
}
void test_tare() {
    PressureSensor sensor(nullptr, rate);
    DimmedPump pump(1, 2, &sensor, rate);
    pump.setPower(80);
    for (int i = 0; i < 100; i++) {
        now += 20000;
        pump.loop();
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(0, pump.getPumpFlow());
    pump.tare();
    TEST_ASSERT_EQUAL_FLOAT(0, pump.getPumpFlow());
    pump.setPower(0);
    for (int i = 0; i < 10; i++) {
        now += 20000;
        pump.loop();
        TEST_ASSERT_EQUAL_FLOAT(0, pump.getPumpFlow());
        TEST_ASSERT_EQUAL_FLOAT(0, pump.getPumpedWater());
    }
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_freeze);
    RUN_TEST(test_scale_change);
    RUN_TEST(test_tare);
    return UNITY_END();
}
