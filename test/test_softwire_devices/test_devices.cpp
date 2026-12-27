#include <cstdint>
#include <functional>
#include <memory>
#include <unity.h>
using std::min;
#define SOFTWIREBUS_H
struct SoftWireBus {
    bool available = true;
    void *wire() { return nullptr; }
    void clear() {}
    struct Guard {
        SoftWireBus *bus;
        Guard(SoftWireBus *bus, int = 0) : bus(bus) {}
        explicit operator bool() const { return bus->available; }
    };
};
#define ESP_LOGV(...)
#define ESP_LOGI(...)
#define ESP_LOGE(...)
#define ESP_LOGW(...)
#define xTaskCreate(...)
#define xTaskGetTickCount() 0
#define xTaskDelayUntil(...)
#define millis() 0UL
using xTaskHandle = void *;
using TickType_t = int;
#include <peripherals/LedController.cpp>
#define private public
#include <peripherals/DistanceSensor.h>
#undef private
#include <peripherals/DistanceSensor.cpp>
void setUp() {}
void tearDown() {}
void test_deferred_batch() {
    SoftWireBus bus;
    LedController led(&bus);
    led.setup();
    bus.available = false;
    for (int ch = 0; ch < 6; ch++)
        led.setChannel(ch, 10 + ch);
    bus.available = true;
    led.healthCheck();
    TEST_ASSERT_EQUAL(PCA963X_MODE2_TOTEMPOLE, PCA9634::mode);
    for (int ch = 0; ch < 6; ch++)
        TEST_ASSERT_EQUAL(10 + ch, PCA9634::pwm[ch]);
    bus.available = false;
    led.disable();
    bus.available = true;
    led.healthCheck();
    TEST_ASSERT_EQUAL(PCA963X_MODE2_NONE, PCA9634::mode);
}
void test_small_range_steps() {
    SoftWireBus bus;
    int mm = 0;
    DistanceSensor sensor(&bus, [&](int value) { mm = value; });
    sensor.setup();
    for (int target : {100, 105, 100}) {
        VL53L0X::range = target;
        for (int i = 0; i < 100; i++)
            sensor.loop();
        TEST_ASSERT_EQUAL(target, mm);
    }
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_deferred_batch);
    RUN_TEST(test_small_range_steps);
    return UNITY_END();
}
