#include "core/Json.h"
#include "game/InventoryReader.h"
#include "game/InventorySelection.h"
#include "game/InventoryTransactionPort.h"
#include "game/WorldSession.h"
#include "platform/net/ItemStackResponse.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <utility>

using namespace std::string_view_literals;
using infinite::net::ItemStackResponse;
using infinite::net::StackAddress;
using infinite::net::StackContainer;
using infinite::net::readItemStackResponse;

namespace {
using Status = ItemStackResponse::Status;
using Stack = ItemStackResponse::Stack;
constexpr int32_t request = -3;
constexpr std::array addresses{StackAddress{StackContainer::Inventory, 10}, StackAddress{StackContainer::Hotbar, 2}};
constexpr auto success = "\x00\x05\x02"sv;
constexpr auto source = "\x1e\x00\x01\x0a\x01\x00\x00\x01" "A" "\x00\x01"sv;
constexpr auto destination = "\x1d\x00\x01\x02\x07\x20\xb6\x02\x00\x01" "B" "\x00"sv;
constexpr auto rejected = "\x02\x05"sv;

std::string body(std::initializer_list<std::string_view> parts) {
    std::string result;
    for (std::string_view part : parts) result += part;
    return result;
}

void expect(std::string_view bytes, Status status) {
    const std::optional<ItemStackResponse> response = readItemStackResponse(bytes, request, addresses);
    assert(response && response->status == status);
}

using Transactions = infinite::InventoryTransactions;
constexpr Transactions::Session session{1, 18};
constexpr Transactions::Position from{Transactions::Position::playerInventory, 10};
constexpr Transactions::Position to{Transactions::Position::playerInventory, 2};
constexpr Transactions::Transfer refill{Transactions::Transfer::Kind::Refill, {from, 123, 32}, {to, 0, 0}, 32};
constexpr Transactions::Receipt receipt{request};
int nativePeer, otherPeer, nativePlayer;
bool readBack = false;
bool chestReadback = false;
constexpr uint64_t chestOpening = 1;
constexpr Transactions::Position chestFrom{chestOpening, 5};
constexpr Transactions::Transfer chestMove{Transactions::Transfer::Kind::Move, {chestFrom, 123, 32}, {to, 0, 0}, 32};
Transactions::Slot chestSource = chestMove.source, chestDestination = chestMove.destination, cursorValue{{0, 0}, 0, 0};

void invalid(std::string_view bytes) {
    try {
        readItemStackResponse(bytes, request, addresses);
    } catch (const infinite::Error& error) {
        assert(error.code == "inventory_wire");
        return;
    }
    assert(false);
}

void portReconciles(std::string_view packet) {
    using namespace infinite::game;
    WorldSession world;
    GameClient client;
    InventoryReader reader;
    Signatures signatures({});
    reader.install(signatures);
    Transactions transactions;
    infinite::auth::Session auth("test", "old", "new", 0);
    InventorySelection selection(world, auth);
    InventoryTransactionPort port(world, client, reader, selection, transactions);
    const auto admittedNow = [] { return true; };
    port.observe(&nativePlayer, admittedNow);
    const Transactions::EnqueueResult admitted = transactions.enqueue(session, Transactions::Owner::HotbarRefill, refill);
    assert(admitted.admission == Transactions::Admission::Queued && admitted.ticket);
    transactions.tick(Transactions::Clock::now(), [](const Transactions::Operation&, const Transactions::Submission& submit) {
        assert(submit.arm(receipt, Transactions::Clock::now()));
    });
    port.receive(session.world, &otherPeer, infinite::net::itemStackResponsePacket, packet);
    assert(transactions.state(*admitted.ticket) == Transactions::State::WaitingForAck);
    port.receive(session.world, &nativePeer, infinite::net::itemStackResponsePacket, packet);
    assert(transactions.state(*admitted.ticket) == Transactions::State::WaitingForReadback);
    port.observe(&nativePlayer, admittedNow);
    assert(!transactions.takeResult(*admitted.ticket));
    readBack = true;
    port.observe(&nativePlayer, admittedNow);
    const std::optional<Transactions::Result> result = transactions.takeResult(*admitted.ticket);
    assert(result && result->state == Transactions::State::Confirmed);
}

void chestReconciles() {
    using namespace infinite::game;
    readBack = false;
    chestReadback = true;
    WorldSession world;
    GameClient client;
    InventoryReader reader;
    Signatures signatures({});
    reader.install(signatures);
    Transactions transactions;
    infinite::auth::Session auth("test", "old", "new", 0);
    InventorySelection selection(world, auth);
    InventoryTransactionPort port(world, client, reader, selection, transactions);
    port.containers.install(signatures);
    const auto admittedNow = [] { return true; };
    port.observe(&nativePlayer, admittedNow);
    port.receive(session.world, &nativePeer, 0x2e, "\x08\x00\x00\x40\x00\x01"sv);
    const std::string contents = std::string("\x08\x1b", 2) + std::string(27, '\0') + std::string("\x07\0\0", 3);
    port.receive(session.world, &nativePeer, 0x31, contents);
    port.observe(&nativePlayer, admittedNow);
    const std::optional<InventoryTransactionPort::Container> chest = port.container(session.world);
    assert(chest && chest->opening == chestOpening && chest->capacity == 27 && chest->window == 8);
    assert(port.manualWindowOpen(session.world));
    const Transactions::EnqueueResult admitted = transactions.enqueue(session, Transactions::Owner::ChestPager, chestMove);
    assert(admitted.admission == Transactions::Admission::Queued);
    transactions.tick(Transactions::Clock::now(), [](const Transactions::Operation&, const Transactions::Submission& submit) {
        assert(submit.arm(receipt, Transactions::Clock::now()));
    });
    constexpr auto chestResponse = "\x01\x00\x05\x02\x07\x00\x01\x05\x00\x00\x00\x00\x00\x00"sv;
    const std::string accepted = body({chestResponse, destination});
    port.receive(session.world, &nativePeer, infinite::net::itemStackResponsePacket, accepted);
    assert(transactions.state(*admitted.ticket) == Transactions::State::WaitingForReadback);
    port.observe(&nativePlayer, admittedNow);
    assert(!transactions.takeResult(*admitted.ticket));
    chestSource = {chestFrom, 0, 0};
    chestDestination = {to, 155, 32};
    port.observe(&nativePlayer, admittedNow);
    assert(transactions.takeResult(*admitted.ticket)->state == Transactions::State::Confirmed);
    port.receive(session.world, &nativePeer, 0x2f, "\x08\x00\x00"sv);
    assert(!port.container(session.world));
    port.receive(session.world, &nativePeer, 0x2e, "\x08\x00\x00\x40\x00\x01"sv);
    port.receive(session.world, &nativePeer, 0x31, contents);
    assert(port.container(session.world)->opening != chestOpening);
    port.receive(session.world, &otherPeer, 0x2f, "\x08\x00\x00"sv);
    assert(port.container(session.world));
    chestReadback = false;
}
}

