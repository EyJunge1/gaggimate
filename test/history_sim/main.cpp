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
    String status;
    std::string indexBytes() {
        auto file = history.openIndex();
        std::string bytes(file.size(), 0);
        assert(file && file.read(reinterpret_cast<uint8_t *>(bytes.data()), bytes.size()) == bytes.size());
        return bytes;
    }
    void rebuild(const char *expected) {
        status = "";
        assert(!history.startAsyncRebuild());
        history.runMaintenance();
        assert(status == expected && !LittleFS.exists("/h/.index.tmp"));
    }
    void indexTests() {
        auto original = indexBytes();
        File::beforeWrite = [](const char *, size_t n) { return n == sizeof(ShotIndexEntry) ? n - 1 : n; };
        rebuild("error");
        File::beforeWrite = nullptr;
        assert(indexBytes() == original);
        FS::failRenameFrom = "/h/.index.tmp";
        rebuild("error");
        FS::failRenameFrom = nullptr;
        assert(indexBytes() == original && !LittleFS.exists("/h/.index.bak"));
        static std::atomic<bool> waiting{false}, release{false};
        File::beforeWrite = [](const char *, size_t n) {
            waiting = true;
            while (!release)
                std::this_thread::yield();
            return n;
        };
        assert(!history.startAsyncRebuild());
        std::thread worker([this] { history.runMaintenance(); });
        while (!waiting)
            std::this_thread::yield();
        JsonDocument request, response;
        request["tp"] = "req:history:notes:save";
        request["id"] = "0";
        history.handleRequest(request, response);
        assert(response["error"] == "History busy" && indexBytes() == original);
        queueStart(95);
        stop();
        release = true;
        worker.join();
        File::beforeWrite = nullptr;
        assert(status == "error" && indexBytes() == original);
        history.record();
        ShotIndexEntry entry{};
        assert(history.readRecentEntries(&entry, 1) == 1 && entry.id == 4);
        rebuild("completed");
    }
    unsigned saved = 0;
    void writeTests() {
        const unsigned before = saved;
        auto bytes = indexBytes();
        // Placeholder, final sample buffer, patched header, index header/entry/count.
        static unsigned failAt, writes;
        for (unsigned failure : {1u, 2u, 3u, 4u, 5u, 10u, 11u}) {
            failAt = failure;
            writes = 0;
            File::beforeWrite = [](const char *, size_t n) { return ++writes == failAt ? n - 1 : n; };
            start(91);
            stop();
            history.record();
            File::beforeWrite = nullptr;
            assert(writes == failure && saved == before && indexBytes() == bytes);
            assert(!LittleFS.exists("/h/.recording.tmp") && !LittleFS.exists("/h/.index.tmp"));
        }
        File::failSeek = true;
        start(91);
        stop();
        history.record();
        File::failSeek = false;
        FS::failRenameFrom = "/h/.recording.tmp";
        start(91);
        stop();
        history.record();
        FS::failRenameFrom = nullptr;
        start(91);
        File::beforeWrite = [](const char *, size_t) -> size_t { return 0; };
        for (int i = 0; i < 150; ++i)
            history.record();
        stop();
        history.record();
        File::beforeWrite = nullptr;
        assert(!history.isFileOpen && history.activeId == -1 && saved == before && indexBytes() == bytes);
        assert(!LittleFS.exists("/h/.recording.tmp") && !LittleFS.exists("/h/000009.slog"));
        rebuild("completed");
        start(91);
        stop();
        history.record();
        assert(saved == before + 1);
    }
    bool save(unsigned id, const char *dose, unsigned rating) {
        JsonDocument request, response;
        request["tp"] = "req:history:notes:save";
        request["id"] = String(id);
        request["notes"]["rating"] = rating;
        request["notes"]["text"] = "espresso";
        if (dose)
            request["notes"]["doseOut"] = dose;
        history.handleRequest(request, response);
        return response["msg"] == "Ok" && response["error"].isNull();
    }
    void notesTests() {
        start(93);
        const unsigned id = history.activeId;
        events.trigger("controller:volumetric-measurement:active:change", "value", 4.0f);
        history.record();
        stop();
        history.record();
        auto checkNotes = [&](unsigned volume, unsigned rating) {
            ShotIndexEntry entry{};
            assert(history.readRecentEntries(&entry, 1) == 1 && entry.id == id);
            assert(entry.volume == volume && entry.rating == rating && (entry.flags & SHOT_FLAG_HAS_NOTES));
            auto bytes = indexBytes();
            rebuild("completed");
            assert(indexBytes() == bytes);
        };
        assert(save(id, nullptr, 0));
        checkNotes(40, 0);
        assert(save(id, "32.5", 4));
        checkNotes(325, 4);
        File::beforeWrite = [](const char *, size_t n) { return n - 1; };
        assert(!save(id, "12", 1));
        File::beforeWrite = nullptr;
        FS::failRenameFrom = "/h/.index.tmp";
        assert(!save(id, "12", 1));
        FS::failRenameFrom = nullptr;
        checkNotes(325, 4);
        assert(save(id, nullptr, 0));
        checkNotes(40, 0);
        start(94);
        assert(save(history.activeId, "22", 3));
        stop();
        history.record();
        auto bytes = indexBytes();
        rebuild("completed");
        assert(indexBytes() == bytes);
    }
    void cleanupTests() {
        JsonDocument request, response;
        request["tp"] = "req:history:delete";
        request["id"] = "000010";
        FS::failRenameFrom = "/h/.index.tmp";
        history.handleRequest(request, response);
        assert(!response["error"].isNull() && LittleFS.exists("/h/000010.slog"));
        FS::failRenameFrom = nullptr;
        response.clear();
        history.handleRequest(request, response);
        assert(response["msg"] == "Ok" && !save(10, "35", 5));
        assert(!LittleFS.exists("/h/000010.json") && !LittleFS.exists("/h/10.json"));
        for (auto path : {"/h/000010.json", "/h/10.json", "/h/10.json.bak", "/h/other.json"})
            LittleFS.open(path, FILE_WRITE).close();
        rebuild("completed");
        assert(!LittleFS.exists("/h/000010.json") && !LittleFS.exists("/h/10.json") && !LittleFS.exists("/h/10.json.bak"));
        assert(LittleFS.exists("/h/other.json") && LittleFS.exists("/h/000011.json"));
        start(91);
        unsigned id = history.activeId;
        assert(save(id, "16", 2));
        history.shotStart = millis();
        stop();
        history.record();
        assert(!save(id, "22", 1) && !LittleFS.exists("/h/000012.json"));
        LittleFS.open("/h/1234.json", FILE_WRITE).close();
        FS::lowSpace = true;
        start(92);
        stop();
        history.record();
        FS::lowSpace = false;
        assert(!LittleFS.exists("/h/1234.json") && !LittleFS.exists("/h/000011.json"));
        assert(!LittleFS.exists("/h/000000.slog") && LittleFS.exists("/h/000012.slog"));
        ShotIndexEntry recent[2]{};
        assert(history.readRecentEntries(recent, 2) == 1 && recent[0].id == id);
    }
    void benchmark() {
        ShotLogHeader log{};
        log.magic = SHOT_LOG_MAGIC;
        log.version = SHOT_LOG_VERSION;
        log.headerSize = sizeof(log);
        unsigned id = 0;
        for (unsigned count : {100, 500, 1000}) {
            while (id < count) {
                char path[40];
                snprintf(path, sizeof(path), "/h/%06u.slog", id++);
                auto file = LittleFS.open(path, FILE_WRITE);
                assert(file.write(reinterpret_cast<uint8_t *>(&log), sizeof(log)) == sizeof(log));
            }
            if (count == 100) {
                auto duplicate = LittleFS.open("/h/1.slog", FILE_WRITE);
                assert(duplicate.write(reinterpret_cast<uint8_t *>(&log), sizeof(log)) == sizeof(log));
            }
            File::indexReads = File::indexWrites = File::indexSeeks = 0;
            rebuild("completed");
            printf("%u shots: index reads=%u writes=%u seeks=%u\n", count, File::indexReads, File::indexWrites, File::indexSeeks);
            assert(File::indexReads == 1 && File::indexWrites == count + 2 && File::indexSeeks == 1);
        }
    }
    void run() {
        events.on("evt:history-shot-saved", [this](const Event &) { ++saved; });
        events.on("evt:history-rebuild-progress", [this](const Event &e) { status = e.getString("status"); });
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
        indexTests();
        writeTests();
        notesTests();
        cleanupTests();
        assert(!history.startAsyncDeleteAll());
        assert(history.startAsyncRebuild());
        history.runMaintenance();
        assert(!LittleFS.exists("/h/000003.slog"));
        benchmark();
        size_t deleted = 0;
        assert(history.deleteAllHistory(deleted) && deleted == 1001);
        assert(indexBytes().size() == sizeof(ShotIndexHeader) && !save(999, "42", 3));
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
