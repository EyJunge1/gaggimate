#include "ShotHistoryPlugin.h"

#include <LittleFS.h>
#include <SD_MMC.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <display/core/Controller.h>
#include <display/core/ProfileManager.h>
#include <display/core/process/BrewProcess.h>
#include <display/core/utils.h>
#include <display/models/shot_log_format.h>
#include <display/util/FsUtil.h>
#include <display/util/PsramAllocator.h>
#include <vector>

namespace {
constexpr float TEMP_SCALE = 10.0f;
constexpr float PRESSURE_SCALE = 10.0f;
constexpr float FLOW_SCALE = 100.0f;
constexpr float WEIGHT_SCALE = 10.0f;
constexpr float RESISTANCE_SCALE = 100.0f;

constexpr uint16_t TEMP_MAX_VALUE = 2000;    // 200.0 °C
constexpr uint16_t PRESSURE_MAX_VALUE = 200; // 20.0 bar
constexpr uint16_t WEIGHT_MAX_VALUE = 10000; // 1000.0 g
constexpr uint16_t RESISTANCE_MAX_VALUE = 0xFFFF;
constexpr int16_t FLOW_MIN_VALUE = -2000; // -20.00 ml/s
constexpr int16_t FLOW_MAX_VALUE = 2000;  //  20.00 ml/s

// Largest believable change in scale weight within one sample interval. A real
// espresso never adds >5 g in 250 ms (that is already 20 ml/s, the saturation
// point of the vf field); anything larger is a scale/BLE glitch and must not be
// folded into the flow EMA, where a single bad reading would otherwise pin vf at
// the ±20 floor for seconds while the EMA bleeds off. See GM-110.
constexpr float MAX_PLAUSIBLE_WEIGHT_DELTA = 5.0f; // grams per sample

// Native scale flow older than this is ignored and vf falls back to the derived flow.
constexpr unsigned long SCALE_FLOW_STALE_MS = 1000;

uint16_t encodeUnsigned(float value, float scale, uint16_t maxValue) {
    if (!std::isfinite(value)) {
        return 0;
    }
    float scaled = value * scale;
    if (scaled < 0.0f) {
        scaled = 0.0f;
    }
    scaled += 0.5f;
    uint32_t fixed = static_cast<uint32_t>(scaled);
    if (fixed > maxValue) {
        fixed = maxValue;
    }
    return static_cast<uint16_t>(fixed);
}

int16_t encodeSigned(float value, float scale, int16_t minValue, int16_t maxValue) {
    if (!std::isfinite(value)) {
        return 0;
    }
    float scaled = value * scale;
    if (scaled >= 0.0f) {
        scaled += 0.5f;
    } else {
        scaled -= 0.5f;
    }
    int32_t fixed = static_cast<int32_t>(scaled);
    if (fixed < minValue) {
        fixed = minValue;
    }
    if (fixed > maxValue) {
        fixed = maxValue;
    }
    return static_cast<int16_t>(fixed);
}

String padId(String id, int length = 6) {
    while (id.length() < length) {
        id = "0" + id;
    }
    return id;
}

// Notes sit next to their .slog under the same padded id
String notesPath(uint32_t id) { return "/h/" + padId(String(id)) + ".json"; }

// Firmware since the shot index (#449) keyed notes by the unpadded id the web UI sends
String legacyNotesPath(uint32_t id) { return "/h/" + String(id) + ".json"; }
constexpr char NOTE_TEMP[] = "/h/.notes.tmp";
constexpr char RECORDING[] = "/h/.recording.tmp";
constexpr char INDEX[] = "/h/index.bin";
constexpr char TEMP[] = "/h/.index.tmp";
constexpr char BACKUP[] = "/h/.index.bak";

String logPath(uint32_t id) { return "/h/" + padId(String(id)) + ".slog"; }

String legacyLogPath(uint32_t id) { return "/h/" + String(id) + ".slog"; }

void applyNotes(ShotIndexEntry &entry, uint16_t original, const JsonDocument &notes) {
    entry.volume = original;
    entry.rating = notes["rating"].as<uint8_t>();
    if (!notes.isNull()) {
        entry.flags |= SHOT_FLAG_HAS_NOTES;
        const float dose = notes["doseOut"].as<float>();
        if (std::isfinite(dose) && dose > 0)
            entry.volume = encodeUnsigned(std::min(dose, WEIGHT_MAX_VALUE / WEIGHT_SCALE), WEIGHT_SCALE, WEIGHT_MAX_VALUE);
    }
}

bool parseId(const String &text, uint32_t &id) {
    if (text.isEmpty() || text.length() > 10)
        return false;
    uint64_t value = 0;
    for (size_t i = 0; i < text.length(); ++i) {
        if (text[i] < '0' || text[i] > '9')
            return false;
        value = value * 10 + text[i] - '0';
    }
    if (value >= INT_MAX)
        return false;
    id = value;
    return true;
}

template <typename T> bool writeRecord(File &file, const T &value) {
    return file.write(reinterpret_cast<const uint8_t *>(&value), sizeof(T)) == sizeof(T);
}
template <typename T> bool readRecord(File &file, T &value) {
    return file.read(reinterpret_cast<uint8_t *>(&value), sizeof(T)) == sizeof(T);
}

bool readLogHeader(File &file, ShotLogHeader &hdr) {
    // The common prefix through finalWeight also fits the 128-byte v4 header.
    constexpr size_t prefix = offsetof(ShotLogHeader, phaseTransitions);
    return file && file.read(reinterpret_cast<uint8_t *>(&hdr), prefix) == prefix && hdr.magic == SHOT_LOG_MAGIC &&
           hdr.headerSize == (hdr.version < 5 ? 128 : sizeof(hdr)) && file.size() >= hdr.headerSize && shotLogSampleSize(hdr);
}

ShotIndexHeader emptyIndex(uint32_t next) { return {SHOT_INDEX_MAGIC, SHOT_INDEX_VERSION, SHOT_INDEX_ENTRY_SIZE, 0, next, {}}; }

bool removeIfPresent(FS &fs, const String &path) { return !fs.exists(path) || fs.remove(path); }

// FAT cannot replace an existing destination. Keep the previous generation
// recoverable until the validated candidate has its public name.
bool recover(FS &fs, const String &path, const String &backup) {
    if (!fs.exists(backup))
        return true;
    return fs.exists(path) ? fs.remove(backup) : fs.rename(backup, path);
}
bool publish(FS &fs, const String &path, const String &temp, const String &backup) {
    if (!recover(fs, path, backup))
        return false;
    const bool previous = fs.exists(path);
    if (previous && !fs.rename(path, backup))
        return false;
    if (!fs.rename(temp, path)) {
        if (previous && !fs.rename(backup, path))
            ESP_LOGE("ShotHistoryPlugin", "Restore failed: %s", path.c_str());
        return false;
    }
    if (previous && !fs.remove(backup))
        ESP_LOGW("ShotHistoryPlugin", "Pending backup cleanup");
    return true;
}
struct Candidate {
    FS &fs;
    String path;
    File file;
    Candidate(FS &fs, const String &path) : fs(fs), path(path), file(fs.open(path, FILE_WRITE)) {}
    ~Candidate() {
        file.close();
        removeIfPresent(fs, path);
    }
};
} // namespace

