#include <cassert>
#include <display/plugins/RelayCommands.h>
#define ESP_LOGE(...) ((void)0)
constexpr int HTTP_CODE_OK = 200;
#include <display/core/process/GrindProcess.h>
#include <memory>
#include <mutex>
#include <vector>
using namespace std;
enum class VolumetricMeasurementSource { INACTIVE, BLUETOOTH, HARDWARE };
struct Settings {
    bool isVolumetricTarget() { return true; }
    int getTargetGrindDuration() { return 25000; }
    double getTargetGrindVolume() { return 18; }
    double getGrindDelay() { return 0; }
    int getSmartGrindMode() { return 2; }
    String getSmartGrindIp() { return "mock"; }
};
struct Comms {
    bool isConnected() { return true; }
};
vector<String> commands;
bool failOn;
struct HTTPClient {
    String url;
    bool begin(String s) {
        url = s;
        return true;
    }
    void setConnectTimeout(int) {}
    void setTimeout(int) {}
    int GET() {
        commands.push_back(url);
        if (failOn && url.find("On") != String::npos) {
            clockMs += 1600;
            return 500;
        }
        return 200;
    }
    void end() {}
};
void delay(int) {}
class Controller;
constexpr int SG_MODE_OFF_ON = 1, SG_MODE_ON_OFF = 2;
const String COMMAND_ON = "On", COMMAND_OFF = "Off";
struct SmartGrindPlugin {
    Controller *controller;
    RelayCommands commands;
    void start();
    void stop();
    void runOnce();
};
struct Controller {
    mutable recursive_mutex processMutex;
    recursive_mutex &getProcessLock() { return processMutex; }
    Settings settings;
    Comms comms;
    SmartGrindPlugin relay{this};
    unique_ptr<Process> currentProcess;
    bool loaded = true, ready = false, processCompleted = true;
    VolumetricMeasurementSource currentVolumetricSource = VolumetricMeasurementSource::HARDWARE;
    auto getGrindScaleSource() { return VolumetricMeasurementSource::BLUETOOTH; }
    Settings &getSettings() { return settings; }
    bool isReady() { return ready; }
    void activateGrind();
    void deactivateGrind();
    bool isGrindActive() const;
    bool startProcessLocked(unique_ptr<Process>, vector<const char *> &);
    void clearLocked(vector<const char *> &) { currentVolumetricSource = VolumetricMeasurementSource::INACTIVE; }
    void deactivateLocked(vector<const char *> &events) {
        currentProcess.reset();
        events.push_back("controller:grind:end");
    }
    void dispatchEvents(vector<const char *> &events) {
        for (String e : events) {
            if (e == "controller:grind:start")
                relay.start();
            if (e == "controller:grind:end")
                relay.stop();
        }
    }
    void applyConnectionPriority() {}
    void updateLastAction() {}
    void updateControl() {}
    void afterDeactivate() {}
};
struct Brew : GrindProcess {
    int getType() override { return MODE_BREW; }
};
int main() {
    Controller c;
    c.activateGrind();
    assert(!c.currentProcess && commands.empty());
    c.ready = true;
    c.currentProcess = make_unique<Brew>();
    c.activateGrind();
    c.deactivateGrind();
    assert(c.currentProcess && commands.empty() && c.currentVolumetricSource == VolumetricMeasurementSource::HARDWARE);
    c.currentProcess.reset();
    clockMs = UINT32_MAX - 500;
    c.activateGrind();
    c.activateGrind();
    assert(commands.empty());
    c.relay.runOnce();
    assert(c.isGrindActive() && commands.size() == 1);
    c.currentProcess->updateVolume(10);
    clockMs += 1499;
    c.currentProcess->progress();
    assert(c.isGrindActive());
    ++clockMs;
    c.currentProcess->progress();
    assert(!c.currentProcess->isAltRelayActive());
    c.deactivateGrind();
    c.relay.start();
    c.relay.runOnce();
    c.relay.runOnce();
    assert(commands.size() == 2 && commands.back().find("Off") != String::npos);
    failOn = true;
    c.activateGrind();
    c.relay.runOnce();
    c.relay.runOnce();
    assert(!c.currentProcess && commands.size() == 4 && commands.back().find("Off") != String::npos);
    GrindProcess stuck(ProcessTarget::VOLUMETRIC, 0, 18);
    for (int i = 0; i < 300; ++i) {
        assert(stuck.isActive());
        clockMs += 1000;
        stuck.updateVolume(10);
        stuck.progress();
    }
    assert(!stuck.isActive() && stuck.getNewDelayTime() < 0);
    GrindProcess timed(ProcessTarget::TIME, 100);
    clockMs += 100;
    timed.progress();
    assert(!timed.isActive());
    GrindProcess done(ProcessTarget::VOLUMETRIC, 0, 18);
    done.updateVolume(18);
    done.progress();
    assert(!done.isActive() && done.reachedTarget);
}
