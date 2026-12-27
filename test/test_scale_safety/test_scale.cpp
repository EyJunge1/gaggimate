#include <atomic>
#include <cstdint>
#include <functional>
#include <unity.h>
using xTaskHandle = void *;
using SemaphoreHandle_t = void *;
using portMUX_TYPE = int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(...)
#define portEXIT_CRITICAL(...)
#define ESP_LOGV(...)
#define ESP_LOGI(...)
#define ESP_LOGW(...)
#define ESP_LOGE(...)
#define ESP_LOGD(...)
#define xSemaphoreCreateMutex() nullptr
#define xSemaphoreTake(...)
#define xSemaphoreGive(...)
#define xTaskCreate(...) 1
#define pdPASS 1
#define pinMode(...)
#define delay(...)
#define delayMicroseconds(...)
#define vTaskDelay(...)
#define taskYIELD()
constexpr int HIGH = 1, LOW = 0;
static int64_t nowUs;
int64_t esp_timer_get_time() { return nowUs; }
unsigned long micros() { return nowUs; }
unsigned long millis() { return nowUs / 1000; }
static int pulse;
static bool high;
static int saturatedPin;
void digitalWrite(int, int level) {
    high = level;
    if (high)
        pulse = pulse % 25 + 1;
}
int digitalRead(int pin) { return high && pin == saturatedPin && pulse > 1; }
#define private public
#include <peripherals/HardwareScale.h>
#undef private
#include <peripherals/HardwareScale.cpp>
void setUp() {}
void tearDown() {}
void test_saturation_preserves_offsets() {
    HardwareScale scale(1, 2, 3, {}, {});
    scale._offset1 = 123;
    scale._offset2 = 456;
    for (int pin : {1, 2}) {
        saturatedPin = pin;
        for (bool boot : {false, true}) {
            TEST_ASSERT_FALSE(scale.tareInternal(boot));
            TEST_ASSERT_EQUAL_FLOAT(123, scale._offset1);
            TEST_ASSERT_EQUAL_FLOAT(456, scale._offset2);
        }
    }
    saturatedPin = 0;
    TEST_ASSERT_TRUE(scale.tareInternal(false));
    TEST_ASSERT_EQUAL_FLOAT(0, scale._offset1);
}
void test_idle_stays_idle() {
    HardwareScale scale(1, 2, 3, {}, {});
    nowUs = 0;
    scale.setBrewingActive(true);
    nowUs = 4999999;
    TEST_ASSERT_TRUE(scale.isResponsive());
    nowUs++;
    TEST_ASSERT_FALSE(scale.isResponsive());
    nowUs += 25LL * 86400 * 1000000;
    TEST_ASSERT_FALSE(scale.isResponsive());
    scale.setBrewingActive(true);
    TEST_ASSERT_TRUE(scale.isResponsive());
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_saturation_preserves_offsets);
    RUN_TEST(test_idle_stays_idle);
    return UNITY_END();
}