ShotHistoryPlugin ShotHistory;

void ShotHistoryPlugin::setup(Controller *c, PluginManager *pm) {
    controller = c;
    pluginManager = pm;
    if (controller->isSDCard()) {
        fs = &SD_MMC;
        ESP_LOGI("ShotHistoryPlugin", "Logging shot history to SD card");
    }
    recover(*fs, INDEX, BACKUP);
    removeIfPresent(*fs, TEMP);
    removeIfPresent(*fs, RECORDING);
    removeIfPresent(*fs, NOTE_TEMP);
    pm->on("controller:brew:start", [this](const Event &) { enqueue(Command::Start); });
    pm->on("controller:brew:end", [this](const Event &) { enqueue(Command::End); });
    pm->on("controller:brew:clear", [this](const Event &) { enqueue(Command::Clear); });
    auto observe = [this, pm](const char *name, float Measurements::*field) {
        pm->on(name, [this, field](const Event &event) {
            std::lock_guard<std::mutex> lock(inbox);
            latest.*field = event.getFloat("value");
            if (field == &Measurements::scaleFlow)
                latest.flowTime = millis();
        });
    };
    observe("controller:volumetric-measurement:estimation:change", &Measurements::estimate);
    observe("controller:volumetric-measurement:active:change", &Measurements::weight);
    observe("controller:volumetric-measurement:scale-flow:change", &Measurements::scaleFlow);
    observe("boiler:currentTemperature:change", &Measurements::temperature);
    observe("pump:puck-resistance:change", &Measurements::resistance);
    // Leftover from the abandoned separate recent-shots index; aggregates now live in index.bin.
    if (fs->exists("/h/recent.bin")) {
        fs->remove("/h/recent.bin");
    }
    xTaskCreatePinnedToCore(loopTask, "ShotHistoryPlugin::loop", configMINIMAL_STACK_SIZE * 6, this, 1, &taskHandle, 0);
}

// Prefer the scale's native flow, or puck flow when the weight is itself the flow estimate; else the derived EMA.
float ShotHistoryPlugin::selectWeightFlow(const Measurements &values, unsigned long now) const {
    const VolumetricMeasurementSource source = controller->getEffectiveScaleSource();
    if (source == VolumetricMeasurementSource::BLUETOOTH && values.flowTime != 0 && now - values.flowTime < SCALE_FLOW_STALE_MS) {
        return values.scaleFlow;
    }
    if (source == VolumetricMeasurementSource::FLOW_ESTIMATION) {
        return controller->getCurrentPuckFlow();
    }
    return currentActiveFlow;
}

