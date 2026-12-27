#ifndef FLOWSENSOR_H
#define FLOWSENSOR_H
#include <Arduino.h>
#include <functional>

constexpr float ML_PER_PULSE = 0.19;

using flow_amount_callback_t = std::function<void(float)>;

class FlowSensor {
  public:
    FlowSensor(uint8_t pin, flow_amount_callback_t callback);
    ~FlowSensor() = default;

    void setup();
    void loop();
    void tare();

    static void onInterrupt();

    float getVolume() const;
    float getFlow() const;

  private:
    mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    uint8_t _pin;
    flow_amount_callback_t _callback;
    uint32_t _ticks = 0;
    xTaskHandle taskHandle;
    float _currentFlow = 0.0f;
    uint32_t _lastRunTicks = 0;

    const char *LOG_TAG = "FlowSensor";
    static void loopTask(void *arg);

    static FlowSensor *_instance;
};

#endif // FLOWSENSOR_H