namespace infinite::auth {
Identity::Identity() : key(nullptr, +[](EVP_PKEY*) {}) {}
Session::Session(std::string, std::string, std::string, int) {}
Session::~Session() = default;
}

namespace infinite::game {

Signatures::Signatures(Image image) : loaded(std::move(image)) {}

bool WorldSession::matchesConnection(uint64_t revision, const void* peer) {
    return revision == session.world && peer == &nativePeer;
}
std::optional<uint64_t> WorldSession::connectionGeneration(uint64_t revision) {
    if (revision != session.world) return std::nullopt;
    return session.connection;
}
void* GameClient::primary(void* game) const { return game; }
void* GameClient::player(void* client) const { return client; }
void InventoryReader::install(Signatures&) { installed = true; }
ContainerReader::~ContainerReader() = default;
void ContainerReader::reset() {}
void ContainerReader::install(Signatures&) { installed = true; }
bool ContainerReader::visit(void* player, uint64_t opening, uint8_t window, uint16_t capacity,
    const std::function<void(const Borrowed&)>& visitor) {
    assert(player == &nativePlayer && opening == chestOpening && window == 8 && capacity == 27);
    visitor({&chestSource, &cursorValue, capacity, 0});
    return true;
}
const void* ContainerReader::Borrowed::slot(uint16_t index) const { assert(index == 5); return &chestSource; }
const void* ContainerReader::Borrowed::cursorStack() const { return &cursorValue; }
void* InventoryReader::inventoryComponent(void* player) const { return player; }
const void* InventoryReader::slot(void*, int) const { return &chestDestination; }
std::optional<std::string_view> InventoryReader::itemId(const void*) const { return std::nullopt; }
bool InventoryReader::serializePlayerSlot(void*, uint16_t, std::string&, std::string&) const { return false; }
std::optional<InventoryTransactions::Slot> InventoryReader::transactionStack(
    const void* stack, InventoryTransactions::Position position) const {
    const Transactions::Slot& actual = *static_cast<const Transactions::Slot*>(stack);
    assert(actual.position == position);
    return actual;
}
std::string_view InventoryReader::transferError(const void*, const void*, const InventoryTransactions::Transfer&) const { return {}; }
std::string_view InventoryReader::transferError(void*, const InventoryTransactions::Transfer&) const {
    return "fixture_not_submitted";
}
bool InventorySelection::playerInventoryOpen(uint64_t) const { return false; }
std::optional<InventoryTransactions::Slot> InventoryReader::transactionSlot(void* player,
    InventoryTransactions::Position position) const {
    assert(player == &nativePlayer);
    if (chestReadback) { assert(position == to); return chestDestination; }
    if (position == from) {
        if (readBack) return Transactions::Slot{from, 0, 0};
        return refill.source;
    }
    assert(position == to);
    if (readBack) return Transactions::Slot{to, 155, 32};
    return refill.destination;
}

}