void ShotHistoryPlugin::record() {
    // Only this task owns the log, aggregates and recording state. Never hold
    // the inbox or process lock while waiting for storage or firing callbacks.
    for (;;) {
        Command cmd{Command::Clear};
        {
            std::lock_guard<std::mutex> lock(inbox);
            if (pending.empty()) {
                recorderBusy = recording || extendedRecording || isFileOpen;
                break;
            }
            cmd = std::move(pending.front());
            pending.pop_front();
        }
        if (cmd.kind == Command::End) {
            if (recording)
                endRecording(cmd);
            if (!extendedRecording)
                finish(cmd.at);
        } else {
            finish(cmd.at);
            if (cmd.kind == Command::Start)
                startRecording(cmd);
        }
    }
    if (!isFileOpen)
        return;
    ShotLogSample sample{};
    Measurements values;
    unsigned long now;
    {
        std::lock_guard<std::recursive_mutex> processLock(controller->getProcessLock());
        {
            std::lock_guard<std::mutex> lock(inbox);
            // A new brew may have started while opening the old file.
            if (!pending.empty())
                return;
            values = latest;
            now = millis();
        }
        if (!extendedRecording && controller->getMode() != MODE_BREW)
            return;
        // Derived weight flow (vf fallback, see selectWeightFlow): derive from the same non-negative weight we
        // store in sample.v so the two can never disagree, and skip the EMA update
        // on an implausible single-sample jump so one bad scale reading cannot
        // saturate vf for seconds. See GM-110.
        const float activeWeight = values.weight > 0.0f ? values.weight : 0.0f;
        const float activeDiff = activeWeight - lastActiveWeight;
        const bool plausibleActiveDelta = fabsf(activeDiff) <= MAX_PLAUSIBLE_WEIGHT_DELTA;
        if (plausibleActiveDelta) {
            const float activeFlow = activeDiff / (SHOT_LOG_SAMPLE_INTERVAL_MS / 1000.0f);
            currentActiveFlow = currentActiveFlow * 0.75f + activeFlow * 0.25f;
        }
        lastActiveWeight = activeWeight;

        // Capture when this sampling pass actually runs. Older formats inferred
        // time from sampleCount, which compressed the chart whenever task/SD
        // overhead made the nominal 250 ms loop run late.
        sample.t = now - shotStart;
        sample.tt = encodeUnsigned(controller->getTargetTemp(), TEMP_SCALE, TEMP_MAX_VALUE);
        sample.ct = encodeUnsigned(values.temperature, TEMP_SCALE, TEMP_MAX_VALUE);
        sample.tp = encodeUnsigned(controller->getTargetPressure(), PRESSURE_SCALE, PRESSURE_MAX_VALUE);
        sample.cp = encodeUnsigned(controller->getCurrentPressure(), PRESSURE_SCALE, PRESSURE_MAX_VALUE);
        sample.fl = encodeSigned(controller->getCurrentPumpFlow(), FLOW_SCALE, FLOW_MIN_VALUE, FLOW_MAX_VALUE);
        sample.tf = encodeSigned(controller->getTargetFlow(), FLOW_SCALE, FLOW_MIN_VALUE, FLOW_MAX_VALUE);
        sample.pf = encodeSigned(controller->getCurrentPuckFlow(), FLOW_SCALE, FLOW_MIN_VALUE, FLOW_MAX_VALUE);
        sample.vf = encodeSigned(selectWeightFlow(values, now), FLOW_SCALE, FLOW_MIN_VALUE, FLOW_MAX_VALUE);
        sample.v = encodeUnsigned(activeWeight, WEIGHT_SCALE, WEIGHT_MAX_VALUE);
        sample.ev = encodeUnsigned(values.estimate, WEIGHT_SCALE, WEIGHT_MAX_VALUE);
        sample.pr = encodeUnsigned(values.resistance, RESISTANCE_SCALE, RESISTANCE_MAX_VALUE);
        sample.si = getSystemInfo(); // Pack system state information
        sample.wp = encodeUnsigned(controller->getCurrentWaterPumped(), WEIGHT_SCALE, WEIGHT_MAX_VALUE);
        // Apply the same spike rejection to the final-weight maximum. A real
        // sustained step is accepted on the following stable sample, whereas a
        // one-sample excursion cannot permanently inflate the shot total.
        if (plausibleActiveDelta && activeWeight > maxRecordedWeight) {
            maxRecordedWeight = activeWeight;
        }

        // Track phase transitions
        if (controller->getMode() == MODE_BREW) {
            Process *process = controller->getProcess();
            if (process != nullptr && process->getType() == MODE_BREW) {
                auto *brewProcess = static_cast<BrewProcess *>(process);
                uint8_t currentPhase = static_cast<uint8_t>(brewProcess->phaseIndex);

                // Check for phase transition
                if (currentPhase != lastRecordedPhase) {
                    recordPhaseTransition(currentPhase, sampleCount, static_cast<uint8_t>(brewProcess->lastExitReason));
                    lastRecordedPhase = currentPhase;
                }
            }
        }
    }
    if (ioBufferPos + sizeof(sample) > sizeof(ioBuffer) && !flushBuffer()) {
        discardRecording();
        return;
    }
    memcpy(ioBuffer + ioBufferPos, &sample, sizeof(sample));
    ioBufferPos += sizeof(sample);
    sampleCount++;

    // Track running aggregates for the rolling recent-shots buffer.
    tempSumScaled += sample.ct;
    tempSampleCount++;
    if (sample.cp > maxPressureScaled) {
        maxPressureScaled = sample.cp;
    }
    if (sample.fl > 0) {
        flowSumScaled += sample.fl;
        positiveFlowCount++;
    }

    // Check for weight stabilization during extended recording
    if (extendedRecording) {

        bool canProcessWeight = (controller != nullptr);
        if (canProcessWeight) {
            canProcessWeight = controller->isVolumetricAvailable();
        }

        if (!canProcessWeight) {
            // If BLE connection is unstable, end extended recording early
            extendedRecording = false;
        }

        const float weightDiff = abs(values.weight - lastStableWeight);

        if (weightDiff < WEIGHT_STABILIZATION_THRESHOLD) {
            if (lastWeightChangeTime == 0) {
                lastWeightChangeTime = now;
            }
            // Weight has been stable for the threshold time, stop extended recording
            if (now - lastWeightChangeTime >= WEIGHT_STABILIZATION_TIME) {
                extendedRecording = false;
            }
        } else {
            // Weight changed, reset stabilization timer
            lastWeightChangeTime = 0;
            lastStableWeight = values.weight;
        }

        // Also stop extended recording after maximum duration
        if (now - extendedRecordingStart >= EXTENDED_RECORDING_DURATION) {
            extendedRecording = false;
        }
    }
    if (!recording && !extendedRecording) {
        finish(now);
        std::lock_guard<std::mutex> lock(inbox);
        recorderBusy = !pending.empty();
    }
}

void ShotHistoryPlugin::finish(unsigned long at) {
    recording = extendedRecording = false;
    if (isFileOpen) {
        if (!flushBuffer()) {
            discardRecording();
            return;
        }
        // Patch header with sampleCount and duration
        header.sampleCount = sampleCount;
        header.durationMs = at - shotStart;
        header.finalExitReason = finalExitReason; // why the shot ended (last phase exit or manual abort)
        float finalWeight = maxRecordedWeight;
        header.finalWeight = finalWeight > 0.0f ? encodeUnsigned(finalWeight, WEIGHT_SCALE, WEIGHT_MAX_VALUE) : 0;
        if (!currentFile.seek(0, SeekSet) || !writeRecord(currentFile, header)) {
            discardRecording();
            return;
        }
        currentFile.close();
        // Arduino flush/close have no error result. Check the persisted header and length.
        File check = fs->open(RECORDING);
        ShotLogHeader persisted{};
        const bool valid = check && check.size() == sizeof(header) + uint64_t(sampleCount) * sizeof(ShotLogSample) &&
                           readRecord(check, persisted) && !memcmp(&persisted, &header, sizeof(header));
        check.close();
        if (!valid || (header.durationMs > 7500 && !fs->rename(RECORDING, logPath(activeId)))) {
            discardRecording();
            return;
        }
        isFileOpen = false;
        // This event tares the scale. Never tare a successor already brewing.
        bool restarted = false;
        {
            std::lock_guard<std::mutex> lock(inbox);
            for (const auto &cmd : pending)
                restarted |= cmd.kind == Command::Start;
        }
        if (!restarted)
            pluginManager->trigger("history:shot:recorded");
        std::unique_lock<std::mutex> lock(storage);
        activeId = -1;
        unsigned long duration = header.durationMs;
        if (duration <= 7500) { // Exclude failed shots and flushes
            fs->remove(RECORDING);
            removeNotes(currentId.toInt());
        } else {
            controller->getSettings().setHistoryIndex(currentId.toInt() + 1);

            // Merge so notes saved during extended recording keep a user-entered dose
            JsonDocument notes(&psramAllocator);
            if (!loadNotes(currentId.toInt(), notes))
                return;
            if (shotDose > 0 && (notes["doseIn"].isNull() || notes["doseIn"].as<String>().isEmpty())) {
                notes["doseIn"] = String(shotDose, 1);
                if (!saveNotes(currentId.toInt(), notes, nullptr))
                    return;
            }

            ShotIndexEntry indexEntry{};
            indexEntry.id = currentId.toInt();
            indexEntry.timestamp = header.startEpoch;
            indexEntry.duration = header.durationMs;
            indexEntry.flags = sampleCount ? SHOT_FLAG_COMPLETED : 0;
            applyNotes(indexEntry, header.finalWeight, notes);
            strncpy(indexEntry.profileId, header.profileId, sizeof(indexEntry.profileId) - 1);
            indexEntry.profileId[sizeof(indexEntry.profileId) - 1] = '\0';
            strncpy(indexEntry.profileName, header.profileName, sizeof(indexEntry.profileName) - 1);
            indexEntry.profileName[sizeof(indexEntry.profileName) - 1] = '\0';
            indexEntry.avgTemp = tempSampleCount ? static_cast<uint16_t>(tempSumScaled / tempSampleCount) : 0;
            indexEntry.maxPressure = maxPressureScaled;
            indexEntry.avgFlow = positiveFlowCount ? static_cast<uint16_t>(flowSumScaled / positiveFlowCount) : 0;

            if (!editIndex(Edit::Upsert, indexEntry)) {
                ESP_LOGE("ShotHistoryPlugin", "CRITICAL: Failed to add completed shot %u to index", indexEntry.id);
                return;
            }
            cleanupHistory();
            lock.unlock();

            // Notify clients the shot is actually persisted. The brew process's
            // isActive/isFinished state (used elsewhere for UI) can go inactive
            // well before extended recording (BLE scale weight settling, see
            // endRecording()) finishes writing this entry, so the dashboard
            // listens for this event instead of inferring timing from that state.
            if (pluginManager) {
                Event savedEvent;
                savedEvent.id = "evt:history-shot-saved";
                savedEvent.setInt("id", indexEntry.id);
                pluginManager->trigger(savedEvent);
            }
        }
    }
}

