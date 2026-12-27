#pragma once
#include <ArduinoJson.h>

namespace profile_storage {
// The installation rename is the commit point. Never promote a temp file on boot:
// it may be a prefix of a JSON document even if the previous write returned success.
template <class FS, class Path> bool recover(FS &fs, const Path &path) {
    const Path backup = path + ".bak", temp = path + ".tmp";
    if (fs.exists(backup)) {
        if (fs.exists(path)) {
            if (!fs.remove(backup))
                return false;
        } else if (!fs.rename(backup, path)) {
            return false;
        }
    }
    return !fs.exists(temp) || fs.remove(temp);
}

template <class FS, class Path> Path readable(FS &fs, const Path &path) {
    return !fs.exists(path) && fs.exists(path + ".bak") ? path + ".bak" : path;
}

template <class FS, class Path> bool replace(FS &fs, const Path &path, const JsonDocument &doc) {
    if (doc.overflowed() || !recover(fs, path))
        return false;
    const Path backup = path + ".bak", temp = path + ".tmp";
    const size_t expected = measureJson(doc);
    auto file = fs.open(temp, "w");
    if (!file) {
        if (fs.exists(temp))
            fs.remove(temp);
        return false;
    }
    const size_t written = serializeJson(doc, file);
    file.flush();
    file.close();
    // Buffered writes may report the full length before the filesystem runs out of space.
    auto check = fs.open(temp, "r");
    const bool complete = check && written == expected && check.size() == expected;
    check.close();
    const bool replacing = fs.exists(path);
    if (!complete || (replacing && !fs.rename(path, backup))) {
        fs.remove(temp);
        return false;
    }
    if (!fs.rename(temp, path)) {
        if (replacing)
            fs.rename(backup, path); // if rollback fails, readable() still sees the backup
        fs.remove(temp);
        return false;
    }
    if (replacing)
        fs.remove(backup); // stale backups are retried by recover() before deletion or another save
    return true;
}
} // namespace profile_storage
