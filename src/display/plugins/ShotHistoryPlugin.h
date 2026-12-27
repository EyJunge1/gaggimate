#ifndef SHOTHISTORYPLUGIN_H
#define SHOTHISTORYPLUGIN_H

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <atomic>
#include <deque>
#include <display/core/Plugin.h>
#include <display/core/utils.h>
#include <display/models/shot_log_format.h>
#include <mutex>
#include <vector>

constexpr size_t SHOT_HISTORY_INTERVAL = 100;
constexpr size_t MIN_FREE_SPACE_BYTES = 500 * 1024;         // 500 KB reserved free space
constexpr unsigned long EXTENDED_RECORDING_DURATION = 3000; // 3 seconds
constexpr unsigned long WEIGHT_STABILIZATION_TIME = 1000;   // 1 second
constexpr float WEIGHT_STABILIZATION_THRESHOLD = 0.1f;      // 0.1g threshold

class ShotHistoryPlugin : public Plugin {
  public:
    ShotHistoryPlugin() = default;

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override {
        // event-driven, nothing to poll
    }

    void record();

    void handleRequest(JsonDocument &request, JsonDocument &response);

    const char *startAsyncDeleteAll();
    const char *startAsyncRebuild();
    void runMaintenance(); // also pumped by the single-threaded simulator

    File openIndex();
    // Read up to maxCount most recent non-deleted index entries, newest first.
    // Returns the number of entries written to outEntries.
    size_t readRecentEntries(ShotIndexEntry *outEntries, size_t maxCount);

  private:
#ifdef HISTORY_TEST
    friend struct HistoryRegression;
#endif
    // Index helper functions
    bool readIndexHeader(File &indexFile, ShotIndexHeader &header);
    std::mutex storage;
    std::mutex publication; // readers need not wait for the full rebuild
    int activeId = -1;      // guarded by storage, including between sample writes
    bool deleteAllHistory(size_t &deleted);
    bool resetIndex();
    bool publishIndex(File &out, const ShotIndexHeader &expected);
    enum class Edit { Upsert, Delete, Notes };
    bool editIndex(Edit edit, const ShotIndexEntry &change);
    bool buildIndex(int &total, int &current);
    void progress(const char *status, int total, int current);
    void discardRecording();
    bool saveNotes(uint32_t id, const JsonDocument &notes, const ShotIndexEntry *change);
    bool loadNotes(uint32_t id, JsonDocument &notes);
    String resolveNotesPath(uint32_t id);
    struct Measurements {
        float temperature = 0, weight = 0, estimate = 0, resistance = 0, scaleFlow = 0;
        unsigned long flowTime = 0;
    };
    struct Command {
        enum Kind { Start, End, Clear } kind;
        unsigned long at = millis();
        uint32_t epoch = 0;
        String profileId, profileName;
        double delay = 0;
        bool volumetric = false;
        float dose = 0, weight = 0;
        uint8_t reason = 0;
    };
    std::mutex inbox;
    std::deque<Command> pending;
    Measurements latest;
    std::atomic<bool> recorderBusy{false};
    void enqueue(Command::Kind kind);
    void startRecording(const Command &cmd);
    void endRecording(const Command &cmd);
    void finish(unsigned long at);
    uint16_t getSystemInfo();
    bool scanHistory(std::vector<uint32_t> &ids, bool rebuilding);
    bool removeNotes(uint32_t id);
    bool deleteShot(uint32_t id);
    void cleanupHistory();
    size_t getFreeSpace();

    float selectWeightFlow(const Measurements &values, unsigned long now) const;
    void recordPhaseTransition(uint8_t phaseNumber, uint16_t sampleIndex,
                               uint8_t reason); // Helper for phase transitions

    Controller *controller = nullptr;
    PluginManager *pluginManager = nullptr;
    FS *fs = &LittleFS;
    String currentId = "";
    bool isFileOpen = false;
    File currentFile;
    ShotLogHeader header{};
    uint32_t sampleCount = 0;
    uint8_t ioBuffer[4096];
    size_t ioBufferPos = 0; // bytes used

    bool recording = false;
    bool extendedRecording = false;
    bool shotStartedVolumetric = false; // Track initial volumetric mode
    float shotDose = 0.0f;              // Dose (g) of the brew process's profile snapshot; captured at brew end
    unsigned long shotStart = 0;
    unsigned long extendedRecordingStart = 0;
    unsigned long lastWeightChangeTime = 0;
    float lastStableWeight = 0.0f;
    float lastActiveWeight = 0.0f;
    float currentActiveFlow = 0.0f;
    float maxRecordedWeight = 0.0f;

    // Phase transition tracking (v5+)
    uint8_t lastRecordedPhase = 0xFF; // Invalid initial value to detect first phase
    uint8_t finalExitReason = 0;      // Reason the shot ended (PhaseExitReason); captured at brew end

    // Running aggregates for the current shot, used to populate the index
    // entry at completion without re-parsing the .slog file (see record()).
    uint32_t tempSumScaled = 0; // sum of sample.ct (°C * 10)
    uint32_t tempSampleCount = 0;
    uint16_t maxPressureScaled = 0; // max of sample.cp (bar * 10)
    uint32_t flowSumScaled = 0;     // sum of positive sample.fl (ml/s * 100)
    uint32_t positiveFlowCount = 0;

    enum class Job { Idle, Rebuild, DeleteAll };
    std::atomic<Job> job{Job::Idle};
    const char *schedule(Job requested);
    void rebuildIndex();
    void runDeleteAll();

    xTaskHandle taskHandle;
    bool flushBuffer();
    static void loopTask(void *arg);
};

extern ShotHistoryPlugin ShotHistory;

#endif // SHOTHISTORYPLUGIN_H
