#include "DimmedPump.h"

#include <algorithm>

DimmedPump::DimmedPump(uint8_t ssr_pin, uint8_t sense_pin, PressureSensor *pressure_sensor, PressureControlRate controlRate)
    : _ssr_pin(ssr_pin), _sense_pin(sense_pin), _psm(_sense_pin, _ssr_pin, 100, FALLING, 1, 4), _pressureSensor(pressure_sensor),
      _controlRate(controlRate), _pressureController(pressureControlPeriodS(controlRate), &_ctrlPressure, &_ctrlFlow,
                                                     &_currentPressure, &_controllerPower, &_valveStatus) {
    _psm.set(0);
}

void DimmedPump::setup() {
    std::lock_guard<std::mutex> lock(mutex);
    _cps = _psm.cps();
    ESP_LOGI("DimmedPump", "Detected ZC frequency: %dHz", _cps);
    if (_cps > 70) {
        _cps = _cps / 2;
        _psm.setDivider(2);
        ESP_LOGI("DimmedPump", "Detected 2 signals per wave, dividing down to %dHz", _cps);
    }
    xTaskCreate(loopTask, "DimmedPump::loop", configMINIMAL_STACK_SIZE * 4, this, 1, &taskHandle);
}

void DimmedPump::loop() {
    std::lock_guard<std::mutex> lock(mutex);
    const int64_t now = esp_timer_get_time();
    const float elapsed = _lastUpdateUs ? (now - _lastUpdateUs) / 1000000.0f : pressureControlPeriodS(_controlRate);
    _lastUpdateUs = now;
    const bool fresh = _pressureSensor->consumeAverage();
    if (fresh)
        _currentPressure = _pressureSensor->getAveragedPressure();
    if (_mode != ControlMode::POWER && !_pressureSensor->hasRecentSample()) {
        // Bypass both the drive floor and binary relay logic, even with live setpoint commands.
        _power = _controllerPower = _currentFlow = 0.0f;
        _psm.set(0);
        if (!_pressureBlocked)
            _pressureController.reset();
        _pressureBlocked = true;
        return;
    }
    _pressureBlocked = false;
    updatePower(fresh, _pressureSensor->getSampleTime(), elapsed);
    _currentFlow = _pressureController.getPumpFlowRate();
}

void DimmedPump::setPower(float setpoint) {
    if (setpoint == 0.0f)
        ++stopping;
    std::lock_guard<std::mutex> lock(mutex);
    if (setpoint != 0.0f && stopping)
        return;
    ESP_LOGV(LOG_TAG, "Setting power to %2f", setpoint);
    _mode = ControlMode::POWER;
    _power = std::clamp(setpoint, 0.0f, 100.0f);
    _controllerPower = _power; // Feed manual control back into pressure controller
    _ctrlFlow = 0.0f;
    _ctrlPressure = 0.0f;
    if (_power == 0.0f) {
        _currentFlow = 0.0f;
    }
    applyPower();
    if (setpoint == 0.0f)
        --stopping;
}

float DimmedPump::getCoffeeVolume() {
    std::lock_guard<std::mutex> lock(mutex);
    return _pressureController.getCoffeeOutputEstimate();
}

float DimmedPump::getPumpFlow() {
    std::lock_guard<std::mutex> lock(mutex);
    return _currentFlow;
}

float DimmedPump::getPuckFlow() {
    std::lock_guard<std::mutex> lock(mutex);
    return _pressureController.getCoffeeFlowRate();
}

float DimmedPump::getPuckResistance() {
    std::lock_guard<std::mutex> lock(mutex);
    return _pressureController.getPuckResistance();
}

void DimmedPump::tare() {
    std::lock_guard<std::mutex> lock(mutex);
    _currentFlow = 0.0f;
    _pumpedWater = 0.0f;
    _pressureController.tare();
    _pressureController.reset();
}

void DimmedPump::loopTask(void *arg) {
    auto *pump = static_cast<DimmedPump *>(arg);
    TickType_t lastWake = xTaskGetTickCount();
    uint8_t intervalIndex = 0;
    while (true) {
        pump->loop();
        xTaskDelayUntil(&lastWake, pdMS_TO_TICKS(pressureControlIntervalMs(pump->_controlRate, intervalIndex)));
        intervalIndex = (intervalIndex + 1) % 3;
    }
}

void DimmedPump::updatePower(bool freshPressure, float sampleTime, float elapsed) {
    _pumpedWater += _currentFlow * elapsed;
    _pressureController.update(static_cast<PressureController::ControlMode>(_mode), freshPressure, sampleTime, elapsed);
    if (_mode != ControlMode::POWER) {
        // The floor is not fed back: below vane speed it moves no water, so the flow model keeps the raw output.
        const bool floor = (_ctrlPressure > 0.0f || _ctrlFlow > 0.0f) && _controllerPower < _minPower;
        _power = floor ? _minPower : _controllerPower;
    }
    applyPower();
}

void DimmedPump::applyPower() {
    if (stopping) {
        _psm.set(0);
    } else if (_binaryMode) {
        int binaryPower = (_controllerPower > 0 || _ctrlPressure > 0 || _ctrlFlow > 0) ? 100 : 0;
        _psm.set(binaryPower);
    } else {
        _psm.set(static_cast<int>(_power));
    }
}

void DimmedPump::setFlowTarget(float targetFlow, float pressureLimit) {
    std::lock_guard<std::mutex> lock(mutex);
    if (stopping)
        return;
    _mode = ControlMode::FLOW;
    _ctrlFlow = targetFlow;
    _ctrlPressure = pressureLimit;
    _pressureController.setPressureLimit(pressureLimit);
}

void DimmedPump::setPressureTarget(float targetPressure, float flowLimit) {
    std::lock_guard<std::mutex> lock(mutex);
    if (stopping)
        return;
    _mode = ControlMode::PRESSURE;
    _ctrlFlow = flowLimit;
    _ctrlPressure = targetPressure;
    _pressureController.setFlowLimit(flowLimit);
}

void DimmedPump::setValveState(bool open) {
    std::lock_guard<std::mutex> lock(mutex);
    _valveStatus = open;
}

void DimmedPump::setBinaryMode(bool binaryMode) {
    std::lock_guard<std::mutex> lock(mutex);
    _binaryMode = binaryMode;
}

void DimmedPump::setMinPower(float minPower) {
    std::lock_guard<std::mutex> lock(mutex);
    _minPower = std::isfinite(minPower) ? std::clamp(minPower, 0.0f, 100.0f) : 0.0f;
}

void DimmedPump::setPumpFlowCoeff(float oneBarFlow, float nineBarFlow) {
    std::lock_guard<std::mutex> lock(mutex);
    _pressureController.setPumpFlowCoeff(oneBarFlow, nineBarFlow);
}

void DimmedPump::setPumpFlowPolyCoeffs(float a, float b, float c, float d) {
    std::lock_guard<std::mutex> lock(mutex);
    _pressureController.setPumpFlowPolyCoeffs(a, b, c, d);
}

void DimmedPump::setPumpSlipPolyCoeffs(float a, float b, float c, float d) {
    std::lock_guard<std::mutex> lock(mutex);
    _pressureController.setPumpSlipPolyCoeffs(a, b, c, d);
}

void DimmedPump::setGains(float commutationGain, float convergenceGain, float integralGain) {
    std::lock_guard<std::mutex> lock(mutex);
    _pressureController.setGains(commutationGain, convergenceGain, integralGain);
}