void ShotHistoryPlugin::enqueue(Command::Kind kind) {
    std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
    Command cmd{kind};
    Process *process = kind == Command::Start ? controller->getProcess() : controller->getLastProcess();
    if (kind != Command::Clear && process && process->getType() == MODE_BREW) {
        auto *brew = static_cast<BrewProcess *>(process);
        if (brew->isUtility())
            return;
        if (kind == Command::Start) {
            cmd.volumetric = brew->target == ProcessTarget::VOLUMETRIC;
            cmd.delay = brew->brewDelay;
            cmd.profileId = brew->profile.id;
            cmd.profileName = brew->profile.label;
        } else {
            cmd.reason = static_cast<uint8_t>(brew->processPhase == ProcessPhase::FINISHED ? brew->lastExitReason
                                                                                           : PhaseExitReason::ABORTED);
            cmd.dose = brew->profile.dose;
        }
    }
    std::lock_guard<std::mutex> lock(inbox);
    if (kind == Command::Start) {
        cmd.epoch = time(nullptr);
        latest.weight = latest.estimate = latest.scaleFlow = 0;
        latest.flowTime = 0;
        recorderBusy = true;
    } else if (kind == Command::End) {
        cmd.volumetric = controller->isVolumetricAvailable();
        cmd.weight = latest.weight;
    }
    pending.push_back(std::move(cmd));
}

void ShotHistoryPlugin::startRecording(const Command &cmd) {
    shotStartedVolumetric = cmd.volumetric;
    std::unique_lock<std::mutex> lock(storage);
    int id = controller->getSettings().getHistoryIndex();
    while (id >= 0 && id < INT_MAX &&
           (fs->exists(logPath(id)) || fs->exists(legacyLogPath(id)) || fs->exists(notesPath(id)) ||
            fs->exists(legacyNotesPath(id))))
        ++id;
    if (id < 0 || id == INT_MAX)
        return;
    currentId = padId(String(id));
    shotStart = cmd.at;
    lastWeightChangeTime = 0;
    extendedRecordingStart = 0;
    lastStableWeight = 0.0f;
    currentActiveFlow = 0.0f;
    lastActiveWeight = 0.0f;
    maxRecordedWeight = 0.0f;
    recording = true;
    extendedRecording = false;
    sampleCount = 0;
    ioBufferPos = 0;
    tempSumScaled = 0;
    tempSampleCount = 0;
    maxPressureScaled = 0;
    flowSumScaled = 0;
    positiveFlowCount = 0;

    // Reset phase tracking for new shot
    lastRecordedPhase = 0xFF;                                      // Invalid value to detect first phase
    finalExitReason = static_cast<uint8_t>(PhaseExitReason::NONE); // Reset shot-end reason
    shotDose = 0.0f;
    if (!fs->exists("/h")) {
        fs->mkdir("/h");
    }
    currentFile = fs->open(RECORDING, FILE_WRITE);
    if (currentFile) {
        activeId = id;
        lock.unlock();
        isFileOpen = true;
        // Prepare header
        memset(&header, 0, sizeof(header));
        header.magic = SHOT_LOG_MAGIC;
        header.version = SHOT_LOG_VERSION;
        header.reserved0 = (uint8_t)SHOT_LOG_SAMPLE_SIZE; // record sample size actually used
        header.headerSize = SHOT_LOG_HEADER_SIZE;
        header.sampleInterval = SHOT_LOG_SAMPLE_INTERVAL_MS;
        header.fieldsMask = SHOT_LOG_FIELDS_MASK_ALL;
        header.startEpoch = cmd.epoch;
        strncpy(header.profileId, cmd.profileId.c_str(), sizeof(header.profileId) - 1);
        header.profileId[sizeof(header.profileId) - 1] = '\0';
        strncpy(header.profileName, cmd.profileName.c_str(), sizeof(header.profileName) - 1);
        header.profileName[sizeof(header.profileName) - 1] = '\0';
        header.phaseTransitionCount = 0; // Initialize phase transition count
        // Brew delay (ms) the shot ran with; round and clamp into the uint16_t field
        double delayMs = cmd.delay > 0.0 ? cmd.delay + 0.5 : 0.0;
        header.brewDelayMs = delayMs > 65535.0 ? 65535 : static_cast<uint16_t>(delayMs);
        // Write header placeholder
        if (!writeRecord(currentFile, header))
            discardRecording();
    } else {
        recording = false;
        ESP_LOGE("ShotHistoryPlugin", "Cannot open shot log");
    }
}

void ShotHistoryPlugin::endRecording(const Command &cmd) {
    finalExitReason = cmd.reason;
    shotDose = cmd.dose;
    if (cmd.volumetric && cmd.weight > 0) {
        // Start extended recording for any shot with active weight data
        extendedRecording = true;
        extendedRecordingStart = cmd.at;
        lastStableWeight = cmd.weight;
        lastWeightChangeTime = 0;
    }

    // Notify clients on the recorder tick, without waiting for the history file write
    // (which can lag behind by the extended-recording window above). Pressure
    // and flow are already final at this point: the pump is off, so any
    // further samples recorded during extended recording have cp/fl at or
    // near zero and cannot change the running max/average.
    if (pluginManager) {
        Event statsEvent;
        statsEvent.id = "evt:shot-finished-stats";
        statsEvent.setFloat("maxPressure", maxPressureScaled > 0 ? maxPressureScaled / PRESSURE_SCALE : 0.0f);
        statsEvent.setFloat("avgFlow",
                            positiveFlowCount > 0 ? (flowSumScaled / static_cast<float>(positiveFlowCount)) / FLOW_SCALE : 0.0f);
        pluginManager->trigger(statsEvent);
    }

    recording = false;
}

