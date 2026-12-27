// pio run -e history-sim && .pio/build/history-sim/program
#include <Arduino.h>
#include <cassert>
#include <display/core/Controller.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <filesystem>
#include <thread>
#include <unistd.h>

Controller controller;

struct HistoryRegression {
    ShotHistoryPlugin &history = ShotHistory;
    PluginManager &events = *history.pluginManager;

    void queueStart(float temperature) {
        events.trigger("controller:brew:start");
        history.pending.back().at -= 8000;
        events.trigger("boiler:currentTemperature:change", "value", temperature);
    }
    void start(float temperature) {
        queueStart(temperature);
        history.record();
    }
    void stop() {
        events.trigger("controller:brew:end");
        events.trigger("controller:brew:clear");
    }
    void check(const char *path, unsigned count, unsigned temperature) {
        auto file = LittleFS.open(path);
        ShotLogHeader header{};
        assert(file.read(reinterpret_cast<uint8_t *>(&header), sizeof(header)) == sizeof(header));
        assert(header.sampleCount == count && header.durationMs >= 8000);
        assert(file.size() == sizeof(header) + count * sizeof(ShotLogSample));
        for (unsigned i = 0; i < count; ++i) {
            ShotLogSample sample{};
            assert(file.read(reinterpret_cast<uint8_t *>(&sample), sizeof(sample)) == sizeof(sample));
            assert(sample.ct == temperature);
        }
    }
    void run() {
        start(91);
        history.record();
        stop();
        start(93); // no recorder tick between end/clear/restart
        std::thread producer([this] {
            for (int i = 0; i < 5000; ++i)
                events.trigger("controller:volumetric-measurement:scale-flow:change", "value", float(i));
        });
        for (int i = 0; i < 150; ++i)
            history.record();
        producer.join();
        assert(history.latest.scaleFlow == 4999 && history.latest.flowTime <= millis());
        stop();
        history.record();
        check("/h/000000.slog", 2, 910);
        check("/h/000001.slog", 151, 930);

        start(92);
        stop();
        static std::atomic<bool> blocked{false}, resume{false};
        File::beforeWrite = [](const char *, size_t size) {
            blocked = true;
            while (!resume)
                std::this_thread::yield();
            return size;
        };
        std::thread recorder([this] { history.record(); });
        while (!blocked)
            std::this_thread::yield();
        queueStart(94);
        resume = true;
        recorder.join();
        File::beforeWrite = nullptr;
        stop();
        history.record();
        check("/h/000002.slog", 1, 920);
        check("/h/000003.slog", 1, 940);
        JsonDocument request, rejected, accepted;
        request["tp"] = "req:history:rebuild";
        failTaskCreation = true;
        history.handleRequest(request, rejected);
        assert(!rejected["error"].isNull() && rejected["msg"].isNull());
        failTaskCreation = false;
        history.handleRequest(request, accepted);
        assert(accepted["msg"] == "Rebuild started");
        assert(history.startAsyncDeleteAll() && history.startAsyncRebuild());
        history.runMaintenance();
        assert(!history.startAsyncDeleteAll());
        assert(history.startAsyncRebuild());
        history.runMaintenance();
        assert(!LittleFS.exists("/h/000003.slog"));
    }
};

int main() {
    char dir[] = "history-test-XXXXXX";
    auto cwd = std::filesystem::current_path();
    if (!mkdtemp(dir))
        return 1;
    std::filesystem::current_path(dir);
    unsetenv("GAGGIMATE_SIM_SD");
    setenv("SDL_VIDEODRIVER", "dummy", 1);
    controller.setup();
    controller.setMode(MODE_BREW);
    HistoryRegression{}.run();
    std::filesystem::current_path(cwd);
    std::filesystem::remove_all(dir);
    puts("History regression passed");
}
