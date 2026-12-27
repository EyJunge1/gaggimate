#include "Heater.h"
#include "HeaterCoordinator.h"
#include <Arduino.h>
#include <algorithm>
#include <cmath>

Heater::Heater(TemperatureSensor *sensor, uint8_t heaterPin, const heater_error_callback_t &error_callback,
               const pid_result_callback_t &pid_callback, const heater_autotune_fail_callback_t &autotune_fail_callback)
    : sensor(sensor), heaterPin(heaterPin), taskHandle(nullptr), error_callback(error_callback), pid_callback(pid_callback),
      autotune_fail_callback(autotune_fail_callback) {

    simplePid = std::make_unique<SimplePID>(&output, &temperature, &setpoint);
    autotuner = std::make_unique<Autotune>();
}

void Heater::setup() {
    pinMode(heaterPin, OUTPUT);
    setupPid();
    writeOutput(false);
    xTaskCreate(loopTask, "Heater::loop", configMINIMAL_STACK_SIZE * 4, this, 1, &taskHandle);
}

void Heater::setupPid() {
    simplePid->setSamplingFrequency(TUNER_OUTPUT_SPAN / 1000.0f);
    simplePid->setCtrlOutputLimits(0.0f, TUNER_OUTPUT_SPAN);
    simplePid->activateSetPointFilter(false);
    simplePid->activateFeedForward(false);
    simplePid->reset();
}

void Heater::setupAutotune(int testTimeSec, int windowSize, int heaterWattage) {
    // SIMC rebuild: first BLE arg = test-duration seconds (see Autotune.h),
    // not legacy phase-margin aggressiveness. Slope threshold + confirmation
    // count owned by Autotune.h defaults (0.1 °C/s, 5 confirms) — quantisation
    // resilience. Wattage stashed for loopAutotune → combinedKff = 1000 / W.
    autotuner->setWindowsize(windowSize > 0 ? windowSize : 6);
    autotuner->setTimeOut(static_cast<float>(testTimeSec > 0 ? testTimeSec : 120));
    autotuneHeaterWattage = heaterWattage > 0 ? heaterWattage : 0;
    autotuner->reset();
}

void Heater::disableOutput() {
    ++generation;
    output = 0.0f;
    simplePid->setMode(SimplePID::Control::manual);
    requestOutput(false);
}

void Heater::loop() {
    std::unique_lock<std::mutex> lock(mutex);
    applyPendingGains();
    const uint32_t cycle = generation;
    if (tuneState == TuneState::Pending) {
        tuneState = TuneState::Running;
        setupAutotune(pendingTune.seconds, pendingTune.window, pendingTune.watts);
        loopAutotune(lock, cycle);
        return;
    }
    if (setpoint <= 0.0f)
        return;

    lock.unlock();
    const auto sample = sensor->snapshot();
    lock.lock();
    // Even a stop followed immediately by a new demand cancels this sample.
    if (cycle != generation)
        return;
    if (sample.error || !std::isfinite(sample.temperature) || sample.temperature <= 0.0f) {
        disableOutput();
        return;
    }
    temperature = sample.value();
    simplePid->setMode(SimplePID::Control::automatic);
    loopPid();
    softPwm(TUNER_OUTPUT_SPAN);
}

void Heater::setSetpoint(float setpoint) {
    std::lock_guard<std::mutex> lock(mutex);
    if (this->setpoint != setpoint) {
        this->setpoint = setpoint;
        if (!isAutotuning()) {
            if (setpoint <= 0.0f)
                disableOutput();
            else
                ++generation;
        }
        ESP_LOGV(LOG_TAG, "Set setpoint %f°C", setpoint);
    }
}

void Heater::setTunings(float Kp, float Ki, float Kd) {
    std::lock_guard<std::mutex> lock(mutex);
    pendingGains = Gains{Kp, Ki, Kd};
}

