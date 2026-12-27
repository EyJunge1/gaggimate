#include <display/plugins/ProfileImageUpload.h>
#include <map>
#include <string>
#include <unity.h>

using Path = std::string;
static const Path image = "/pi/a.bin", temp = "/pi/a.tmp", backup = "/pi/a.bin.bak";
static const uint8_t bytes[] = {'n', 'e', 'w'};

struct Storage {
    std::map<Path, std::string> files;
    int handles = 0;
    bool shortWrite = false;
    Path failRename, failRemove;
    struct File {
        Storage *fs = nullptr;
        Path path;
        operator bool() const { return fs != nullptr; }
        void close() {
            --fs->handles;
            fs = nullptr;
        }
        size_t write(const uint8_t *data, size_t len) {
            if (fs->shortWrite)
                --len;
            fs->files[path].append(reinterpret_cast<const char *>(data), len);
            return len;
        }
    };
    File open(const Path &path, const char *) {
        ++handles;
        files[path].clear();
        return {this, path};
    }
    bool exists(const Path &path) { return files.count(path); }
    bool remove(const Path &path) { return path != failRemove && files.erase(path); }
    bool rename(const Path &from, const Path &to) {
        if (failRename == from || !exists(from) || exists(to))
            return false;
        files[to] = files[from];
        files.erase(from);
        return true;
    }
};
using Upload = profile_image::Upload<Storage::File, Path>;
void setUp() {}
void tearDown() {}

static void test_disconnect_and_takeover() {
    Storage fs;
    Upload upload;
    int a, b;
    for (int i = 0; i < 100; ++i) {
        TEST_ASSERT_TRUE(upload.begin(fs, &a, "/pi/" + std::to_string(i) + ".tmp"));
        TEST_ASSERT_TRUE(upload.append(fs, &a, 0, bytes, 1));
        upload.cancel(fs, &a);
        TEST_ASSERT_EQUAL(0, fs.handles);
        TEST_ASSERT_TRUE(fs.files.empty());
    }
    upload.begin(fs, &a, "/pi/b.tmp");
    upload.begin(fs, &b, temp);
    upload.cancel(fs, &a);
    TEST_ASSERT_EQUAL(1, fs.handles);
    TEST_ASSERT_TRUE(upload.append(fs, &b, 0, bytes, 3));
    TEST_ASSERT_TRUE(upload.finish(fs, &b, image, 3));
    TEST_ASSERT_EQUAL(0, fs.handles);
    TEST_ASSERT_EQUAL(1, fs.files.size());
    TEST_ASSERT_EQUAL_STRING("new", fs.files.at(image).c_str());
}

static void test_incomplete_and_short_write() {
    Storage fs;
    Upload upload;
    upload.begin(fs, &fs, temp);
    upload.append(fs, &fs, 0, bytes, 1);
    TEST_ASSERT_FALSE(upload.finish(fs, &fs, image, 3));
    upload.begin(fs, &fs, temp);
    fs.shortWrite = true;
    TEST_ASSERT_FALSE(upload.append(fs, &fs, 0, bytes, 3));
    TEST_ASSERT_EQUAL(0, fs.handles);
    TEST_ASSERT_TRUE(fs.files.empty());
}

static void test_replace_and_rollback() {
    Storage fs;
    Upload upload;
    fs.files[image] = "old";
    for (const auto &failure : {image, temp, Path{}}) {
        fs.failRename = failure;
        upload.begin(fs, &fs, temp);
        upload.append(fs, &fs, 0, bytes, 1);
        upload.append(fs, &fs, 1, bytes + 1, 2);
        TEST_ASSERT_EQUAL(failure.empty(), upload.finish(fs, &fs, image, 3));
        TEST_ASSERT_EQUAL(0, fs.handles);
        TEST_ASSERT_EQUAL(1, fs.files.size());
        TEST_ASSERT_EQUAL_STRING(failure.empty() ? "new" : "old", fs.files.at(image).c_str());
    }
}

static void test_delete_missing_and_io_failure() {
    Storage fs;
    TEST_ASSERT_TRUE(profile_image::erase(fs, image));
    fs.files[image] = "old";
    fs.failRemove = image;
    TEST_ASSERT_FALSE(profile_image::erase(fs, image));
    TEST_ASSERT_TRUE(fs.exists(image));
    fs.failRemove.clear();
    fs.files[backup] = "older";
    TEST_ASSERT_TRUE(profile_image::erase(fs, image));
    TEST_ASSERT_TRUE(fs.files.empty());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_disconnect_and_takeover);
    RUN_TEST(test_incomplete_and_short_write);
    RUN_TEST(test_replace_and_rollback);
    RUN_TEST(test_delete_missing_and_io_failure);
    return UNITY_END();
}