void ShotHistoryPlugin::recordPhaseTransition(uint8_t phaseNumber, uint16_t sampleIndex, uint8_t reason) {
    // Only record if we have space and a valid header
    if (header.phaseTransitionCount >= 12 || !isFileOpen) {
        return;
    }

    // Get current profile to extract phase name
    const auto &profile = static_cast<BrewProcess *>(controller->getProcess())->profile;
    PhaseTransition &transition = header.phaseTransitions[header.phaseTransitionCount];

    transition.sampleIndex = sampleIndex;
    transition.phaseNumber = phaseNumber;
    transition.transitionReason = reason; // PhaseExitReason for why the previous phase ended

    // Get phase name from profile
    if (phaseNumber < profile.phases.size()) {
        strncpy(transition.phaseName, profile.phases[phaseNumber].name.c_str(), sizeof(transition.phaseName) - 1);
        transition.phaseName[sizeof(transition.phaseName) - 1] = '\0';
    } else {
        // Fallback to generic name
        snprintf(transition.phaseName, sizeof(transition.phaseName), "Phase %d", phaseNumber + 1);
    }

    header.phaseTransitionCount++;

    ESP_LOGD("ShotHistoryPlugin", "Recorded phase transition to phase %d (%s) at sample %d", phaseNumber, transition.phaseName,
             sampleIndex);
}

uint16_t ShotHistoryPlugin::getSystemInfo() {
    uint16_t systemInfo = 0;

    // Bit 0: Shot started in volumetric mode
    if (shotStartedVolumetric) {
        systemInfo |= SYSTEM_INFO_SHOT_STARTED_VOLUMETRIC;
    }

    // Bit 1: Currently in volumetric mode (check current process if active)
    if (controller != nullptr) {
        // Deref under the process lock — other tasks delete the process at any time (GM-147).
        std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
        Process *process = controller->getProcess();
        if (process != nullptr && process->getType() == MODE_BREW) {
            auto *brewProcess = static_cast<BrewProcess *>(process);
            bool currentlyVolumetric = brewProcess->target == ProcessTarget::VOLUMETRIC &&
                                       brewProcess->currentPhase.hasVolumetricTarget() && controller->isVolumetricAvailable();
            if (currentlyVolumetric) {
                systemInfo |= SYSTEM_INFO_CURRENTLY_VOLUMETRIC;
            }
        }
    }

    // Bit 2: Bluetooth scale connected
    if (controller != nullptr && controller->isBluetoothScaleHealthy()) {
        systemInfo |= SYSTEM_INFO_BLUETOOTH_SCALE_CONNECTED;
    }

    // Bit 3: Volumetric available
    if (controller != nullptr && controller->isVolumetricAvailable()) {
        systemInfo |= SYSTEM_INFO_VOLUMETRIC_AVAILABLE;
    }

    // Bit 4: Extended recording active
    if (extendedRecording) {
        systemInfo |= SYSTEM_INFO_EXTENDED_RECORDING;
    }

    // Bits 5-7: Brew process/target state used by v6 analysis.
    if (controller != nullptr) {
        std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
        Process *process = controller->getProcess();
        if (process != nullptr && process->getType() == MODE_BREW) {
            systemInfo |= SYSTEM_INFO_PROCESS_IS_BREW;
            auto *brewProcess = static_cast<BrewProcess *>(process);
            if (brewProcess->target == ProcessTarget::VOLUMETRIC) {
                systemInfo |= SYSTEM_INFO_TARGET_IS_VOLUMETRIC;
            }
            if (brewProcess->currentPhase.hasVolumetricTarget()) {
                systemInfo |= SYSTEM_INFO_PHASE_HAS_VOLUMETRIC;
            }
        }
    }

    // Bit 8: Effective scale source connected/healthy (hardware or Bluetooth).
    if (controller != nullptr) {
        const VolumetricMeasurementSource activeSource = controller->getEffectiveScaleSource();
        if ((activeSource == VolumetricMeasurementSource::HARDWARE || activeSource == VolumetricMeasurementSource::BLUETOOTH) &&
            controller->isScaleSourceHealthy(activeSource)) {
            systemInfo |= SYSTEM_INFO_ACTIVE_SCALE_CONNECTED;
        }
    }

    return systemInfo;
}

// Keep only numeric IDs while enumerating. Never mutate the directory under its iterator.
bool ShotHistoryPlugin::scanHistory(std::vector<uint32_t> &ids, bool rebuilding) {
    File directory = fs->open("/h");
    if (!directory || !directory.isDirectory())
        return false;
    bool dir = false;
    for (String path = directory.getNextFileName(&dir); !path.isEmpty(); path = directory.getNextFileName(&dir)) {
        if (rebuilding && recorderBusy)
            return false;
        if (dir || fs_util::isHiddenPath(path))
            continue;
        if (!path.startsWith("/"))
            path = "/h/" + path;
        const int start = path.lastIndexOf('/') + 1;
        uint32_t id;
        const int dot = path.indexOf('.', start);
        if (dot <= start || !parseId(path.substring(start, dot), id))
            continue;
        // IDs fit in 31 bits. Sort each log immediately before its notes.
        if (path == logPath(id) || path == legacyLogPath(id))
            ids.push_back(id << 1);
        else if (path == notesPath(id) || path == legacyNotesPath(id) || path == notesPath(id) + ".bak" ||
                 path == legacyNotesPath(id) + ".bak")
            ids.push_back((id << 1) | 1u);
    }
    directory.close();
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    size_t kept = 0;
    for (uint32_t key : ids) {
        if (rebuilding && recorderBusy)
            return false;
        const uint32_t id = key >> 1;
        if (!(key & 1u)) {
            ids[kept++] = id;
        } else if ((!kept || ids[kept - 1] != id) && activeId != static_cast<int>(id)) {
            // A partial directory listing must not turn a live note into an orphan.
            if (fs->exists(logPath(id)) || fs->exists(legacyLogPath(id)) || !removeNotes(id))
                return false;
        }
    }
    ids.resize(kept);
    return true;
}

