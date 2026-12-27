#ifndef BLESCALEPLUGIN_H
#define BLESCALEPLUGIN_H
#include "../core/Plugin.h"
#include "remote_scales.h"
#include "remote_scales_plugin_registry.h"
#include <atomic>
#include <memory>
#include <mutex>

void on_ble_measurement(float value);

constexpr unsigned long UPDATE_INTERVAL_MS = 1000;
// Listening window after a scan request before scale:scan:complete; the lib's scan itself is continuous.
constexpr unsigned long SCAN_WINDOW_MS = 5000;
// Restart period of the continuous scale scan; NimBLE keeps advertisers whose scan response never arrived until the scan ends.
constexpr unsigned long SCAN_REFRESH_MS = 60000;

class BLEScalePlugin : public Plugin {
  public:
    BLEScalePlugin();
    ~BLEScalePlugin();

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

    void connect(const std::string &uuid);
    void scan();
    void forget();
    void onMeasurement(float value);
    struct Status {
        bool connected = false;
        std::string name, uuid, saved, savedName;
        int rssi = 0;
        bool hasBattery = false;
        uint8_t battery = REMOTE_SCALES_BATTERY_UNKNOWN;
    };
    Status getStatus() const {
        std::lock_guard<std::mutex> lock(mutex);
        return status;
    }
    bool isConnected() const {
        std::lock_guard<std::mutex> lock(mutex);
        return status.connected;
    }
    bool hasBatteryLevel() const {
        std::lock_guard<std::mutex> lock(mutex);
        return status.hasBattery;
    }
    uint8_t getBatteryLevel() const {
        std::lock_guard<std::mutex> lock(mutex);
        return status.battery;
    }
    std::vector<DiscoveredDevice> getDiscoveredScales() const;
    void tare() const;

  private:
    mutable std::mutex mutex;
    Status status;
    // Borrowed only while holding mutex. Revoke before driver teardown.
    RemoteScales *flowSource = nullptr;
    std::string requestedAddress;
    bool forgetRequested = false;
    mutable std::atomic<bool> tareRequested{false};
    std::atomic<bool> stopRequested{false};
    void publishStatus();
    void disconnect();
    void selectScale(const std::string &uuid);
    void update();
    void onProcessStart() const;
    void pollScaleMetadata();

    void maintainScan(unsigned long now);
    void establishConnection();
    void emitScanComplete();
    void emitConnectError(const std::string &address, const char *reason);

    std::atomic<bool> active{false};
    std::atomic<bool> shutdownPending{false}; // set on entering standby, consumed by loop() before disconnecting
    bool doConnect = false;
    std::string uuid;

    std::atomic<bool> scanRequested{false}; // set by scan() from any task, consumed in loop()
    bool scanWindowOpen = false;
    unsigned long scanDeadline = 0;
    unsigned long scanRunningSince = 0; // 0 = scanner not running

    unsigned long lastUpdate = 0;

    // Cached scale-metadata values used to avoid firing an event for each
    // unchanged poll tick. Reset when the scale disconnects.
    uint8_t lastBatteryLevel = REMOTE_SCALES_BATTERY_UNKNOWN;
    ScaleWeightUnit lastWeightUnit = ScaleWeightUnit::UNKNOWN;

    // Rate limiting for callbacks
    unsigned long lastMeasurementTime = 0;
    static constexpr unsigned long MIN_MEASUREMENT_INTERVAL_MS = 10; // Max 100 measurements per second

    Controller *controller = nullptr;
    PluginManager *pluginManager = nullptr;
    RemoteScalesPluginRegistry *pluginRegistry = nullptr;
    std::unique_ptr<RemoteScalesScanner> scanner;
    std::unique_ptr<RemoteScales> scale = nullptr;
};

extern BLEScalePlugin BLEScales;

#endif // BLESCALEPLUGIN_H
