#include "services/InventoryTransactions.h"
#include "game/HookManager.h"
#include "game/Signatures.h"
#include "game/generated/Layout.h"
#include "core/Json.h"
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <cstdio>
#define private public
#include "game/NativeInventoryRequest.h"
#undef private

using infinite::Error;
using infinite::InventoryTransactions;
using infinite::game::NativeInventoryRequest;
using Transactions = InventoryTransactions;
using namespace std::chrono_literals;

namespace {
struct Vector { void** begin; void** end; void** capacity; };
constexpr Transactions::Session session{5, 6};
constexpr Transactions::Position source{0, 10}, destination{0, 2};
constexpr Transactions::Transfer move{Transactions::Transfer::Kind::Move, {source, 123, 32}, {destination, 0, 0}, 12};
std::map<void*, size_t> allocated;
size_t allocationCount = 0, failAt = 0;
unsigned sends = 0, forwarded = 0, destroyedActions = 0, destroyedPackets = 0;
int32_t counter = -1;
bool throwOnSend = false, swapped = false;
const Transactions::Transfer* expectedTransfer = &move;
uintptr_t idTable = 0x1000;
struct Id { uintptr_t table; int32_t value; };
int sender, alternate;

template<class T> T load(const void* object, size_t offset) {
    T result;
    std::memcpy(&result, static_cast<const unsigned char*>(object) + offset, sizeof(result));
    return result;
}
void* allocate(size_t size) {
    if (++allocationCount == failAt) return nullptr;
    void* data = std::malloc(size);
    assert(data);
    allocated.emplace(data, size);
    return data;
}
void release(void* data) {
    assert(allocated.erase(data) == 1);
    std::free(data);
}
void action(void* data, uint8_t quantity, const void* from, const void* to) {
    assert(allocated.at(data) == infinite::game::abi::InventoryRequest_actionBytes);
    const Transactions::Transfer& transfer = *expectedTransfer;
    const auto group = [](Transactions::Position position) -> uint8_t {
        if (position.container != 0) return 7;
        if (position.slot < 9) return 29;
        return 30;
    };
    assert(load<uint8_t>(from, 0) == group(transfer.source.position));
    assert(load<uint8_t>(to, 0) == group(transfer.destination.position));
    assert(load<uint8_t>(from, 12) == transfer.source.position.slot && load<int32_t>(from, 16) == transfer.source.stackId);
    assert(load<uint8_t>(to, 12) == transfer.destination.position.slot && load<int32_t>(to, 16) == transfer.destination.stackId);
    if (transfer.kind != Transactions::Transfer::Kind::Swap) assert(quantity == transfer.quantity);
    std::memset(data, 0, allocated.at(data));
}
void swap(void* data, const void* from, const void* to) {
    swapped = true;
    action(data, move.quantity, from, to);
}
void destroyAction(void*) { ++destroyedActions; }
void makeData(void* data) { std::memset(data, 0, allocated.at(data)); }
void assignId(void* data, const Id* id) {
    assert(id->table == idTable);
    std::memcpy(data, id, sizeof(*id));
}
void advanceId(Id* id) { counter -= 2; id->value = counter; }
void clearVector(void* parent, size_t offset, void(*destroy)(void*)) {
    const Vector items = load<Vector>(parent, offset);
    if (!items.begin) return;
    assert(items.end == items.begin + 1 && items.capacity == items.end);
    destroy(*items.begin);
    release(*items.begin);
    release(items.begin);
}
void destroyData(void* data) { clearVector(data, 0x30, destroyAction); }
void destroyBatch(void* batch) { clearVector(batch, 0, destroyData); }
void makePacket(void* packet, void** batch) {
    std::memcpy(static_cast<unsigned char*>(packet) + 0x30, batch, sizeof(void*));
    *batch = nullptr;
}
void destroyPacket(void* packet) {
    ++destroyedPackets;
    void* batch = load<void*>(packet, 0x30);
    destroyBatch(batch);
    release(batch);
}
void send(void* nativeSender, const void* packet) {
    if (!packet) { ++forwarded; return; }
    assert(nativeSender == &sender);
    ++sends;
    if (throwOnSend) throw std::bad_alloc();
    void* batch = load<void*>(packet, 0x30);
    const Vector data = load<Vector>(batch, 0);
    assert(load<int32_t>(*data.begin, sizeof(uintptr_t)) == counter);
    const Vector actions = load<Vector>(*data.begin, 0x30);
    assert(allocated.at(*actions.begin) == infinite::game::abi::InventoryRequest_actionBytes);
}
void initialize(NativeInventoryRequest& request) {
    request.targets = {
        .send = reinterpret_cast<uintptr_t>(send),
        .allocate = reinterpret_cast<uintptr_t>(allocate),
        .deallocate = reinterpret_cast<uintptr_t>(release),
        .place = reinterpret_cast<uintptr_t>(action),
        .swap = reinterpret_cast<uintptr_t>(swap),
        .destroyAction = reinterpret_cast<uintptr_t>(destroyAction),
        .makeData = reinterpret_cast<uintptr_t>(makeData),
        .destroyData = reinterpret_cast<uintptr_t>(destroyData),
        .destroyBatch = reinterpret_cast<uintptr_t>(destroyBatch),
        .makePacket = reinterpret_cast<uintptr_t>(makePacket),
        .destroyPacket = reinterpret_cast<uintptr_t>(destroyPacket),
        .advanceId = reinterpret_cast<uintptr_t>(advanceId),
        .assignId = reinterpret_cast<uintptr_t>(assignId),
        .idTable = idTable,
        .counter = reinterpret_cast<uintptr_t>(&counter),
        .open = 0,
        .close = 0,
        .runtimeId = 0,
        .uiCall = 0,
        .uiMethod = 0,
    };
    request.original = reinterpret_cast<void*>(send);
    request.installed = true;
}
void allocationFailures() {
    for (size_t failure = 1; failure <= 5; ++failure) {
        NativeInventoryRequest request;
        initialize(request);
        request.beginFrame();
        request.capture(&sender, nullptr);
        Transactions transactions;
        transactions.observeSession(session);
        const Transactions::EnqueueResult ticket = transactions.enqueue(session, Transactions::Owner::Script, move);
        allocationCount = 0;
        failAt = failure;
        const unsigned before = sends;
        transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
            try { request.submit(move, submit, [] { return true; }); }
            catch (const Error& error) { assert(error.code == "inventory_allocation"); }
        });
        assert(sends == before && allocated.empty());
        assert(transactions.takeResult(*ticket.ticket)->state == Transactions::State::NotSubmitted);
        request.endFrame();
    }
    failAt = 0;
}
void submittedAndUncertain() {
    for (bool thrown : {false, true}) {
        NativeInventoryRequest request;
        initialize(request);
        request.beginFrame();
        request.capture(&sender, nullptr);
        Transactions transactions;
        transactions.observeSession(session);
        const Transactions::EnqueueResult ticket = transactions.enqueue(session, Transactions::Owner::Script, move);
        const unsigned before = sends;
        throwOnSend = thrown;
        transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
            try { request.submit(move, submit, [] { return true; }); }
            catch (const std::bad_alloc&) { assert(thrown); }
        });
        assert(sends == before + 1 && allocated.empty());
        assert(transactions.state(*ticket.ticket) == Transactions::State::WaitingForAck);
        transactions.tick(Transactions::Clock::now() + 9s, {});
        assert(transactions.takeResult(*ticket.ticket)->state == Transactions::State::Ambiguous);
        request.endFrame();
        assert(!request.hasSender());
    }
}
void currentWorld() {
    NativeInventoryRequest request;
    initialize(request);
    request.beginFrame();
    assert(!request.hasSender());
    request.capture(&sender, nullptr);
    assert(request.hasSender());
    Transactions transactions;
    transactions.observeSession(session);
    const Transactions::EnqueueResult ticket = transactions.enqueue(session, Transactions::Owner::Script, move);
    const unsigned before = sends;
    unsigned currentChecks = 0;
    transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
        request.submit(move, submit, [&] { return ++currentChecks == 1; });
    });
    assert(currentChecks == 2 && sends == before && allocated.empty());
    assert(transactions.takeResult(*ticket.ticket)->state == Transactions::State::NotSubmitted);
    request.endFrame();
    request.beginFrame();
    request.capture(&sender, nullptr);
    request.capture(&alternate, nullptr);
    assert(!request.hasSender());
    request.endFrame();
}