bool ShotHistoryPlugin::removeNotes(uint32_t id) {
    const String path = notesPath(id), legacy = legacyNotesPath(id);
    return removeIfPresent(*fs, path + ".bak") && removeIfPresent(*fs, legacy + ".bak") && removeIfPresent(*fs, path) &&
           removeIfPresent(*fs, legacy);
}

bool ShotHistoryPlugin::deleteShot(uint32_t id) {
    if (activeId == static_cast<int>(id))
        return false;
    ShotIndexEntry change{};
    change.id = id;
    // Do not destroy the source log if the index cannot be updated.
    if (!editIndex(Edit::Delete, change))
        return false;
    return removeIfPresent(*fs, logPath(id)) && removeIfPresent(*fs, legacyLogPath(id)) && removeNotes(id);
}

void ShotHistoryPlugin::cleanupHistory() {
    if (getFreeSpace() > MIN_FREE_SPACE_BYTES)
        return;
    std::vector<uint32_t> ids;
    if (!scanHistory(ids, false))
        return;
    for (uint32_t id : ids) {
        if (getFreeSpace() > MIN_FREE_SPACE_BYTES)
            break;
        if (id != static_cast<uint32_t>(currentId.toInt()) && !deleteShot(id)) {
            ESP_LOGE("ShotHistoryPlugin", "Cleanup failed for %u", id);
            break;
        }
    }
}

size_t ShotHistoryPlugin::getFreeSpace() {
    if (controller->isSDCard()) {
        uint64_t total = SD_MMC.totalBytes();
        uint64_t used = SD_MMC.usedBytes();
        uint64_t free = total > used ? (total - used) : 0;
        // Cap to size_t max for consistency
        return free > SIZE_MAX ? SIZE_MAX : static_cast<size_t>(free);
    }
    size_t total = LittleFS.totalBytes();
    size_t used = LittleFS.usedBytes();
    return total > used ? (total - used) : 0;
}

void ShotHistoryPlugin::handleRequest(JsonDocument &request, JsonDocument &response) {
    String type = request["tp"].as<String>();
    response["tp"] = String("res:") + type.substring(4);
    response["rid"] = request["rid"].as<String>();

    std::unique_lock<std::mutex> lock(storage, std::defer_lock);
    uint32_t shotId = 0;
    if (type != "req:history:rebuild" && type != "req:history:delete-all") {
        if (job != Job::Idle || !lock.try_lock()) {
            response["error"] = "History busy";
            return;
        }
        if (!parseId(request["id"].as<String>(), shotId)) {
            response["error"] = "Invalid shot id";
            return;
        }
    }
    if (type == "req:history:delete") {
        if (!deleteShot(shotId))
            response["error"] = "Delete failed";
        else
            response["msg"] = "Ok";
    } else if (type == "req:history:delete-all") {
        if (const char *error = startAsyncDeleteAll()) {
            response["error"] = error;
        } else {
            response["msg"] = "Delete started";
        }
    } else if (type == "req:history:notes:get") {
        JsonDocument notes(&psramAllocator);
        if (loadNotes(shotId, notes))
            response["notes"] = notes;
        else
            response["error"] = "Notes read failed";
    } else if (type == "req:history:notes:save") {
        JsonDocument notes(&psramAllocator);
        if (!request["notes"].is<JsonObject>() || !notes.set(request["notes"])) {
            response["error"] = "Invalid notes";
            return;
        }
        ShotIndexEntry change{};
        change.id = shotId;
        const bool active = activeId == static_cast<int>(shotId);
        if (!active) {
            File log = fs->open(fs->exists(logPath(shotId)) ? logPath(shotId) : legacyLogPath(shotId));
            ShotLogHeader recorded{};
            if (!readLogHeader(log, recorded)) {
                response["error"] = "Shot unavailable";
                return;
            }
            applyNotes(change, recorded.finalWeight, notes);
        }
        if (!saveNotes(shotId, notes, active ? nullptr : &change))
            response["error"] = "Notes update failed";
        else
            response["msg"] = "Ok";
    } else if (type == "req:history:rebuild") {
        if (const char *error = startAsyncRebuild()) {
            response["error"] = error;
        } else {
            response["msg"] = "Rebuild started";
        }
    }
}

bool ShotHistoryPlugin::saveNotes(uint32_t id, const JsonDocument &notes, const ShotIndexEntry *change) {
    const String path = resolveNotesPath(id);
    const String backup = path + ".bak";
    if (notes.overflowed() || !recover(*fs, path, backup))
        return false;
    Candidate next(*fs, NOTE_TEMP);
    String data;
    serializeJson(notes, data);
    if (!next.file || data.length() != measureJson(notes) ||
        next.file.write(reinterpret_cast<const uint8_t *>(data.c_str()), data.length()) != data.length())
        return false;
    next.file.close();
    File check = fs->open(NOTE_TEMP);
    if (!check || check.size() != data.length() || check.readString() != data)
        return false;
    check.close();
    const bool previous = fs->exists(path);
    if (previous && !fs->rename(path, backup))
        return false;
    if (!fs->rename(NOTE_TEMP, path) || (change && !editIndex(Edit::Notes, *change))) {
        if (!removeIfPresent(*fs, path) || (previous && !fs->rename(backup, path)))
            ESP_LOGE("ShotHistoryPlugin", "Failed to roll back notes");
        return false;
    }
    if (previous && !fs->remove(backup))
        ESP_LOGW("ShotHistoryPlugin", "Pending notes backup cleanup");
    return true;
}

bool ShotHistoryPlugin::loadNotes(uint32_t id, JsonDocument &notes) {
    const String path = resolveNotesPath(id);
    if (!recover(*fs, path, path + ".bak"))
        return false;
    if (!fs->exists(path))
        return true;
    File file = fs->open(path);
    if (!file)
        return false;
    const String data = file.readString();
    return data.length() == file.size() && !deserializeJson(notes, data) && notes.is<JsonObject>();
}

String ShotHistoryPlugin::resolveNotesPath(uint32_t id) {
    const String path = notesPath(id), legacy = legacyNotesPath(id);
    if (legacy != path && (fs->exists(legacy) || fs->exists(legacy + ".bak"))) {
        // The unpadded file was authoritative in older web UIs.
        if (!recover(*fs, legacy, legacy + ".bak") || fs->exists(path) || !fs->rename(legacy, path))
            return legacy;
    }
    return path;
}