void Heater::applyPendingGains() {
    if (!pendingGains)
        return;
    const auto [Kp, Ki, Kd] = *pendingGains;
    pendingGains.reset();
    if (simplePid->getKp() != Kp || simplePid->getKi() != Ki || simplePid->getKd() != Kd) {
        simplePid->setControllerPIDGains(Kp, Ki, Kd, 0.0f);
        simplePid->reset();
        ESP_LOGV(LOG_TAG, "Set tunings to Kp: %f, Ki: %f, Kd: %f", Kp, Ki, Kd);
    }
}

void Heater::stop() {
    std::lock_guard<std::mutex> lock(mutex);
    tuneState = TuneState::Idle;
    setpoint = 0.0f;
    disableOutput();
}

void Heater::setThermalFeedforward(float *pumpFlowPtr, float incomingWaterTemp, int *valveStatusPtr) {
    pumpFlowRate = pumpFlowPtr;
    valveStatus = valveStatusPtr;
    this->incomingWaterTemp = incomingWaterTemp;

    ESP_LOGI(LOG_TAG, "Thermal feedforward setup - incoming water temp: %.1f°C, valve tracking: %s", incomingWaterTemp,
             valveStatusPtr ? "enabled" : "disabled");
    ESP_LOGI(LOG_TAG, "Feedforward will be %s based on Kff value (currently %.3f)", combinedKff > 0.0f ? "ENABLED" : "DISABLED",
             combinedKff);
}

void Heater::setFeedforwardScale(float combinedKff) {
    std::lock_guard<std::mutex> lock(mutex);
    this->combinedKff = combinedKff;
    ESP_LOGI(LOG_TAG, "Combined feedforward gain (Kff) set to: %.3f output units per watt", combinedKff);
}

bool Heater::autotune(int testTimeSec, int windowSize, int heaterWattage) {
    std::lock_guard<std::mutex> lock(mutex);
    if (isAutotuning())
        return false;
    disableOutput();
    pendingTune = {testTimeSec, windowSize, heaterWattage};
    tuneState = TuneState::Pending;
    return true;
}

void Heater::loopPid() {
    // Calculate and set disturbance feedforward BEFORE PID update
    // Only apply thermal feedforward when Kf>0, valve is open, and water is flowing
    if (combinedKff > 0.0f && pumpFlowRate && *pumpFlowRate > 0.01f && valveStatus && *valveStatus != 0) {
        float currentFlowRate = *pumpFlowRate; // Use raw flow rate for fast response
        float disturbanceGain = calculateDisturbanceFeedforwardGain();

        // Apply smoothed temperature-based safety scaling
        float tempError = temperature - setpoint;
        float rawSafetyFactor = calculateSafetyScaling(tempError);

        // Smooth safety factor transitions to reduce oscillations
        const float safetyAlpha = 0.85f; // Faster response for quicker feedforward
        float safetyFactor = safetyAlpha * rawSafetyFactor + (1.0f - safetyAlpha) * lastSafetyFactor;
        lastSafetyFactor = safetyFactor;

        disturbanceGain *= safetyFactor;

        // Set the disturbance feedforward in SimplePID
        simplePid->setDisturbanceFeedforward(currentFlowRate, disturbanceGain);

    } else {
        simplePid->setDisturbanceFeedforward(0.0f, 0.0f);
    }

    // Now run PID with proper feedforward integrated
    bool pidUpdated = simplePid->update();

    if (pidUpdated) {
        plot(output, 1.0f, 1);
    }
}

bool Heater::checkAutotuneSafety(std::unique_lock<std::mutex> &lock) {
    // Both sensors cache their latest reading; polling here does not trigger a bus transaction.
    const auto sample = sensor->snapshot();
    temperature = sample.value();
    if (!sample.error && std::isfinite(temperature) && temperature > 0.0f && temperature <= MAX_AUTOTUNE_TEMP)
        return true;

    tuneState = TuneState::Idle;
    disableOutput();
    lock.unlock();
    ESP_LOGE(LOG_TAG, "Autotune aborted: sensor fault or unsafe temperature (%.1f°C)", temperature);
    if (error_callback)
        error_callback();
    return false;
}

