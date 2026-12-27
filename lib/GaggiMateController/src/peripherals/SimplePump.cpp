#include "SimplePump.h"

SimplePump::SimplePump(int pin, uint8_t pumpOn, float windowSize)
    : _pin(pin), _pumpOn(pumpOn), _windowSize(windowSize), taskHandle(nullptr) {}

void SimplePump::setup() {
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, !_pumpOn);
    xTaskCreate(loopTask, "SimplePump::loop", configMINIMAL_STACK_SIZE * 8, this, 1, &taskHandle);
}

void SimplePump::loop() {
    std::lock_guard<std::mutex> lock(mutex);
    if (_setpoint == .0f) {
        digitalWrite(_pin, !_pumpOn);
        relayStatus = false;
        return;
    }

    if (_setpoint == 100.0f) {
        digitalWrite(_pin, stopping ? !_pumpOn : _pumpOn);
        relayStatus = true;
        return;
    }

    const uint32_t onTime = static_cast<uint32_t>(_setpoint / 100.0f * _windowSize);
    const uint32_t now = millis();
    if (now - windowStartTime >= static_cast<uint32_t>(_windowSize)) {
        windowStartTime = now;
    }

    const uint32_t elapsed = now - windowStartTime;
    if (!relayStatus && elapsed < onTime) {
        relayStatus = true;
        digitalWrite(_pin, stopping ? !_pumpOn : _pumpOn);
    } else if (relayStatus && elapsed > onTime) {
        relayStatus = false;
        digitalWrite(_pin, !_pumpOn);
    }
}

void SimplePump::setPower(float setpoint) {
    if (setpoint == 0.0f)
        ++stopping;
    std::lock_guard<std::mutex> lock(mutex);
    if (setpoint != 0.0f && stopping)
        return;
    _setpoint = setpoint;
    if (_setpoint == .0f) {
        digitalWrite(_pin, !_pumpOn);
        relayStatus = false;
        --stopping;
    }
    if (_setpoint == 100.0f) {
        digitalWrite(_pin, stopping ? !_pumpOn : _pumpOn);
        relayStatus = true;
    }
}

void SimplePump::loopTask(void *arg) {
    auto *pump = static_cast<SimplePump *>(arg);
    while (true) {
        pump->loop();
        vTaskDelay(25 / portTICK_PERIOD_MS);
    }
}
