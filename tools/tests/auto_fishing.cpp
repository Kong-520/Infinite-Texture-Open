#include "services/AutoFishing.h"

#include <cassert>
#include <cstdio>

namespace {
using infinite::FishingCycle;
using infinite::FishingStatistics;
using Action = FishingCycle::Action;
using namespace std::chrono_literals;
constexpr FishingCycle::Time now{};
constexpr int64_t hook = 100;
constexpr int64_t nextHook = 101;
constexpr uint64_t world = 5;
constexpr FishingStatistics::Item fish{313, 1};
constexpr FishingStatistics::Item otherFish{313, 2};

void castsAndReels() {
    FishingCycle cycle;
    cycle.reset(now, 250ms);
    assert(cycle.observe(now + 249ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 250ms, FishingCycle::noHook, false) == Action::Cast);
    cycle.commit(Action::Cast, now + 250ms, FishingCycle::noHook);
    assert(cycle.observe(now + 251ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 300ms, hook, false) == Action::None);
    assert(cycle.observe(now + 350ms, hook, true) == Action::Reel);
    cycle.commit(Action::Reel, now + 350ms, hook);
    assert(cycle.observe(now + 1s, hook, true) == Action::None);
    assert(cycle.observe(now + 1849ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 1850ms, FishingCycle::noHook, false) == Action::Cast);
    cycle.commit(Action::Cast, now + 1850ms, FishingCycle::noHook);
    assert(cycle.observe(now + 3849ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 3850ms, FishingCycle::noHook, false) == Action::Cast);
}

void existingHookAndPrematureDisappearance() {
    FishingCycle cycle;
    cycle.reset(now, 250ms);
    assert(cycle.observe(now + 100ms, hook, true) == Action::None);
    assert(cycle.observe(now + 250ms, hook, false) == Action::None);
    assert(cycle.observe(now + 500ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 1999ms, FishingCycle::noHook, false) == Action::None);
    assert(cycle.observe(now + 2s, nextHook, true) == Action::Reel);
}

void inventories() {
    FishingStatistics statistics;
    using Notice = FishingStatistics::Notice;
    assert(statistics.takeNotice() == Notice::None);
    FishingStatistics::Inventory baseline{};
    baseline[0] = {fish, 4};
    statistics.start(world, std::nullopt);
    statistics.update(world, 0, {fish, 99});
    assert(!statistics.inventoryReady);
    statistics.replace(world, baseline);
    assert(statistics.inventoryReady && statistics.gained.empty());

    FishingStatistics::Inventory moved{};
    moved[1] = {fish, 4};
    statistics.replace(world, moved);
    assert(statistics.gained.empty());
    statistics.update(world, 1, {fish, 7});
    statistics.update(world, 1, {fish, 7});
    statistics.update(world, 2, {otherFish, 2});
    statistics.update(world + 1, 1, {fish, 99});
    statistics.reeled();
    assert(statistics.gained.at(fish) == 3 && statistics.gained.at(otherFish) == 2);
    assert(statistics.reels == 1);
    assert(statistics.takeNotice() == Notice::Reel);
    assert(statistics.takeNotice() == Notice::None);

    statistics.observationLost(world);
    statistics.update(world, 1, {fish, 99});
    assert(statistics.truncated && statistics.gained.at(fish) == 3);
    statistics.replace(world, baseline);
    statistics.update(world, 0, {fish, 5});
    assert(statistics.gained.at(fish) == 4);
    statistics.stop(FishingStatistics::StopReason::RodLost);
    assert(statistics.takeNotice() == Notice::Summary);
    assert(statistics.takeNotice() == Notice::None);
    statistics.update(world, 0, {fish, 99});
    assert(statistics.gained.at(fish) == 4 && statistics.reason == FishingStatistics::StopReason::RodLost);
    statistics.start(world + 1, baseline);
    assert(statistics.takeNotice() == Notice::None);
    assert(statistics.session == 2 && statistics.gained.empty() && statistics.reels == 0 && !statistics.truncated);
}
}

int main() {
    castsAndReels();
    existingHookAndPrematureDisappearance();
    inventories();
    std::puts("auto fishing fixture passed");
}
