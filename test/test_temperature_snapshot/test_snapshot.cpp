#include <atomic>
#include <cstdint>
#include <thread>
#include <unity.h>
static uint32_t now;
uint32_t millis() { return now; }
#include <peripherals/TemperatureSensor.h>
struct Sensor : TemperatureSensor {
    void setup() override {}
    using TemperatureSensor::publish;
};
void setUp() {}
void tearDown() {}
void test_concurrent_publication() {
    Sensor sensor;
    sensor.publish(90, 1, false);
    std::atomic<bool> ready{false}, done{false};
    std::thread writer([&] {
        while (!ready.load())
            std::this_thread::yield();
        do {
            sensor.publish(95, 2, true);
            sensor.publish(90, 1, false);
        } while (!done.load());
    });
    ready = true;
    bool valid = true;
    for (int i = 0; i < 50000; i++) {
        auto s = sensor.snapshot();
        valid &=
            s.error ? (s.temperature == 95 && s.lastFreshMs == 2 && s.value() == 0) : (s.value() == 90 && s.lastFreshMs == 1);
    }
    done = true;
    writer.join();
    TEST_ASSERT_TRUE(valid);
}
void test_timeout_and_fault() {
    Sensor sensor;
    TEST_ASSERT_TRUE(sensor.isErrorState());
    sensor.publish(90, UINT32_MAX - 499, false, 1000);
    now = 499;
    TEST_ASSERT_EQUAL_FLOAT(90, sensor.read());
    now = 500;
    TEST_ASSERT_TRUE(sensor.isErrorState());
    sensor.publish(90, now, true);
    TEST_ASSERT_EQUAL_FLOAT(0, sensor.read());
    sensor.publish(180, now, false);
    TEST_ASSERT_TRUE(sensor.isErrorState());
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_concurrent_publication);
    RUN_TEST(test_timeout_and_fault);
    return UNITY_END();
}
