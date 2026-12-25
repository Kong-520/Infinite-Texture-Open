#include "game/EngineTypes.h"
#include "game/GameUpdate.h"
#include "game/WorldSession.h"
#include "game/InventoryTransactionPort.h"
#include "game/InventoryReader.h"
#include "game/InventorySelection.h"
#include "game/generated/Layout.h"
#include "platform/auth/Session.h"
#include <cassert>
#include <iostream>
#define private public
#include "game/ContainerScenes.h"
#undef private

using namespace infinite;
using namespace infinite::game;
namespace {
bool active = true;
std::optional<uint8_t> window = 8;
unsigned closes = 0, releases = 0;
constexpr uintptr_t sceneTable = 0x100, sceneControl = 0x200, screenTable = 0x300, screenControl = 0x400;
alignas(16) std::array<unsigned char, 128> scene{};
alignas(16) std::array<unsigned char, 4096> screen{};
alignas(16) std::array<unsigned char, 128> view{};
void* controllerObject = screen.data() + abi::ChestScene_inPlaceObject;
void* helper = view.data();
int player;
void closeHelper(void* value) { assert(value == helper); ++closes; }
void release(ContainerScenes::Owner* owner) { assert(owner->control == scene.data()); ++releases; }
void put(void* address, size_t offset, const auto& value) {
    std::memcpy(static_cast<unsigned char*>(address) + offset, &value, sizeof(value));
}
void prepare(ContainerScenes& scenes) {
    put(scene.data(), 0, sceneControl);
    put(scene.data(), abi::ChestScene_strongOwners, int64_t{0});
    put(scene.data() + abi::ChestScene_inPlaceObject, 0, sceneTable);
    put(scene.data() + abi::ChestScene_inPlaceObject, abi::Hud_sceneViewOffset, view.data());
    put(view.data(), abi::Hud_viewControllerOffset, ContainerScenes::Owner{controllerObject, screen.data()});
    put(screen.data(), 0, screenControl);
    put(screen.data(), abi::ChestScene_strongOwners, int64_t{0});
    put(controllerObject, 0, screenTable);
    put(controllerObject, abi::ChestScene_closeHelper, helper);
    put(controllerObject, abi::ChestScene_originKind, uint32_t{1});
    put(controllerObject, abi::ChestScene_origin, chest::Position{1, 2, 3});
    put(controllerObject, abi::ChestScene_player, &player);
    scenes.targets.sceneTable = sceneTable;
    scenes.targets.sceneControl = sceneControl;
    scenes.targets.controllerTable = screenTable;
    scenes.targets.controllerControl = screenControl;
    scenes.targets.push = 0x500;
    scenes.targets.closeCaller = 0x600;
    scenes.targets.release = reinterpret_cast<uintptr_t>(release);
    scenes.originalClose = reinterpret_cast<void*>(closeHelper);
    scenes.installed = true;
}
}
namespace infinite::game {
bool GameUpdate::active() { return ::active; }
std::optional<uint8_t> InventoryTransactionPort::containerWindow(uint64_t) const { return ::window; }
bool InventoryTransactionPort::present(uint8_t, const void*) { return false; }
ContainerReader::~ContainerReader() = default;
}
namespace infinite::auth {
Identity::Identity() : key(nullptr, +[](EVP_PKEY*) {}) {}
Session::Session(std::string, std::string, std::string, int) {}
Session::~Session() = default;
}
int main() {
    WorldSession worlds;
    GameClient clients;
    InventoryReader reader;
    InventoryTransactions transactions;
    auth::Session auth("", "", "", 0);
    InventorySelection selection(worlds, auth);
    InventoryTransactionPort port(worlds, clients, reader, selection, transactions);
    ContainerScenes scenes(worlds);
    prepare(scenes);
    const chest::Location location{{1, 2, 3}, {}};
    std::array<unsigned char, 192> capture{};
    put(capture.data(), abi::ChestScene_dispatchPosition, location.lead);
    put(capture.data(), abi::ChestScene_dispatchType, uint8_t{0});
    put(capture.data(), abi::ChestScene_dispatchWindow, uint8_t{8});
    put(capture.data(), abi::ChestScene_dispatchPlayer, &player);
    DobbyRegisterContext context{};
    context.general.regs.x19 = reinterpret_cast<uintptr_t>(capture.data());
    assert(scenes.arm(worlds.revision(), location, &player, port));
    scenes.enter(context);
    scenes.leave();
    assert(!scenes.held());
    std::array<unsigned char, 64> event{};
    put(event.data(), abi::ChestScene_eventPosition, location.lead);
    put(event.data(), abi::ChestScene_eventType, uint8_t{0});
    ContainerScenes::Owner temporary{scene.data() + abi::ChestScene_inPlaceObject, scene.data()};
    scenes.enter(context);
    context.general.regs.x19 = reinterpret_cast<uintptr_t>(event.data());
    context.general.regs.x1 = reinterpret_cast<uintptr_t>(&temporary);
    context.general.regs.x8 = scenes.targets.push;
    scenes.push(context);
    scenes.leave();
    assert(scenes.held() && !temporary.object && !temporary.control);
    assert(context.general.regs.x8 != scenes.targets.push);
    scenes.retire(true);
    assert(closes == 1 && releases == 1 && !scenes.held());
    scenes.close(helper, controllerObject, scenes.targets.closeCaller + sizeof(uint32_t));
    assert(closes == 1 && scenes.closedControllers.empty());
    scenes.close(helper, controllerObject, scenes.targets.closeCaller + sizeof(uint32_t));
    assert(closes == 2);
    scenes.scene = {scene.data() + abi::ChestScene_inPlaceObject, scene.data()};
    scenes.world = worlds.revision();
    scenes.retire(false);
    scenes.close(helper, controllerObject, scenes.targets.closeCaller + sizeof(uint32_t));
    assert(closes == 2 && releases == 2 && scenes.closedControllers.empty());
    assert(scenes.arm(worlds.revision(), location, &player, port));
    window = 9;
    context.general.regs.x19 = reinterpret_cast<uintptr_t>(capture.data());
    scenes.enter(context);
    context.general.regs.x19 = reinterpret_cast<uintptr_t>(event.data());
    temporary = {scene.data() + abi::ChestScene_inPlaceObject, scene.data()};
    context.general.regs.x8 = scenes.targets.push;
    scenes.push(context);
    scenes.leave();
    assert(!scenes.held() && temporary.control);
    scenes.retire(false);
    std::cout << "container scene ownership, exact window correlation, retirement and delayed destructor passed\n";
}
