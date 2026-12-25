#include "core/Json.h"
#include "game/HookManager.h"
#include "game/Signatures.h"
#include "game/generated/Layout.h"
#include "services/InventoryTransactions.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <new>
#define private public
#include "game/NativeHotbarSelection.h"
#undef private

using infinite::InventoryTransactions;
using infinite::game::NativeHotbarSelection;
using Transactions = InventoryTransactions;
using State = Transactions::State;
using namespace std::chrono_literals;
namespace {
constexpr Transactions::Session scope{3, 8};
constexpr uintptr_t hudTable = 0x1000, modelTable = 0x2000;
unsigned stockTicks = 0, selections = 0;
uint8_t selectedSlot = 0;
bool failSelection = false;
struct Model { uintptr_t table = modelTable; };
struct Hud {
    uintptr_t table = hudTable;
    std::array<unsigned char, infinite::game::abi::HotbarSelection_modelOffset - sizeof(uintptr_t)> padding{};
    Model* model;
};
static_assert(offsetof(Hud, model) == infinite::game::abi::HotbarSelection_modelOffset);
uintptr_t stock(void*) { return ++stockTicks; }
void select(void* model, int32_t slot, int32_t container) {
    assert(static_cast<Model*>(model)->table == modelTable && container == 0);
    ++selections;
    selectedSlot = static_cast<uint8_t>(slot);
    if (failSelection) throw std::bad_alloc();
}
void initialize(NativeHotbarSelection& native) {
    native.targets = {.tick = reinterpret_cast<uintptr_t>(stock), .construct = 0, .destroy = 0, .hudSelect = 0,
        .modelSelect = reinterpret_cast<uintptr_t>(select), .hudTable = hudTable, .modelTable = modelTable};
    native.original = reinterpret_cast<void*>(stock);
    native.installed = true;
}
Transactions::Ticket enqueue(Transactions& transactions, NativeHotbarSelection& native) {
    const Transactions::EnqueueResult result = transactions.enqueue(scope, Transactions::Owner::Script,
        Transactions::Select{2, native.userSequence()});
    assert(result.ticket);
    return *result.ticket;
}
void observedNextFrame() {
    NativeHotbarSelection native;
    initialize(native);
    Transactions transactions;
    transactions.observeSession(scope);
    Model model;
    Hud hud{.model = &model};
    const Transactions::Ticket ticket = enqueue(transactions, native);
    assert(!transactions.hasWork(scope, Transactions::DispatchKind::Transfer));
    const unsigned before = selections;
    native.beginFrame(scope.world, [] { return true; }, transactions);
    native.tick(&hud);
    assert(selections == before + 1 && transactions.state(ticket) == State::WaitingForReadback);
    unsigned reads = 0;
    native.endFrame(scope.world, [&] { ++reads; return selectedSlot; }, transactions);
    assert(reads == 0 && !transactions.takeResult(ticket));
    native.beginFrame(scope.world, [] { return true; }, transactions);
    native.tick(&hud);
    native.endFrame(scope.world, [&] { ++reads; return selectedSlot; }, transactions);
    const std::optional<Transactions::Result> result = transactions.takeResult(ticket);
    assert(result && result->state == State::Confirmed && reads == 1 && selections == before + 1);
    assert(std::get<Transactions::Select>(*result->evidence).hotbarSlot == 2);
}
void manualInputAndRevocation() {
    for (bool beforeDispatch : {true, false}) {
        NativeHotbarSelection native;
        initialize(native);
        Transactions transactions;
        transactions.observeSession(scope);
        Model model;
        Hud hud{.model = &model};
        const Transactions::Ticket ticket = enqueue(transactions, native);
        native.beginFrame(scope.world, [] { return true; }, transactions);
        if (beforeDispatch) native.changed();
        native.tick(&hud);
        if (!beforeDispatch) native.changed();
        native.endFrame(scope.world, [] { assert(false); return uint8_t{0}; }, transactions);
        const std::optional<Transactions::Result> result = transactions.takeResult(ticket);
        assert(result);
        if (beforeDispatch) assert(result->state == State::NotSubmitted && result->error == "hotbar_selection_superseded");
        else assert(result->state == State::Ambiguous);
    }
    NativeHotbarSelection native;
    initialize(native);
    Transactions transactions;
    transactions.observeSession(scope);
    Model model;
    Hud hud{.model = &model};
    const Transactions::Ticket ticket = enqueue(transactions, native);
    const unsigned before = selections;
    native.beginFrame(scope.world, [] { return false; }, transactions);
    native.tick(&hud);
    native.endFrame(scope.world, {}, transactions);
    assert(selections == before && transactions.state(ticket) == State::Queued);
    transactions.cancel(ticket);
    assert(transactions.takeResult(ticket)->state == State::Cancelled);
}
void interruptedCallAndWrongModel() {
    for (bool wrongModel : {true, false}) {
        NativeHotbarSelection native;
        initialize(native);
        Transactions transactions;
        transactions.observeSession(scope);
        Model model;
        if (wrongModel) model.table = 0;
        Hud hud{.model = &model};
        const Transactions::Ticket ticket = enqueue(transactions, native);
        native.beginFrame(scope.world, [] { return true; }, transactions);
        failSelection = !wrongModel;
        native.tick(&hud);
        native.endFrame(scope.world, {}, transactions);
        const std::optional<Transactions::Result> result = transactions.takeResult(ticket);
        assert(result);
        if (wrongModel) assert(result->state == State::NotSubmitted && result->error == "hotbar_selection_unavailable");
        else assert(result->state == State::Ambiguous);
        failSelection = false;
    }
}

void selectionEvents() {
    NativeHotbarSelection native;
    initialize(native);
    Transactions transactions;
    transactions.observeSession(scope);
    unsigned events = 0;
    bool manual = false;
    native.selected = [&](uint64_t world, uint8_t from, uint8_t to, bool fromHud) {
        assert(world == scope.world && from == 0 && to == 2);
        manual = fromHud;
        ++events;
    };
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.endFrame(scope.world, [] { return uint8_t{0}; }, transactions);
    assert(events == 0);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.manual(2, 0);
    native.endFrame(scope.world, [] { return uint8_t{2}; }, transactions);
    assert(events == 0);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.endFrame(scope.world, [] { return uint8_t{2}; }, transactions);
    assert(events == 1 && manual);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.endFrame(scope.world, [] { return uint8_t{0}; }, transactions);
    Model model;
    Hud hud{.model = &model};
    enqueue(transactions, native);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.tick(&hud);
    native.endFrame(scope.world, [] { return uint8_t{2}; }, transactions);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.endFrame(scope.world, [] { return uint8_t{2}; }, transactions);
    assert(events == 2 && !manual);
    native.beginFrame(scope.world, [] { return true; }, transactions, true);
    native.manual(0, 0);
    native.endFrame(scope.world, [] { return uint8_t{0}; }, transactions);
    native.beginFrame(scope.world + 1, [] { return true; }, transactions, true);
    native.endFrame(scope.world + 1, [] { return uint8_t{0}; }, transactions);
    assert(events == 2);
}
}
int main() {
    observedNextFrame();
    manualInputAndRevocation();
    interruptedCallAndWrongModel();
    selectionEvents();
    std::puts("native hotbar frame, observed selection and manual supersession fixture passed");
}