int main() {
    const std::string accepted = body({"\x02\x01\x07"sv, success, source, destination});
    const std::optional<ItemStackResponse> response = readItemStackResponse(accepted, request, addresses);
    assert(response && response->status == Status::Accepted);
    assert((response->stacks == std::array{Stack{0, 0}, Stack{155, 32}}));
    expect(body({"\x01"sv, success, destination, source}), Status::Accepted);
    expect(body({"\x01"sv, rejected}), Status::Rejected);
    assert(!readItemStackResponse(accepted, -5, addresses));
    expect(body({"\x02"sv, success, source, destination, rejected}), Status::Uncertain);
    expect(body({"\x01\x00\x05\x01"sv, source}), Status::Uncertain);
    expect(body({"\x01"sv, success, destination, destination}), Status::Uncertain);

    std::string duplicate = body({"\x01\x00\x05\x03"sv, source, destination, source});
    expect(duplicate, Status::Uncertain);
    constexpr auto dynamic = "\x1e\x01\x17\x00\x00\x00\x01\x0a\x01\x00\x00\x00\x00\x00"sv;
    expect(body({"\x01"sv, success, dynamic, destination}), Status::Uncertain);
    constexpr auto invalidStack = "\x1d\x00\x01\x02\x02\x20\x00\x00\x00\x00"sv;
    expect(body({"\x01"sv, success, source, invalidStack}), Status::Uncertain);

    for (size_t size = 0; size < accepted.size(); ++size) invalid(std::string_view(accepted).substr(0, size));
    invalid(accepted + 'x');
    invalid("\x41"sv); // Response count exceeds its wire limit.
    invalid("\x01\x00\x05\x41"sv);
    invalid("\x01\x00\x05\x01\x1d\x02"sv);
    portReconciles(accepted);
    chestReconciles();
    std::puts("item stack response and port readback fixture passed");
}
