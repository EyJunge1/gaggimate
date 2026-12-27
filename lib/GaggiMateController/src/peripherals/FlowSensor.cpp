#include "FlowSensor.h"

FlowSensor *FlowSensor::_instance = nullptr;

void FlowSensor::onInterrupt() {
    portENTER_CRITICAL_ISR(&_instance->_mux);
    ++_instance->_ticks;
    portEXIT_CRITICAL_ISR(&_instance->_mux);
}

FlowSensor::FlowSensor(uint8_t pin, flow_amount_callback_t callback) : _pin(pin), _callback(callback) { _instance = this; }

void FlowSensor::setup() {
    pinMode(_pin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(_pin), FlowSensor::onInterrupt, FALLING);
    xTaskCreate(loopTask, "FlowSensor::loop", configMINIMAL_STACK_SIZE * 4, this, 1, &taskHandle);
}

void FlowSensor::loop() {
    portENTER_CRITICAL(&_mux);
    const uint32_t ticks = _ticks;
    const uint32_t intervalTicks = ticks - _lastRunTicks;
    _lastRunTicks = ticks;
    const float flow = intervalTicks * ML_PER_PULSE * 10.0f;
    _currentFlow = flow * 0.1f + _currentFlow * 0.9f;
    portEXIT_CRITICAL(&_mux);

    // Pulses during the callback belong to the next interval. Allow reentrant tare.
    _callback(ticks * ML_PER_PULSE);
}

void FlowSensor::tare() {
    portENTER_CRITICAL(&_mux);
    _ticks = _lastRunTicks = 0;
    _currentFlow = 0.0f;
    portEXIT_CRITICAL(&_mux);
}

float FlowSensor::getVolume() const {
    portENTER_CRITICAL(&_mux);
    const uint32_t ticks = _ticks;
    portEXIT_CRITICAL(&_mux);
    return ticks * ML_PER_PULSE;
}

float FlowSensor::getFlow() const {
    portENTER_CRITICAL(&_mux);
    const float flow = _currentFlow;
    portEXIT_CRITICAL(&_mux);
    return flow;
}

void FlowSensor::loopTask(void *arg) {
    auto *sensor = static_cast<FlowSensor *>(arg);
    while (true) {
        sensor->loop();
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}
