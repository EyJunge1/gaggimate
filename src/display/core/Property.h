#pragma once
#ifndef PROPERTY_H
#define PROPERTY_H

#include <Arduino.h>
#include <Preferences.h>
#include <display/core/utils.h>
#include <mutex>
#include <vector>

// Type-specific NVS access used by Property<T>; add a specialization to support a new type.
template <typename T> struct PreferencesCodec;

template <> struct PreferencesCodec<int> {
    static int read(Preferences &prefs, const char *key, const int &def) { return prefs.getInt(key, def); }
    static bool write(Preferences &prefs, const char *key, const int &value) { return prefs.putInt(key, value) == 4; }
};

template <> struct PreferencesCodec<unsigned long> {
    static unsigned long read(Preferences &prefs, const char *key, const unsigned long &def) { return prefs.getULong(key, def); }
    static bool write(Preferences &prefs, const char *key, const unsigned long &value) { return prefs.putULong(key, value) == 4; }
};

template <> struct PreferencesCodec<bool> {
    static bool read(Preferences &prefs, const char *key, const bool &def) { return prefs.getBool(key, def); }
    static bool write(Preferences &prefs, const char *key, const bool &value) { return prefs.putBool(key, value) == 1; }
};

template <> struct PreferencesCodec<float> {
    static float read(Preferences &prefs, const char *key, const float &def) { return prefs.getFloat(key, def); }
    static bool write(Preferences &prefs, const char *key, const float &value) {
        return prefs.putFloat(key, value) == sizeof(float);
    }
};

template <> struct PreferencesCodec<double> {
    static double read(Preferences &prefs, const char *key, const double &def) { return prefs.getDouble(key, def); }
    static bool write(Preferences &prefs, const char *key, const double &value) {
        return prefs.putDouble(key, value) == sizeof(double);
    }
};

template <> struct PreferencesCodec<String> {
    static String read(Preferences &prefs, const char *key, const String &def) { return prefs.getString(key, def); }
    static bool write(Preferences &prefs, const char *key, const String &value) {
        const auto written = prefs.putString(key, value);
        if (value.length() != 0)
            return written == value.length();
        // Both failure and a successful empty write return zero.
        return prefs.isKey(key) && prefs.getString(key, "!") == value;
    }
};

template <> struct PreferencesCodec<std::vector<String>> {
    static std::vector<String> read(Preferences &prefs, const char *key, const std::vector<String> &def) {
        if (!prefs.isKey(key))
            return def;
        return explode(prefs.getString(key, ""), ',');
    }
    static bool write(Preferences &prefs, const char *key, const std::vector<String> &value) {
        return PreferencesCodec<String>::write(prefs, key, implode(value, ","));
    }
};

class PropertyBase {
  public:
    virtual ~PropertyBase() = default;
    virtual void load(Preferences &prefs) = 0;
    virtual bool store(Preferences &prefs) = 0;
    virtual bool isDirty() const = 0;
};

using PropertyRegistry = std::vector<PropertyBase *>;

// A persisted setting: tracks its own dirty state so only changed values hit NVS.
template <typename T, typename Codec = PreferencesCodec<T>> class Property : public PropertyBase {
  public:
    Property(PropertyRegistry &registry, const char *key, T defaultValue) : key(key), value(std::move(defaultValue)) {
        registry.push_back(this);
    }

    T get() const {
        std::lock_guard<std::mutex> lock(valueMutex);
        return value;
    }

    template <typename Update> void update(Update change) {
        std::lock_guard<std::mutex> lock(valueMutex);
        if (change(value))
            markDirty();
    }

    // Returns true if the value changed and was marked for persisting.
    bool set(const T &newValue) {
        std::lock_guard<std::mutex> lock(valueMutex);
        if (value == newValue)
            return false;
        value = newValue;
        markDirty();
        return true;
    }

    // Overrides the value without marking it dirty (migration defaults for absent keys).
    void initDefault(const T &newValue) {
        std::lock_guard<std::mutex> lock(valueMutex);
        value = newValue;
        ++revision;
    }

    void persist() {
        std::lock_guard<std::mutex> lock(valueMutex);
        markDirty();
    }

    bool isDirty() const override {
        std::lock_guard<std::mutex> lock(valueMutex);
        return dirty;
    }

    void load(Preferences &prefs) override { initDefault(Codec::read(prefs, key, get())); }

    bool store(Preferences &prefs) override {
        std::unique_lock<std::mutex> lock(valueMutex);
        if (!dirty)
            return true;
        const T snapshot = value;
        const auto savedRevision = revision;
        lock.unlock(); // NVS may block; setters can publish the next revision meanwhile.
        if (!Codec::write(prefs, key, snapshot))
            return false;
        lock.lock();
        if (revision == savedRevision)
            dirty = false;
        return true;
    }

  private:
    void markDirty() {
        ++revision;
        dirty = true;
    }

    // Share one lock per specialization rather than allocating a FreeRTOS mutex per key.
    inline static std::mutex valueMutex;
    uint32_t revision = 0;
    const char *key;
    T value;
    bool dirty = false;
};

#endif // PROPERTY_H
