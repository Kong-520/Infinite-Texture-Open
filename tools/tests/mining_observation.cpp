#include "game/MiningObservation.h"
#include "game/HookManager.h"
#include "game/Signatures.h"
#include <dobby.h>
#include <cassert>
#include <cstdio>
#include <map>
#include <stdexcept>

using namespace infinite::game;
namespace {
constexpr uintptr_t advance = 0x1000, stop = 0x2000;
constexpr uintptr_t start = 0x3000;
using Start = bool(*)(void*, const MiningObservation::Position*, uint8_t, bool*);
Start startCallback = nullptr;
unsigned originalStarts = 0;
bool originalStart(void*, const MiningObservation::Position*, uint8_t, bool* destroyed) {
    ++originalStarts;
    *destroyed = true;
    return true;
}
std::map<uintptr_t, dobby_instrument_callback_t> callbacks;
int mode, foreignMode, player;
void* getMode(void* value) { assert(value == &player); return &mode; }
void call(uintptr_t target, const void* object) {
    DobbyRegisterContext context{};
    const MiningObservation::Position position{3, 64, -2};
    context.general.regs.x0 = reinterpret_cast<uintptr_t>(object);
    context.general.regs.x1 = reinterpret_cast<uintptr_t>(&position);
    context.general.regs.x2 = 1;
    callbacks.at(target)(nullptr, &context);
}
}
namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    if (name == "NavigationMining_advance") return advance;
    if (name == "NavigationMining_stop") return stop;
    if (name == "NavigationMining_start") return start;
    if (name == "Player_getGameMode") return reinterpret_cast<uintptr_t>(getMode);
    throw std::logic_error("Unexpected mining dependency");
}
void HookManager::instrument(uintptr_t target, void* callback) {
    assert(!callbacks.contains(target));
    callbacks.emplace(target, reinterpret_cast<dobby_instrument_callback_t>(callback));
}
void HookManager::install(uintptr_t target, void* callback, void** original) {
    assert(target == start && startCallback == nullptr);
    startCallback = reinterpret_cast<Start>(callback);
    *original = reinterpret_cast<void*>(originalStart);
}
}
int main() {
    MiningObservation observation;
    Signatures signatures({});
    HookManager hooks;
    observation.install(signatures, hooks);
    observation.install(signatures, hooks);
    assert(observation.ready() && callbacks.size() == 2);
    bool destroyed = false;
    const MiningObservation::Position target{1, 64, 2};
    assert(startCallback(&mode, &target, 1, &destroyed) && destroyed && originalStarts == 1);
    observation.intercept = [](void* game, void* value, const MiningObservation::Position& position, uint8_t face) {
        assert(game == &player && value == &mode && position.x == 1 && face == 1);
        return true;
    };
    observation.beginInput(&player);
    assert(!startCallback(&mode, &target, 1, &destroyed) && !destroyed && originalStarts == 1);
    observation.endInput();
    assert(startCallback(&mode, &target, 1, &destroyed) && originalStarts == 2);
    call(advance, &mode);
    assert(!observation.sample(7, &player).pulse);
    observation.beginFrame(7);
    call(advance, &foreignMode);
    assert(!observation.sample(7, &player).pulse);
    call(advance, &mode);
    const std::optional<MiningObservation::Pulse> pulse = observation.sample(7, &player).pulse;
    assert(pulse && pulse->position == (MiningObservation::Position{3, 64, -2}) && pulse->face == 1);
    assert(!observation.sample(8, &player).pulse);
    call(stop, &foreignMode);
    assert(observation.sample(7, &player).pulse);
    call(stop, &mode);
    assert(!observation.sample(7, &player).pulse);
    observation.endFrame();
    call(advance, &mode);
    assert(!observation.sample(7, &player).pulse);
    std::puts("mining observation frame, local mode and stop fixture passed");
}
