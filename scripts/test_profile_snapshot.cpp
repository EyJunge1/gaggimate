// c++ -std=c++17 -pthread -fsanitize=thread scripts/test_profile_snapshot.cpp -o .pio/snapshot
#include "../src/display/core/ProfileSnapshot.h"
#include <atomic>
#include <cassert>
#include <string>
#include <thread>
#include <vector>

struct Recipe {
    std::string label;
    std::vector<std::vector<std::string>> phases;
    int dose = 0;
};

int main() {
    ProfileSnapshot<Recipe> selection;
    const Recipe small{"a", {{"a"}}};
    const Recipe large{std::string(256, 'b'), std::vector<std::vector<std::string>>(100, {std::string(256, 'b')})};
    selection.replace(Recipe(small));
    const auto first = selection.read();
    std::atomic<bool> started{false}, done{false};
    std::thread render([&] {
        do {
            auto frame = selection.read();
            started = true;
            std::this_thread::yield();
            assert(frame->phases.size() == (frame->label == "a" ? 1 : 100));
            for (const auto &phase : frame->phases)
                assert(phase.at(0) == frame->label);
        } while (!done);
    });
    while (!started)
        std::this_thread::yield();
    for (int i = 0; i < 2000; ++i) {
        selection.replace(Recipe(i % 2 ? small : large));
        selection.update([](Recipe &r) { ++r.dose; });
    }
    done = true;
    render.join();
    assert(first->dose == 0 && first->label == "a" && selection.read()->dose == 1);
}
