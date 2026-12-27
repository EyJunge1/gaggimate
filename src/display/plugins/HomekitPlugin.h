#ifndef HOMEKITPLUGIN_H
#define HOMEKITPLUGIN_H
#include "../core/Plugin.h"
#include "HomeSpan.h"
#include <mutex>
#include <optional>

constexpr int HOMESPAN_PORT = 8080;
constexpr char DEVICE_NAME[] = "GaggiMate";

struct HomekitTarget {
    bool active;
    float temperature;
};
using change_callback_t = std::function<void(HomekitTarget)>;
class HomekitAccessory : public Service::Thermostat {
  public:
    explicit HomekitAccessory(change_callback_t callback);
    void setState(bool active) const;
    boolean update() override;
    void setCurrentTemperature(float temperatureValue) const;
    void setTargetTemperature(float temperatureValue) const;

  private:
    change_callback_t callback;
    SpanCharacteristic *state;
    SpanCharacteristic *targetState;
    SpanCharacteristic *currentTemperature;
    SpanCharacteristic *targetTemperature;
    SpanCharacteristic *displayUnits;
};

class HomekitPlugin : public Plugin {
  public:
    HomekitPlugin(String wifiSsid, String wifiPassword);
    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

  private:
    String wifiSsid;
    String wifiPassword;
    SpanAccessory *spanAccessory;
    Service::AccessoryInformation *accessoryInformation;
    Characteristic::Identify *identify;
    HomekitAccessory *accessory;
    std::mutex mutex;
    std::optional<HomekitTarget> pending;
    Controller *controller;
};

#endif // HOMEKITPLUGIN_H