void Heater::loopAutotune(std::unique_lock<std::mutex> &lock, uint32_t cycle) {
    simplePid->setMode(SimplePID::Control::manual);
    bool stepApplied = false;
    constexpr uint32_t loopIntervalUs = (static_cast<uint32_t>(TUNER_OUTPUT_SPAN) - 1u) * 1000u;
    while (tuneState == TuneState::Running && !autotuner->isFinished()) {
        const uint32_t cycleStartUs = micros();
        if (!checkAutotuneSafety(lock))
            return;
        ESP_LOGI(LOG_TAG, "Autotuner Cycle: Temperature=%.2f", temperature);
        const uint32_t sampleMs = millis();
        autotuner->updateMillis(temperature, sampleMs);
        if (autotuner->isFinished())
            break;
        output = autotuner->maxPowerOn ? TUNER_OUTPUT_SPAN : 0.0f;
        while (static_cast<uint32_t>(micros()) - cycleStartUs < loopIntervalUs ||
                              (autotuner->maxPowerOn && !stepApplied &&
                               static_cast<uint32_t>(millis()) - sampleMs <= HeaterCoordinator::MAX_HANDOVER_MS)) {
            if (!checkAutotuneSafety(lock))
                return;
            softPwm(TUNER_OUTPUT_SPAN);
            if (!stepApplied && autotuner->maxPowerOn && relayOn) {
                autotuner->delayPowerStep(static_cast<uint32_t>(millis()) - sampleMs);
                stepApplied = true;
            }
            lock.unlock();
            vTaskDelay(1);
            lock.lock();
            if (generation != cycle)
                return;
        }
        // Do not identify a response to a step the coordinator never granted.
        if (autotuner->maxPowerOn && !stepApplied)
            break;
    }
    disableOutput();
    tuneState = TuneState::Idle;
    if (!stepApplied || autotuner->isTimedOut()) {
        // Reaction/inflection never detected in window. Keep NVS PID — never
        // call pid_callback with zeros (#672 crash). Use dedicated
        // autotune-fail callback (→ ERROR_CODE_AUTOTUNE_TIMEOUT) so display
        // doesn't mistake it for runaway + force pump/valve off.
        // getTimeOut() = configured window. getSystemDelay() only set on
        // success path — reads 0 here.
        ESP_LOGW(LOG_TAG, "Autotune timed out (no inflection within %.1f s) — gains preserved", autotuner->getTimeOut());
        lock.unlock();
        if (autotune_fail_callback) {
            autotune_fail_callback();
        }
        return;
    }

    // Disturbance feedforward (output units per watt of heat loss). With
    // TUNER_OUTPUT_SPAN=1000 and a known heater wattage, "1 watt of
    // compensation maps to (1000 / wattage) PWM duty units". 0 when wattage
    // wasn't supplied — preserves prior no-disturbance-FF behaviour.
    // Variable name avoids shadowing the Heater member combinedKff (Sonar
    // cpp:S1117).
    const float kffFromWattage = autotuneHeaterWattage > 0 ? TUNER_OUTPUT_SPAN / static_cast<float>(autotuneHeaterWattage) : 0.0f;

    const float kp = autotuner->getKp() * TUNER_OUTPUT_SPAN;
    const float ki = autotuner->getKi() * TUNER_OUTPUT_SPAN;
    const float kd = autotuner->getKd() * TUNER_OUTPUT_SPAN;
    if (!std::isfinite(kp) || kp <= 0.0f || !std::isfinite(ki) || ki < 0.0f || !std::isfinite(kd) || kd < 0.0f ||
        !std::isfinite(kffFromWattage) || kffFromWattage < 0.0f) {
        ESP_LOGW(LOG_TAG, "Autotune produced invalid gains — previous gains preserved");
        lock.unlock();
        if (autotune_fail_callback)
            autotune_fail_callback();
        return;
    }

    pendingGains = Gains{kp, ki, kd};
    applyPendingGains();
    combinedKff = kffFromWattage;

    ESP_LOGI(LOG_TAG, "Autotuning finished: Kp=%.4f, Ki=%.4f, Kd=%.4f, Kff=%.4f", autotuner->getKp() * 1000.0f,
             autotuner->getKi() * 1000.0f, autotuner->getKd() * 1000.0f, kffFromWattage);
    // Setpoint-FF (SIMC's 1/k') logged for diagnostics — currently unrouted
    // (SimplePID gainFF stays 0); useful for sanity-checking the identifier
    // without affecting the runtime FF path that uses kffFromWattage above.
    ESP_LOGI(LOG_TAG, "SIMC params: L=%.2fs k'=%.4f°C/s tau2=%.2fs fc=%.4fHz wattage=%dW setpoint_FF=%.2f",
             autotuner->getSystemDelay(), autotuner->getSystemGain(), autotuner->getSystemTau2(), autotuner->getCrossoverFreq(),
             autotuneHeaterWattage, autotuner->getKff() * 1000.0f);
    lock.unlock();
    pid_callback(kp, ki, kd, kffFromWattage);
}

