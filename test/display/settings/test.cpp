// c++ -std=c++17 -pthread -fsanitize=thread -Isrc -Itest/display/settings test/display/settings/test.cpp -o .pio/settings &&
// .pio/settings
#include <cassert>
#include <display/core/Property.h>
#include <thread>
using Favorites = std::vector<String>;
Favorites explode(const String &s, char) { return {s}; }
String implode(const Favorites &items, String sep) {
    String result;
    for (const auto &item : items) {
        if (!result.empty())
            result += sep;
        result += item;
    }
    return result;
}
template <class T> void retry(T value) {
    Preferences prefs;
    PropertyRegistry registry;
    Property<T> setting(registry, "test", value);
    setting.persist();
    prefs.fail = true;
    assert(!setting.store(prefs) && setting.isDirty());
    prefs.fail = false;
    assert(setting.store(prefs) && !setting.isDirty());
}
int main() {
    retry(1);
    retry(1UL);
    retry(true);
    retry(1.f);
    retry(1.0);
    retry(String("text"));
    retry(String());
    retry(Favorites{});
    PropertyRegistry registry;
    Preferences prefs;
    Property<Favorites> favorites(registry, "favorites", {});
    favorites.set({"old"});
    prefs.duringWrite = [&] { favorites.set({"new"}); };
    assert(favorites.store(prefs) && favorites.isDirty() && prefs.data == "old");
    prefs.duringWrite = {};
    assert(favorites.store(prefs) && !favorites.isDirty() && prefs.data == "new");
    prefs.fail = true;
    favorites.set({});
    assert(!favorites.store(prefs) && favorites.isDirty());
    prefs.fail = false;
    std::thread writer([&] {
        for (int i = 1; i <= 10000; ++i)
            favorites.set(Favorites(i % 32 + 1, String(64, 'x')));
    });
    for (int i = 0; i < 10000; ++i) {
        auto snapshot = favorites.get();
        assert(favorites.store(prefs));
        for (const auto &item : snapshot)
            assert(item.size() == 64);
    }
    writer.join();
    assert(favorites.store(prefs) && !favorites.isDirty() && prefs.data == implode(favorites.get(), ","));
}
