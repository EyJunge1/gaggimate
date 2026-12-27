// After pio run -e display: c++ -std=c++17 -Isrc -I.pio/libdeps/display/ArduinoJson/src test/display/profile_storage.cpp -o
// .pio/storage && .pio/storage
#include <cassert>
#include <display/core/ProfileStorage.h>
#include <map>
#include <set>
#include <string>
using namespace std;
using namespace profile_storage;
const string path = "a.json", backup = path + ".bak", temp = path + ".tmp";
struct Disk {
    map<string, string> files{{path, "old"}};
    int renames = 0;
    set<int> failures;
    bool shortWrite = false, buffered = false, noOpen = false, noCleanup = false;
    struct File {
        Disk &disk;
        string *data;
        explicit operator bool() const { return data; }
        size_t write(uint8_t b) { return write(&b, 1); }
        size_t write(const uint8_t *bytes, size_t n) {
            if (disk.shortWrite && !data->empty())
                return 0;
            if (disk.shortWrite)
                n = 1;
            data->append(reinterpret_cast<const char *>(bytes), n);
            return n;
        }
        void flush() {
            if (disk.buffered)
                data->resize(1);
        }
        size_t size() { return data->size(); }
        void close() {}
    };
    File open(string name, string mode) {
        if (noOpen)
            return {*this, nullptr};
        if (mode == "w")
            files[name].clear();
        return {*this, &files.at(name)};
    }
    bool exists(string name) { return files.count(name); }
    bool remove(string name) { return !noCleanup && files.erase(name); }
    bool rename(string from, string to) {
        if (failures.count(++renames) || !exists(from) || exists(to))
            return false;
        files[to] = files.at(from);
        files.erase(from);
        return true;
    }
};
struct NoMemory : ArduinoJson::Allocator {
    void *allocate(size_t) override { return nullptr; }
    void deallocate(void *) override {}
    void *reallocate(void *, size_t) override { return nullptr; }
};
int main() {
    JsonDocument doc;
    doc["id"] = "new";
    NoMemory allocator;
    JsonDocument overflow(&allocator);
    overflow["id"] = "new";
    Disk disk;
    assert(overflow.overflowed() && !profile_storage::replace(disk, path, overflow));
    assert(profile_storage::replace(disk, path, doc));
    assert(disk.files.size() == 1 && disk.files.at(path) == R"({"id":"new"})");
    for (int fault = 0; fault < 6; ++fault) {
        Disk fs;
        fs.noOpen = fault == 0;
        fs.shortWrite = fault == 1;
        fs.buffered = fault == 2;
        if (fault == 3)
            fs.failures = {1};
        if (fault == 4)
            fs.failures = {2};
        if (fault == 5)
            fs.failures = {2, 3};
        assert(!profile_storage::replace(fs, path, doc));
        assert(fs.files.size() == 1 && fs.files.at(readable(fs, path)) == "old");
        assert(recover(fs, path) && fs.files.at(path) == "old");
    }
    for (int step = 0; step < 4; ++step) {
        Disk fs;
        fs.files[temp] = step == 0 ? "prefix" : "new";
        if (step >= 2)
            assert(fs.rename(path, backup));
        if (step == 3)
            assert(fs.rename(temp, path));
        assert(recover(fs, path) && recover(fs, path));
        assert(fs.files.size() == 1 && fs.files.at(path) == (step == 3 ? "new" : "old"));
    }
    Disk interrupted;
    interrupted.files = {{backup, "old"}, {temp, "new"}};
    interrupted.failures = {1};
    assert(!recover(interrupted, path));
    assert(interrupted.files.at(readable(interrupted, path)) == "old");
    assert(recover(interrupted, path) && interrupted.files.size() == 1 && interrupted.files.at(path) == "old");

    Disk cleanup;
    cleanup.noCleanup = true;
    assert(profile_storage::replace(cleanup, path, doc));
    assert(cleanup.files.at(backup) == "old" && cleanup.files.at(readable(cleanup, path)) == R"({"id":"new"})");
    assert(!profile_storage::replace(cleanup, path, doc));
    cleanup.noCleanup = false;
    assert(recover(cleanup, path) && cleanup.files.size() == 1 && cleanup.exists(path));

    Disk fresh;
    fresh.files = {{temp, "prefix"}};
    assert(recover(fresh, path) && fresh.files.empty());
    fresh.failures = {1};
    assert(!profile_storage::replace(fresh, path, doc) && fresh.files.empty());
    assert(profile_storage::replace(fresh, path, doc) && fresh.files.size() == 1);
}
