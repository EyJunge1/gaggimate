// After pio run -e display: c++ -std=c++17 -Isrc -Itest/display/brew -I.pio/libdeps/display/ArduinoJson/src
// test/display/brew/test.cpp -o .pio/brew && .pio/brew
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <display/core/process/BrewProcess.h>
static size_t allocations;
void *operator new(size_t n) {
    ++allocations;
    if (auto p = malloc(n))
        return p;
    throw std::bad_alloc();
}
void operator delete(void *p) noexcept { free(p); }
int main() {
    Profile profile{};
    profile.type = "standard";
    profile.dose = 18;
    Phase phase{};
    phase.name = String(80, 'a');
    phase.pumpAdvanced = {PumpTarget::PUMP_TARGET_PRESSURE, 10, 0};
    phase.transition = {TransitionType::LINEAR, TransitionTarget::VOLUMETRIC, 0, false};
    phase.targets.push_back({TargetType::TARGET_TYPE_RATIO, TargetOperator::GTE, 2});
    profile.phases.assign(100, phase);
    allocations = 0;
    BrewProcess brew(profile, ProcessTarget::VOLUMETRIC);
    auto construction = allocations;
    brew.releaseRequested = true;
    allocations = 0;
    brew.progress();
    printf("construction: %zu, transition: %zu\n", construction, allocations);
#ifndef BASELINE
    assert(construction < 300 && allocations == 0);
    profile.phases.clear();
    assert(brew.phaseIndex == 1 && brew.getBrewVolume() == 36);
    brew.updateVolume(18);
    assert(brew.getPumpPressure() == 5);
    brew.phaseStartVolume = 10;
    brew.updateVolume(23);
    assert(brew.getPumpPressure() == 5);
    brew.finish(PhaseExitReason::ABORTED, clockMs);
    clockMs += 5000;
    brew.updateVolume(40);
    brew.progress();
    assert(!brew.isActive() && brew.isComplete() && brew.finished == 10 && brew.phaseIndex == 1);
    assert(brew.lastExitReason == PhaseExitReason::ABORTED && brew.getNewDelayTime() < 0);
    profile.phases.push_back(phase);
    BrewProcess done(profile, ProcessTarget::VOLUMETRIC);
    done.updateVolume(36);
    done.progress();
    done.finish(PhaseExitReason::ABORTED, clockMs + 1);
    assert(done.finished == clockMs && done.lastExitReason == PhaseExitReason::TARGET_RATIO);
#endif
}
