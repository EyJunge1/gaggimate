#ifndef MQTTPLUGIN_H
#define MQTTPLUGIN_H
#include "../core/Plugin.h"
#include <MQTT.h>
#include <WiFi.h>

#include <mutex>

class MQTTPlugin : public Plugin {
  public:
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override {}

  private:
    struct State {
        float temperature, target;
        int mode;
        bool brewing;
    };
    std::mutex mutex;
    State latest{}, sent{};
    uint32_t failedAt = 0, retryMs = 0;
    void tick(Controller *controller);
    Controller *controller = nullptr;
    bool connect(Controller *controller);
    bool publish(const std::string &topic, const std::string &message);
    bool publishState(bool refresh);
    bool publishDiscovery(Controller *controller);
    MQTTClient client;
    WiFiClient net;
};
#endif
