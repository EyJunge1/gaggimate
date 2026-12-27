#include <cstdint>
#include <mutex>
#include <unity.h>
using portMUX_TYPE = std::mutex;
using xTaskHandle = void *;
#define portMUX_INITIALIZER_UNLOCKED                                                                                             \
    {                                                                                                                            \
    }
#define portENTER_CRITICAL(m) (m)->lock()
#define portEXIT_CRITICAL(m) (m)->unlock()
#define portENTER_CRITICAL_ISR portENTER_CRITICAL
#define portEXIT_CRITICAL_ISR portEXIT_CRITICAL
#define pinMode(...)
#define attachInterrupt(...)
#define xTaskCreate(...)
#define vTaskDelay(...)
#include <peripherals/FlowSensor.cpp>
void setUp() {}
void tearDown() {}
void test_callback_boundary() {
    int calls = 0;
    float volume = 0;
    FlowSensor sensor(1, [&](float ml) {
        volume = ml;
        if (++calls == 1)
            FlowSensor::onInterrupt();
    });
    FlowSensor::onInterrupt();
    sensor.loop();
    TEST_ASSERT_EQUAL_FLOAT(ML_PER_PULSE, volume);
    TEST_ASSERT_EQUAL_FLOAT(ML_PER_PULSE, sensor.getFlow());
    sensor.loop();
    TEST_ASSERT_EQUAL_FLOAT(2 * ML_PER_PULSE, volume);
    TEST_ASSERT_EQUAL_FLOAT(1.9f * ML_PER_PULSE, sensor.getFlow());
}
void test_tare_resets_interval() {
    FlowSensor sensor(1, [](float) {});
    for (int i = 0; i < 20; i++)
        FlowSensor::onInterrupt();
    sensor.loop();
    sensor.tare();
    TEST_ASSERT_EQUAL_FLOAT(0, sensor.getVolume());
    TEST_ASSERT_EQUAL_FLOAT(0, sensor.getFlow());
    FlowSensor::onInterrupt();
    sensor.loop();
    TEST_ASSERT_EQUAL_FLOAT(ML_PER_PULSE, sensor.getFlow());
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_callback_boundary);
    RUN_TEST(test_tare_resets_interval);
    return UNITY_END();
}