void ShotHistoryPlugin::loopTask(void *arg) {
    auto *plugin = static_cast<ShotHistoryPlugin *>(arg);
    TickType_t lastWakeTime = xTaskGetTickCount();
    const TickType_t interval = pdMS_TO_TICKS(SHOT_LOG_SAMPLE_INTERVAL_MS);
    while (true) {
        plugin->record();

        // If record() ran past the next deadline, the measurements that should
        // have occurred during that gap cannot be recovered. Rebase the cadence
        // from now instead of running immediate catch-up passes with nearly
        // identical capture times. The v6 timestamps preserve the visible gap.
        const TickType_t now = xTaskGetTickCount();
        const TickType_t nextDeadline = lastWakeTime + interval;
        if (static_cast<int32_t>(now - nextDeadline) >= 0) {
            lastWakeTime = now;
        }

        // Keep the cadence tied to an absolute schedule so time spent in
        // record() does not accumulate into every subsequent interval.
        vTaskDelayUntil(&lastWakeTime, interval);
    }
}

bool ShotHistoryPlugin::flushBuffer() {
    if (ioBufferPos && currentFile.write(ioBuffer, ioBufferPos) != ioBufferPos)
        return false;
    ioBufferPos = 0;
    return true;
}

void ShotHistoryPlugin::discardRecording() {
    ESP_LOGE("ShotHistoryPlugin", "Shot write failed: %s", currentId.c_str());
    std::lock_guard<std::mutex> lock(storage);
    currentFile.close();
    isFileOpen = recording = extendedRecording = false;
    fs->remove(RECORDING);
    removeNotes(activeId);
    activeId = -1;
}

bool ShotHistoryPlugin::publishIndex(File &out, const ShotIndexHeader &expected) {
    if (!out.seek(0, SeekSet) || !writeRecord(out, expected))
        return false;
    out.close();
    File check = fs->open(TEMP);
    ShotIndexHeader actual{};
    if (!check || !readIndexHeader(check, actual) || memcmp(&actual, &expected, sizeof(actual)))
        return false;
    check.close();
    std::lock_guard<std::mutex> lock(publication);
    return publish(*fs, INDEX, TEMP, BACKUP);
}

bool ShotHistoryPlugin::resetIndex() {
    Candidate next(*fs, TEMP);
    return next.file && publishIndex(next.file, emptyIndex(controller->getSettings().getHistoryIndex()));
}

// Stream changes into a sibling file. A short write, including a partial
// entryCount patch, must not damage the last readable generation.
bool ShotHistoryPlugin::editIndex(Edit edit, const ShotIndexEntry &change) {
    {
        std::lock_guard<std::mutex> lock(publication);
        if (!recover(*fs, INDEX, BACKUP))
            return false;
    }
    ShotIndexHeader hdr = emptyIndex(controller->getSettings().getHistoryIndex());
    File old;
    if (fs->exists(INDEX)) {
        old = fs->open(INDEX);
        if (!old || !readIndexHeader(old, hdr))
            return false;
    } else if (edit != Edit::Upsert)
        return edit == Edit::Delete;
    Candidate next(*fs, TEMP);
    if (!next.file || !writeRecord(next.file, hdr))
        return false;
    bool found = false;
    for (uint32_t i = 0; i < hdr.entryCount; ++i) {
        ShotIndexEntry entry{};
        if (!readRecord(old, entry))
            return false;
        if (entry.id == change.id) {
            found = true;
            if (edit == Edit::Delete)
                entry.flags |= SHOT_FLAG_DELETED;
            else if (edit == Edit::Upsert)
                entry = change;
            else {
                entry.rating = change.rating;
                if (entry.flags & SHOT_FLAG_DELETED)
                    return false;
                entry.volume = change.volume;
                entry.flags |= SHOT_FLAG_HAS_NOTES;
            }
        }
        if (!writeRecord(next.file, entry))
            return false;
    }
    old.close();
    if (!found) {
        if (edit != Edit::Upsert)
            return edit == Edit::Delete;
        if (!writeRecord(next.file, change))
            return false;
        ++hdr.entryCount;
    }
    if (edit == Edit::Upsert && change.id >= hdr.nextId)
        hdr.nextId = change.id + 1;
    return publishIndex(next.file, hdr);
}

bool ShotHistoryPlugin::deleteAllHistory(size_t &deleted) {
    std::lock_guard<std::mutex> lock(storage);
    if (recorderBusy)
        return false;
    deleted = 0;
    if (!fs->exists("/h") && !fs->mkdir("/h"))
        return false;
    for (;;) {
        File directory = fs->open("/h");
        if (!directory || !directory.isDirectory())
            break;
        String batch[16];
        size_t count = 0;
        bool dir = false;
        while (count < 16) {
            String path = directory.getNextFileName(&dir);
            if (path.isEmpty())
                break;
            if (!dir && (path.endsWith(".slog") || path.endsWith(".json") || path.endsWith(".json.bak")))
                batch[count++] = path.startsWith("/") ? path : "/h/" + path;
        }
        directory.close();
        if (!deleted && !resetIndex())
            return false;
        if (!count)
            return true;
        size_t i = 0;
        for (; i < count; ++i) {
            if (!fs->remove(batch[i]))
                break;
            ++deleted;
        }
        if (i != count)
            break;
        vTaskDelay(1);
    }
    // A failed remove must not cause an endless rescan of the same batch.
    int total = 0, current = 0;
    if (!buildIndex(total, current))
        ESP_LOGE("ShotHistoryPlugin", "Could not re-index remaining shots");
    return false;
}

const char *ShotHistoryPlugin::startAsyncDeleteAll() { return schedule(Job::DeleteAll); }
const char *ShotHistoryPlugin::startAsyncRebuild() { return schedule(Job::Rebuild); }

const char *ShotHistoryPlugin::schedule(Job requested) {
    Job idle = Job::Idle;
    if (!job.compare_exchange_strong(idle, requested))
        return "History maintenance in progress";
    if (recorderBusy) {
        job = Job::Idle;
        return "Recording in progress";
    }
    if (xTaskCreatePinnedToCore(
            [](void *param) {
                static_cast<ShotHistoryPlugin *>(param)->runMaintenance();
                vTaskDelete(nullptr);
            },
            "ShotHistoryMaintenance", configMINIMAL_STACK_SIZE * 8, this, 1, nullptr, 0) != pdPASS) {
        job = Job::Idle;
        return "History task creation failed";
    }
    return nullptr;
}

void ShotHistoryPlugin::runMaintenance() {
    switch (job.load()) {
    case Job::Idle:
        return;
    case Job::DeleteAll:
        runDeleteAll();
        break;
    case Job::Rebuild:
        rebuildIndex();
        break;
    }
    job = Job::Idle;
}