float Heater::softPwm(uint32_t windowSize) {
    // software PWM timer
    unsigned long msNow = millis();
    if (msNow - windowStartTime >= windowSize) {
        windowStartTime = msNow;
    }
    float optimumOutput = output;

    requestOutput(static_cast<unsigned long>(optimumOutput) > (msNow - windowStartTime));
    return optimumOutput;
}

void Heater::requestOutput(bool on) {
    if (coordinator != nullptr)
        coordinator->request(this, on);
    else
        writeOutput(on);
}

void Heater::writeOutput(bool on) {
    digitalWrite(heaterPin, on ? HIGH : LOW);
    relayOn = on;
}

void Heater::plot(float optimumOutput, float outputScale, uint8_t everyNth) {
    if (plotCount >= everyNth) {
        plotCount = 1;
        ESP_LOGI(LOG_TAG, "PID Plot: output=%.2f, input=%.2f, setpoint=%.2f", optimumOutput * outputScale, temperature, setpoint);
    } else
        plotCount++;
}

float Heater::calculateDisturbanceFeedforwardGain() {
    if (combinedKff <= 0.0f || !pumpFlowRate || *pumpFlowRate <= 0.01f) {
        return 0.0f;
    }

    float currentFlowRate = *pumpFlowRate; // Use raw flow rate for fast response

    // Calculate temperature difference (target - incoming water temperature)
    float tempDelta = setpoint - incomingWaterTemp;
    if (tempDelta <= 0.0f)
        return 0.0f;

    // Calculate thermal power needed per ml/s of flow (Watts per ml/s)
    float powerPerFlowRate = WATER_DENSITY * WATER_SPECIFIC_HEAT * tempDelta + (heatLossWatts / currentFlowRate);
    powerPerFlowRate /= heaterEfficiency;

    // Apply combined Kff directly (output units per watt)
    float gainPerFlowRate = powerPerFlowRate * combinedKff;

    return gainPerFlowRate;
}

float Heater::calculateSafetyScaling(float tempError) {
    // tempError = temperature - setpoint
    // Use smoother, less aggressive safety scaling to reduce oscillations
    if (tempError > 1.0f) {
        return 0.0f; // No FF if more than 1.0°C above setpoint
    } else if (tempError >= 0.0f) {
        // Gradual reduction: 100% at 0°C error, 70% at +1.0°C error
        return 0.7f + 0.3f * (1.0f - tempError / 1.0f);
    } else if (tempError > -1.0f) {
        // Scale from 70% to 100% as temperature drops below setpoint
        return 0.7f + 0.3f * std::abs(tempError) / 1.0f;
    } else {
        return 1.0f; // Full FF when more than 1.0°C below setpoint
    }
}

void Heater::loopTask(void *arg) {
    constexpr TickType_t interval = pdMS_TO_TICKS(10);
    TickType_t lastWake = xTaskGetTickCount();
    auto *heater = static_cast<Heater *>(arg);
    while (true) {
        heater->loop();
        // Skip missed periods after a blocking autotune, but preserve normal task cadence.
        const TickType_t now = xTaskGetTickCount();
        if (now - lastWake >= interval)
            lastWake = now;
        xTaskDelayUntil(&lastWake, interval);
    }
}