void swapRequest() {
    throwOnSend = false;
    NativeInventoryRequest request;
    initialize(request);
    request.beginFrame();
    request.capture(&sender, nullptr);
    Transactions transactions;
    transactions.observeSession(session);
    const Transactions::Transfer exchange{Transactions::Transfer::Kind::Swap, move.source, {destination, 42, 8}, 0};
    expectedTransfer = &exchange;
    const Transactions::EnqueueResult ticket = transactions.enqueue(session, Transactions::Owner::Script, exchange);
    const unsigned before = sends;
    transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
        request.submit(exchange, submit, [] { return true; });
    });
    assert(swapped && sends == before + 1 && allocated.empty());
    assert(transactions.state(*ticket.ticket) == Transactions::State::WaitingForAck);
    request.endFrame();
    expectedTransfer = &move;
}

void chestRequests() {
    constexpr Transactions::Position chest{17, 53};
    for (const Transactions::Transfer& transfer : {
        Transactions::Transfer{Transactions::Transfer::Kind::Move, {chest, 123, 32}, {destination, 0, 0}, 12},
        Transactions::Transfer{Transactions::Transfer::Kind::Move, move.source, {chest, 0, 0}, 32},
        Transactions::Transfer{Transactions::Transfer::Kind::Swap, {chest, 123, 32}, {source, 42, 8}, 0}}) {
        expectedTransfer = &transfer;
        NativeInventoryRequest request;
        initialize(request);
        request.beginFrame();
        request.capture(&sender, nullptr);
        Transactions transactions;
        transactions.observeSession(session);
        const Transactions::EnqueueResult ticket = transactions.enqueue(session, Transactions::Owner::ChestPager, transfer);
        const unsigned before = sends;
        transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
            request.submit(transfer, submit, [] { return true; });
        });
        assert(sends == before + 1 && allocated.empty());
        assert(transactions.state(*ticket.ticket) == Transactions::State::WaitingForAck);
        request.endFrame();
    }
    expectedTransfer = &move;
}
}
int main() {
    allocationFailures();
    submittedAndUncertain();
    currentWorld();
    swapRequest();
    chestRequests();
    assert(!allocated.size() && destroyedActions > 0 && destroyedPackets > 0 && forwarded > 0);
    std::puts("native inventory request ownership and single submission fixture passed");
}