void ShotHistoryPlugin::runDeleteAll() {
    size_t deleted = 0;
    const bool ok = deleteAllHistory(deleted);
    if (pluginManager) {
        Event doneEvent;
        doneEvent.id = "evt:history-delete-all";
        doneEvent.setString("status", ok ? "completed" : "error");
        doneEvent.setInt("deleted", static_cast<int>(deleted));
        pluginManager->trigger(doneEvent);
    }
}

File ShotHistoryPlugin::openIndex() {
    std::lock_guard<std::mutex> lock(publication);
    return fs->open(fs->exists(INDEX) ? INDEX : BACKUP);
}

size_t ShotHistoryPlugin::readRecentEntries(ShotIndexEntry *outEntries, size_t maxCount) {
    std::lock_guard<std::mutex> lock(publication);
    File indexFile = fs->open(fs->exists(INDEX) ? INDEX : BACKUP);
    if (!indexFile) {
        return 0;
    }

    ShotIndexHeader header{};
    if (!readIndexHeader(indexFile, header)) {
        indexFile.close();
        return 0;
    }

    // Entries are appended in id order, so walking backwards yields newest first.
    size_t found = 0;
    for (uint32_t i = header.entryCount; i > 0 && found < maxCount; i--) {
        size_t entryPos = sizeof(ShotIndexHeader) + (i - 1) * sizeof(ShotIndexEntry);
        ShotIndexEntry entry{};
        if (!indexFile.seek(entryPos, SeekSet) || !readRecord(indexFile, entry)) {
            break;
        }
        if (entry.flags & SHOT_FLAG_DELETED) {
            continue;
        }
        outEntries[found++] = entry;
    }

    indexFile.close();
    return found;
}

void ShotHistoryPlugin::progress(const char *status, int total, int current) {
    Event event;
    event.id = "evt:history-rebuild-progress";
    event.setString("status", status);
    event.setInt("total", total);
    event.setInt("current", current);
    pluginManager->trigger(event);
}

void ShotHistoryPlugin::rebuildIndex() {
    int total = 0, current = 0;
    progress("scanning", total, current);
    std::unique_lock<std::mutex> lock(storage);
    const bool ok = buildIndex(total, current);
    lock.unlock();
    progress(ok ? "completed" : "error", total, current);
}

bool ShotHistoryPlugin::buildIndex(int &total, int &current) {
    if (recorderBusy || (!fs->exists("/h") && !fs->mkdir("/h")))
        return false;
    std::vector<uint32_t> ids;
    if (!scanHistory(ids, true))
        return false;
    total = ids.size();
    progress("started", total, 0);
    Candidate next(*fs, TEMP);
    auto hdr = emptyIndex(controller->getSettings().getHistoryIndex());
    if (!next.file || !writeRecord(next.file, hdr))
        return false;
    for (uint32_t shotId : ids) {
        if (recorderBusy)
            return false;
        String path = logPath(shotId);
        if (!fs->exists(path))
            path = legacyLogPath(shotId);
        File shotFile = fs->open(path);
        ShotLogHeader shotHeader{};
        if (!readLogHeader(shotFile, shotHeader))
            return false;
        if (shotId >= hdr.nextId)
            hdr.nextId = shotId + 1;
        // Create index entry
        ShotIndexEntry entry{};
        entry.id = shotId;
        entry.timestamp = shotHeader.startEpoch;
        entry.duration = shotHeader.durationMs;
        entry.flags = SHOT_FLAG_COMPLETED;
        strncpy(entry.profileId, shotHeader.profileId, sizeof(entry.profileId) - 1);
        entry.profileId[sizeof(entry.profileId) - 1] = '\0';
        strncpy(entry.profileName, shotHeader.profileName, sizeof(entry.profileName) - 1);
        entry.profileName[sizeof(entry.profileName) - 1] = '\0';

        // Check for incomplete shots
        if (shotHeader.sampleCount == 0) {
            entry.flags &= ~SHOT_FLAG_COMPLETED;
        }

        // Recompute the per-shot aggregates from the sample records (same math
        // as the running sums in record()).
        {
            uint32_t tempSum = 0, tempCount = 0, flowSum = 0, flowCount = 0;
            uint16_t maxPressure = 0;
            ShotLogSample sample{};
            if (!shotFile.seek(shotHeader.headerSize, SeekSet))
                return false;
            for (uint32_t s = 0; s < shotHeader.sampleCount; s++) {
                // Decode old scale ticks as well as upstream elapsed-time and
                // pumped-water records when rebuilding the existing history.
                const size_t sampleSize = shotLogSampleSize(shotHeader);
                if (recorderBusy)
                    return false;
                uint8_t raw[sizeof(ShotLogSample)]{};
                if (shotFile.read(raw, sampleSize) != sampleSize) {
                    return false;
                }
                const size_t valueOffset = shotLogHasElapsedTimestamp(shotHeader) ? 4 : 2;
                memcpy(reinterpret_cast<uint8_t *>(&sample.tt), raw + valueOffset, sampleSize - valueOffset);
                tempSum += sample.ct;
                tempCount++;
                if (sample.cp > maxPressure) {
                    maxPressure = sample.cp;
                }
                if (sample.fl > 0) {
                    flowSum += sample.fl;
                    flowCount++;
                }
            }
            entry.avgTemp = tempCount ? static_cast<uint16_t>(tempSum / tempCount) : 0;
            entry.maxPressure = maxPressure;
            entry.avgFlow = flowCount ? static_cast<uint16_t>(flowSum / flowCount) : 0;
        }

        shotFile.close();
        JsonDocument notes(&psramAllocator);
        if (!loadNotes(shotId, notes))
            return false;
        applyNotes(entry, shotHeader.finalWeight, notes);

        if (!writeRecord(next.file, entry))
            return false;
        ++hdr.entryCount;
        ++current;
        if (current % 5 == 0 || current == total) {
            progress("processing", total, current);
            vTaskDelay(1);
        }
    }
    if (recorderBusy || !publishIndex(next.file, hdr))
        return false;
    if (hdr.nextId > static_cast<uint32_t>(controller->getSettings().getHistoryIndex()))
        controller->getSettings().setHistoryIndex(hdr.nextId);
    return true;
}

bool ShotHistoryPlugin::readIndexHeader(File &file, ShotIndexHeader &hdr) {
    return readRecord(file, hdr) && hdr.magic == SHOT_INDEX_MAGIC && hdr.version == SHOT_INDEX_VERSION &&
           hdr.entrySize == sizeof(ShotIndexEntry) &&
           file.size() == sizeof(hdr) + uint64_t(hdr.entryCount) * sizeof(ShotIndexEntry);
}
