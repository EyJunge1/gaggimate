#include "SmartGrindPlugin.h"
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <display/core/Controller.h>
#include <display/core/Event.h>

void SmartGrindPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    this->controller = controller;
    pluginManager->on("controller:grind:start", [this](Event const &event) { start(); });
    pluginManager->on("controller:grind:end", [this](Event const &event) { stop(); });
}

void SmartGrindPlugin::start() {
    {
        std::lock_guard<std::mutex> guard(relayMutex);
        if (!controller->isGrindActive() || controller->getSettings().getSmartGrindMode() != SG_MODE_ON_OFF)
            return;
        if (controlRelay(COMMAND_ON))
            return;
    }
    // The request may have reached the relay despite a lost response. End sends OFF outside the lock.
    controller->deactivateGrind();
}

void SmartGrindPlugin::stop() {
    std::lock_guard<std::mutex> guard(relayMutex);
    if (controller->isGrindActive())
        return;
    Settings &settings = controller->getSettings();
    if (!controlRelay(COMMAND_OFF) && !controlRelay(COMMAND_OFF))
        return;
    if (settings.getSmartGrindMode() == SG_MODE_OFF_ON) {
        delay(500);
        controlRelay(COMMAND_ON);
    }
}

bool SmartGrindPlugin::controlRelay(String command) {
    HTTPClient http;
    Settings &settings = controller->getSettings();
    String serverPath = "http://" + settings.getSmartGrindIp() + "/cm?cmnd=" + command;
    http.setConnectTimeout(500);
    http.setTimeout(500);
    if (!http.begin(serverPath))
        return false;
    int responseCode = http.GET();
    http.end();
    if (responseCode != 200) {
        printf("Failed to switch Relay\n");
    }
    return responseCode == 200;
}
