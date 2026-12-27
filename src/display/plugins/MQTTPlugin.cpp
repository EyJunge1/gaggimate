#include "MQTTPlugin.h"
#include "../core/Controller.h"
#include <ArduinoJson.h>
#include <ctime>
#include <display/util/PsramAllocator.h>
#include <esp_log.h>

const String LOG_TAG = F("MQTTPlugin");

bool MQTTPlugin::connect(Controller *controller) {
    const Settings &settings = controller->getSettings();
    const String ip = settings.getHomeAssistantIP();
    const int haPort = settings.getHomeAssistantPort();
    String clientId = WiFi.macAddress();
    clientId.replace(":", "");
    clientId = "GaggiMate" + clientId;
    const String haUser = settings.getHomeAssistantUser();
    const String haPassword = settings.getHomeAssistantPassword();

    client.begin(ip.c_str(), haPort, net);
    client.setKeepAlive(10);
    ESP_LOGI(LOG_TAG.c_str(), "Connecting to %s:%d", ip.c_str(), haPort);
    client.setTimeout(1500);
    return client.connect(clientId.c_str(), haUser.c_str(), haPassword.c_str());
}

bool MQTTPlugin::publishDiscovery(Controller *controller) {
    const Settings &settings = controller->getSettings();
    const String haTopic = settings.getHomeAssistantTopic();
    String mac = WiFi.macAddress();
    mac.replace(":", "_");
    const char *cmac = mac.c_str();

    JsonDocument device(&psramAllocator);
    JsonDocument origin(&psramAllocator);
    JsonDocument components(&psramAllocator);

    // Device information
    device["ids"] = cmac;
    device["name"] = "GaggiMate";
    device["mf"] = "GaggiMate";
    device["mdl"] = "GaggiMate";
    device["sn"] = cmac;
    device["sw"] = controller->getSystemInfo().version;
    device["hw"] = controller->getSystemInfo().hardware;

    // Origin information
    origin["name"] = "GaggiMate";
    origin["sw"] = controller->getSystemInfo().version;
    origin["url"] = "https://gaggimate.eu/";

    // Keep existing HA registry IDs on upgrade. See docs/mqtt-migration.md.
    String prefix;
#ifdef GAGGIMATE_MQTT_SCOPED_DISCOVERY
    prefix = mac + "_";
#endif
    // Components information
    JsonDocument cmps(&psramAllocator);
    JsonDocument boilerTemperature(&psramAllocator);
    JsonDocument boilerTargetTemperature(&psramAllocator);
    JsonDocument mode(&psramAllocator);

    boilerTemperature["name"] = "Boiler Temperature";
    boilerTemperature["p"] = "sensor";
    boilerTemperature["device_class"] = "temperature";
    boilerTemperature["unit_of_measurement"] = "°C";
    boilerTemperature["value_template"] = "{{ value_json.temperature | round(2) }}";
    boilerTemperature["unique_id"] = prefix + "boiler0Tmp";
    boilerTemperature["state_topic"] = "gaggimate/" + String(cmac) + "/boilers/0/temperature";

    boilerTargetTemperature["name"] = "Boiler Target Temperature";
    boilerTargetTemperature["p"] = "sensor";
    boilerTargetTemperature["device_class"] = "temperature";
    boilerTargetTemperature["unit_of_measurement"] = "°C";
    boilerTargetTemperature["value_template"] = "{{ value_json.temperature | round(2) }}";
    boilerTargetTemperature["unique_id"] = prefix + "boiler0TargetTmp";
    boilerTargetTemperature["state_topic"] = "gaggimate/" + String(cmac) + "/boilers/0/targetTemperature";

    mode["name"] = "Mode";
    mode["p"] = "text";
    mode["device_class"] = "text";
    mode["value_template"] = "{{ value_json.mode_str }}";
    mode["unique_id"] = prefix + "mode";
    mode["state_topic"] = "gaggimate/" + String(cmac) + "/controller/mode";

    cmps["boiler"] = boilerTemperature;
    cmps["boiler_target"] = boilerTargetTemperature;
    cmps["mode"] = mode;

    // Prepare the payload for Home Assistant discovery
    JsonDocument payload(&psramAllocator);
    payload["dev"] = device;
    payload["o"] = origin;
    payload["cmps"] = cmps;
    payload["state_topic"] = "gaggimate/" + String(cmac) + "/state";
    payload["qos"] = 2;

    char publishTopic[80];
    snprintf(publishTopic, sizeof(publishTopic), "%s/device/%s/config", haTopic.c_str(), cmac);

    String payloadStr;
    serializeJson(payload, payloadStr);

    ESP_LOGD(LOG_TAG.c_str(), "Publishing discovery %s: %s", publishTopic, payloadStr.c_str());
    return client.publish(publishTopic, payloadStr);
}

