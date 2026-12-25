#include "services/PlayerActions.h"
#include "services/InventoryTransactions.h"
#include "game/InventoryReader.h"
#include "game/BlockStates.h"
#include "game/BlockEntities.h"
#include "game/Signatures.h"
#include "game/generated/Layout.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#define private public
#include "game/PlayerEnvironment.h"
#include "game/NativeBlockUse.h"
#include "game/NativeInventoryRequest.h"
#undef private

using namespace infinite;
using namespace infinite::game;
namespace {
int player, client, block, fakeDimension, stack, connection;
unsigned allocated = 0, deleted = 0, constructed = 0, destroyed = 0, sends = 0;
bool failItem = false, failSend = false, available = true;
uint8_t selectedSlot = 2;
constexpr std::array<float, 3> origin{1.5f, 65.62f, 3.5f};
constexpr InventoryTransactions::Slot source{{0, 2}, 101, 16};
std::optional<InventoryTransactions::Slot> currentSource = source;
EngineSelection factory(int32_t kind) {
    assert(kind == 2);
    EngineSelection result;
    result.value = std::calloc(1, 0xe0);
    assert(result.value);
    ++allocated;
    return result;
}
void deleteTransaction(void* object) { ++deleted; std::free(object); }
void* setItem(void* object, const void* selected) {
    assert(selected == &stack);
    if (failItem) throw Error("test_item", "item copy failed");
    return object;
}
void* setBlock(void* object, const void* support) { assert(support == &block); return object; }
const void* selected(const void* actor) { assert(actor == &player); return &stack; }
const std::array<float, 3>* position(const void* actor) { assert(actor == &player); return &origin; }
void* getDimension(void* actor) { assert(actor == &player); return &fakeDimension; }
void makePacket(void* packet, void** transaction, bool reliable) {
    assert(reliable);
    ++constructed;
    std::memcpy(static_cast<unsigned char*>(packet) + 0x58, transaction, sizeof(void*));
    *transaction = nullptr;
}
void destroyPacket(void* packet) { ++destroyed; deleteTransaction(field<void*>(packet, 0x58)); }
void send(void* sender, const void* packet) {
    assert(sender == &connection);
    if (packet == &connection) return;
    ++sends;
    const void* transaction = field<const void*>(packet, 0x58);
    assert(field<int32_t>(transaction, 0x50) == 0 && field<uint8_t>(transaction, 0x54) == 0);
    assert(field<int32_t>(transaction, 0x58) == 1 && field<int32_t>(transaction, 0x5c) == 63 &&
        field<int32_t>(transaction, 0x60) == 3);
    assert(field<uint8_t>(transaction, 0x68) == 1 && field<int32_t>(transaction, 0x6c) == 2);
    assert((field<std::array<float, 3>>(transaction, 0xc0) == origin));
    assert((field<std::array<float, 3>>(transaction, 0xcc) == std::array<float, 3>{0.5f, 0.9375f, 0.5f}));
    assert(field<uint8_t>(transaction, 0xd8) == 1);
    if (failSend) throw Error("test_send", "send uncertain");
}
}
namespace infinite::game {
uint8_t InventoryReader::selectedHotbar(void* actor) const { assert(actor == &player); return selectedSlot; }
std::optional<InventoryTransactions::Slot> InventoryReader::transactionSlot(void* actor, InventoryTransactions::Position slot) const {
    assert(actor == &player && slot == source.position);
    return currentSource;
}
PlayerEnvironment::BlockSource PlayerEnvironment::openBlocks(void* currentClient, void* currentDimension) const {
    assert(currentClient == &client && currentDimension == &fakeDimension);
    if (!available) return {.error = "world_unavailable"};
    return {.source = &block, .dimension = &fakeDimension};
}
PlayerEnvironment::BlockView PlayerEnvironment::readBlock(const BlockSource& source, BlockPos target) const {
    assert(source.source == &block && target.x == 1 && target.y == 63 && target.z == 3);
    return {.block = &block};
}
}
int main() {
    InventoryReader inventory;
    PlayerEnvironment environment;
    environment.dimension = reinterpret_cast<uintptr_t>(getDimension);
    NativeInventoryRequest sender;
    sender.installed = true;
    sender.original = reinterpret_cast<void*>(send);
    sender.beginFrame();
    sender.capture(&connection, &connection);
    NativeBlockUse use(inventory, environment, sender);
    use.targets = {reinterpret_cast<uintptr_t>(factory), reinterpret_cast<uintptr_t>(makePacket),
        reinterpret_cast<uintptr_t>(destroyPacket), reinterpret_cast<uintptr_t>(deleteTransaction),
        reinterpret_cast<uintptr_t>(setItem), reinterpret_cast<uintptr_t>(setBlock),
        reinterpret_cast<uintptr_t>(selected), reinterpret_cast<uintptr_t>(position)};
    use.installed = true;
    PlayerActions::Request request{5, PlayerActions::Kind::Place};
    request.block = PlayerActions::Block{1, 63, 3, 1};
    request.targeting = PlayerActions::Targeting::ExplicitBlock;
    request.held = PlayerActions::Request::HeldStack{2, 101};
    request.click = {0.5f, 0.9375f, 0.5f};
    assert(use.place(&player, &client, request, [] { return true; }).state == PlayerActions::State::Submitted);
    assert(sends == 1 && allocated == 1 && deleted == 1 && constructed == 1 && destroyed == 1);
    assert(use.place(&player, &client, request, [] { return false; }).state == PlayerActions::State::Rejected);
    assert(sends == 1 && allocated == deleted && constructed == destroyed);
    selectedSlot = 3;
    assert(use.place(&player, &client, request, [] { return true; }).state == PlayerActions::State::Rejected);
    selectedSlot = 2;
    currentSource.reset();
    assert(use.place(&player, &client, request, [] { return true; }).state == PlayerActions::State::Rejected);
    currentSource = source;
    available = false;
    assert(use.place(&player, &client, request, [] { return true; }).state == PlayerActions::State::Rejected);
    available = true;
    failItem = true;
    try { use.place(&player, &client, request, [] { return true; }); assert(false); }
    catch (const Error& failure) { assert(failure.code == "test_item"); }
    assert(allocated == deleted && constructed == destroyed);
    failItem = false;
    failSend = true;
    try { use.place(&player, &client, request, [] { return true; }); assert(false); }
    catch (const Error& failure) { assert(failure.code == "test_send"); }
    assert(sends == 2 && allocated == deleted && constructed == destroyed);
    sender.endFrame();
    assert(use.place(&player, &client, request, [] { return true; }).state == PlayerActions::State::Rejected);
    std::puts("native block use field encoding, single submission, changed source and ownership checks passed");
}
