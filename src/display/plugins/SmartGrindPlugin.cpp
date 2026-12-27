#include "SmartGrindPlugin.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <display/core/Controller.h>
#include <display/core/Event.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

void SmartGrindPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    this->controller = controller;
    if (xTaskCreate(
            [](void *arg) {
                auto *self = static_cast<SmartGrindPlugin *>(arg);
                for (;;) {
                    self->runOnce();
                    vTaskDelay(pdMS_TO_TICKS(20));
                }
            },
            "grind-relay", 6144, this, 1, nullptr) != pdPASS) {
        ESP_LOGE("SmartGrind", "Cannot start relay worker");
        return;
    }
    pluginManager->on("controller:grind:start", [this](Event const &event) { start(); });
    pluginManager->on("controller:grind:end", [this](Event const &event) { stop(); });
}

void SmartGrindPlugin::start() {
    std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
    if (controller->isGrindActive())
        commands.start(millis(), controller->getSettings().getSmartGrindMode() == SG_MODE_ON_OFF);
}

void SmartGrindPlugin::stop() {
    std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
    if (!controller->isGrindActive())
        commands.stop(millis(), controller->getSettings().getSmartGrindMode() == SG_MODE_OFF_ON);
}

void SmartGrindPlugin::runOnce() {
    const auto cmd = commands.take(millis());
    if (cmd.action == RelayCommands::Action::Idle)
        return;
    const bool on = cmd.action == RelayCommands::Action::On;
    HTTPClient http;
    const String path = "http://" + controller->getSettings().getSmartGrindIp() + "/cm?cmnd=" + (on ? COMMAND_ON : COMMAND_OFF);
    http.setConnectTimeout(600);
    http.setTimeout(800);
    int code = -1;
    if (http.begin(path)) {
        if (on && !commands.validOn(cmd, millis())) {
            http.end();
            return;
        }
        code = http.GET();
        http.end();
    }
    commands.complete(cmd, code == HTTP_CODE_OK, millis());
    // MaxAge limits sending ON, not how long a failed request can take.
    if (on && code != HTTP_CODE_OK && commands.isCurrent(cmd))
        controller->deactivateGrind();
    if (code != HTTP_CODE_OK)
        ESP_LOGE("SmartGrind", "Relay %s failed: %d", on ? "ON" : "OFF", code);
}