bool MQTTPlugin::publish(const std::string &topic, const std::string &message) {
    if (!client.connected())
        return false;
    String mac = WiFi.macAddress();
    mac.replace(":", "_");
    const char *cmac = mac.c_str();
    char publishTopic[80];
    snprintf(publishTopic, sizeof(publishTopic), "gaggimate/%s/%s", cmac, topic.c_str());

    ESP_LOGD(LOG_TAG.c_str(), "Publishing %s: %s", publishTopic, message.c_str());
    return client.publish(publishTopic, message.c_str());
}
bool MQTTPlugin::publishState(bool refresh) {
    State current;
    {
        std::lock_guard<std::mutex> lock(mutex);
        current = latest;
    }
    char json[100];
    if (refresh || current.temperature != sent.temperature) {
        snprintf(json, sizeof(json), R"({"temperature":%f})", current.temperature);
        if (!publish("boilers/0/temperature", json))
            return false;
    }
    if (refresh || current.target != sent.target) {
        snprintf(json, sizeof(json), R"({"temperature":%f})", current.target);
        if (!publish("boilers/0/targetTemperature", json))
            return false;
    }
    if (refresh || current.mode != sent.mode) {
        static const char *names[] = {"Standby", "Brew", "Steam", "Water", "Grind"};
        const char *name = current.mode >= 0 && current.mode < 5 ? names[current.mode] : "Unknown";
        snprintf(json, sizeof(json), R"({"mode":%d,"mode_str":"%s"})", current.mode, name);
        if (!publish("controller/mode", json))
            return false;
    }
    if (refresh || current.brewing != sent.brewing) {
        snprintf(json, sizeof(json), R"({"state":"%s","timestamp":%lld})", current.brewing ? "brewing" : "not brewing",
                 static_cast<long long>(std::time(nullptr)));
        if (!publish("controller/brew/state", json))
            return false;
    }
    sent = current;
    return true;
}

void MQTTPlugin::tick(Controller *controller) {
    if (!WiFi.isConnected()) {
        if (client.connected())
            client.disconnect();
        retryMs = 0;
        return;
    }
    if (retryMs && uint32_t(millis() - failedAt) < retryMs)
        return;
    const bool refresh = !client.connected();
    if ((refresh ? connect(controller) && publishDiscovery(controller) : client.loop()) && publishState(refresh)) {
        retryMs = 0;
        return;
    }
    if (client.connected())
        client.disconnect();
    net.stop();
    failedAt = millis();
    retryMs = retryMs == 0 ? 1000 : retryMs >= 30000 ? 60000 : retryMs * 2;
    ESP_LOGW(LOG_TAG.c_str(), "MQTT unavailable; retry in %u ms", unsigned(retryMs));
}

void MQTTPlugin::setup(Controller *controller, PluginManager *pluginManager) {
    this->controller = controller;
    latest = {controller->getCurrentTemp(), controller->getTargetTemp(), controller->getMode(), controller->isBrewActive()};
    pluginManager->on("boiler:currentTemperature:change", [this](const Event &event) {
        std::lock_guard<std::mutex> lock(mutex);
        latest.temperature = event.getFloat("value");
    });
    pluginManager->on("boiler:targetTemperature:change", [this](const Event &event) {
        std::lock_guard<std::mutex> lock(mutex);
        latest.target = event.getFloat("value");
    });
    pluginManager->on("controller:mode:change", [this](const Event &event) {
        std::lock_guard<std::mutex> lock(mutex);
        latest.mode = event.getInt("value");
    });
    pluginManager->on("controller:brew:start", [this](const Event &event) {
        std::lock_guard<std::mutex> lock(mutex);
        latest.brewing = true;
    });
    pluginManager->on("controller:brew:end", [this](const Event &event) {
        std::lock_guard<std::mutex> lock(mutex);
        latest.brewing = false;
    });
    // Plugins live for the firmware lifetime. Only this task may touch MQTT or TCP.
    if (xTaskCreate(
            [](void *arg) {
                auto *self = static_cast<MQTTPlugin *>(arg);
                for (;;) {
                    self->tick(self->controller);
                    vTaskDelay(pdMS_TO_TICKS(100));
                }
            },
            "mqtt", 8192, this, 1, nullptr) != pdPASS)
        ESP_LOGE(LOG_TAG.c_str(), "Cannot start MQTT task");
}
