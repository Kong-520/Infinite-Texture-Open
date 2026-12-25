#include "services/PlayerActions.h"
#include "game/PlayerObservation.h"
#include "game/InventoryReader.h"
#include "game/PlayerEnvironment.h"
#include "game/NativeInventoryRequest.h"
#include "game/generated/Layout.h"
#include <cassert>
#include <cstdio>
#define private public
#include "game/PlayerActionPort.h"
#undef private

using namespace infinite;
using namespace infinite::game;
namespace {
alignas(8) std::array<unsigned char, abi::NavigationMining_playerFlagOffset + 1> player{};
alignas(8) std::array<unsigned char, abi::NavigationMining_modeActorOffset + sizeof(void*)> mode{};
constexpr uintptr_t base = 0x1000, survival = 0x2000;
constexpr std::array<float, 3> origin{1.5f, 65.5f, 3.5f};
unsigned starts = 0, stops = 0, clears = 0, survivalStarts = 0;
bool changeWorld = false;
int32_t health = 20;
unsigned interactions = 0, attacks = 0;
bool acceptInteraction = true;
WorldSession* currentWorld = nullptr;
template<class T> void store(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void* getMode(void* actor) { assert(actor == player.data()); return mode.data(); }
const void* position(const void* actor) { assert(actor == player.data()); return &origin; }
float reach(void* actor) { assert(actor == player.data()); return 5; }
bool start(void* current, const void* target, uint8_t face, bool* destroyed) {
    assert(current == mode.data() && face == 1);
    assert(field<int32_t>(target, 0) == 1 && field<int32_t>(target, 4) == 64 && field<int32_t>(target, 8) == 3);
    ++starts;
    *destroyed = false;
    if (changeWorld) currentWorld->changed();
    return false;
}
bool survivalStart(void* current, const void* target, uint8_t face, bool* destroyed) {
    ++survivalStarts;
    return start(current, target, face, destroyed);
}
void stop(void* current, const void*) { assert(current == mode.data()); ++stops; }
void clear(void* actor) { assert(actor == player.data()); ++clears; }
int32_t getHealth(const void* actor) { assert(actor == player.data()); return health; }
bool interact(void* current, const void* target, const void* point) {
    assert(current == mode.data() && target == player.data());
    assert(field<float>(point, sizeof(float)) == 0.5f);
    ++interactions;
    return acceptInteraction;
}
bool attack(void* current, const void* target) {
    assert(current == mode.data() && target == player.data());
    ++attacks;
    return true;
}
}
namespace infinite::game {
void WorldSession::changed() { serial.fetch_add(1); }
std::optional<PlayerEnvironment::Location> PlayerEnvironment::actorLocation(void*) const { return {}; }
}
int main() {
    WorldSession world;
    currentWorld = &world;
    GameClient clients;
    PlayerObservation observation;
    InventoryReader inventory;
    PlayerEnvironment environment;
    NativeInventoryRequest sender;
    NativeBlockUse use(inventory, environment, sender);
    PlayerActionPort port(clients, world, observation, use, environment);
    port.getMode = reinterpret_cast<uintptr_t>(getMode);
    port.position = reinterpret_cast<uintptr_t>(position);
    port.reach = reinterpret_cast<uintptr_t>(reach);
    port.baseTable = base;
    port.survivalTable = survival;
    port.mineStart = reinterpret_cast<uintptr_t>(start);
    port.survivalMineStart = reinterpret_cast<uintptr_t>(survivalStart);
    port.mineClear = reinterpret_cast<uintptr_t>(clear);
    port.mineStop = reinterpret_cast<uintptr_t>(stop);
    store(mode.data(), 0, base);
    store(mode.data(), abi::NavigationMining_modeActorOffset, player.data());
    const PlayerActionPort::Context context{nullptr, player.data(), world.revision(), 1};
    PlayerActions::Request request{world.revision(), PlayerActions::Kind::Mine};
    request.targeting = PlayerActions::Targeting::ExplicitBlock;
    request.block = PlayerActions::Block{1, 64, 3, 1};
    assert(port.harvest(context, request).state == PlayerActions::State::Submitted);
    assert(starts == 1 && clears == 1 && stops == 1);
    store(mode.data(), 0, survival);
    assert(port.harvest(context, request).state == PlayerActions::State::Submitted);
    assert(survivalStarts == 1 && starts == 2 && stops == 2);
    player[abi::NavigationMining_playerFlagOffset] = 1;
    assert(port.harvest(context, request).state == PlayerActions::State::Rejected && starts == 2);
    player[abi::NavigationMining_playerFlagOffset] = 0;
    request.block->x = 12;
    assert(port.harvest(context, request).state == PlayerActions::State::Rejected && starts == 2);
    request.block->x = 1;
    changeWorld = true;
    assert(port.harvest(context, request).state == PlayerActions::State::Uncertain);
    assert(starts == 3 && stops == 2 && clears == 2);
    port.health = reinterpret_cast<uintptr_t>(getHealth);
    port.attack = port.survivalAttack = reinterpret_cast<uintptr_t>(attack);
    port.entityInteract = port.survivalInteract = reinterpret_cast<uintptr_t>(interact);
    const PlayerActionPort::Mode activeMode{mode.data(), true};
    const PlayerActionPort::Vec3 point{0, 0.5f, 0};
    assert(port.entityAction(context, activeMode, PlayerActions::Kind::Interact, player.data(), point).state == PlayerActions::State::Submitted);
    assert(interactions == 1);
    acceptInteraction = false;
    assert(port.entityAction(context, activeMode, PlayerActions::Kind::Interact, player.data(), point).state == PlayerActions::State::Uncertain);
    assert(port.entityAction(context, activeMode, PlayerActions::Kind::Attack, player.data(), point).state == PlayerActions::State::Submitted);
    health = 0;
    assert(port.entityAction(context, activeMode, PlayerActions::Kind::Attack, player.data(), point).state == PlayerActions::State::Rejected && attacks == 1);
    std::puts("explicit harvest stock mode dispatch, reach, manual mining and world change checks passed");
}
