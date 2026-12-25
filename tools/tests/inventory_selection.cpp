#include "game/InventorySelection.h"
#include "game/generated/Layout.h"
#include "services/ChestMemory.h"
#include <dobby.h>
#include <array>
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
constexpr uintptr_t dispatch = 0x10000, inventory = 0x20000, hotbar = 0x30000;
constexpr uintptr_t inventoryFactory = 0x40000, hotbarFactory = 0x50000;
bool authorized = true, wrongFactory = false;
unsigned checks = 0, observations = 0;
dobby_instrument_callback_t observe;

void check(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
    ++checks;
}

void event(uint32_t id, const void* function) {
    DobbyRegisterContext registers{};
    registers.general.regs.x0 = id;
    registers.general.regs.x1 = reinterpret_cast<uintptr_t>(function);
    observe(nullptr, &registers);
}

void click(uintptr_t table, int32_t index) {
    struct Callable {
        uintptr_t table;
        int32_t* index;
    } callable{table, &index};
    static_assert(offsetof(Callable, index) == abi::ShulkerUi_factoryCaptureOffset);
    struct Function {
        std::array<char, abi::ShulkerUi_functionCallableOffset> storage;
        const Callable* callable;
    } function{{}, &callable};
    static_assert(offsetof(Function, callable) == abi::ShulkerUi_functionCallableOffset);
    event(abi::ShulkerUi_slotClickedEventId, &function);
}
}

namespace infinite::auth {
Session::Session(std::string, std::string, std::string, int) {}
Session::~Session() = default;
bool Session::authorized() const { return ::authorized; }
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    if (name == "NeEvent_OnClientEvent") return dispatch;
    if (name == "ShulkerUi_inventoryFactoryAddressPoint") return inventory;
    if (name == "ShulkerUi_hotbarFactoryAddressPoint") return hotbar;
    if (name == "ShulkerUi_inventorySlotFactory") return inventoryFactory;
    if (name == "ShulkerUi_hotbarSlotFactory") return hotbarFactory;
    throw std::runtime_error("Unexpected selection dependency");
}
uintptr_t Image::pointer(uintptr_t address) const {
    constexpr uintptr_t invoke = abi::ShulkerUi_factoryInvokeVirtualSlot * sizeof(uintptr_t);
    if (address == inventory + invoke) return inventoryFactory;
    if (address == hotbar + invoke) return wrongFactory ? inventoryFactory : hotbarFactory;
    throw std::runtime_error("Unexpected virtual slot");
}
void WorldSession::changed() { serial.fetch_add(1); }
}

extern "C" int DobbyHook(void*, void*, void**) { throw std::runtime_error("Unexpected replacement"); }
extern "C" int DobbyInstrument(void* target, dobby_instrument_callback_t callback) {
    check(reinterpret_cast<uintptr_t>(target) == dispatch, "Observe client events at dispatch");
    observe = callback;
    ++observations;
    return 0;
}

int main() {
    auth::Session session("", "", "", 0);
    WorldSession worlds;
    Signatures signatures({});
    HookManager hooks;
    InventorySelection selection(worlds, session);
    wrongFactory = true;
    try {
        selection.install(signatures, hooks);
        throw std::runtime_error("Accepted mismatched virtual slot");
    } catch (const Error& error) {
        check(error.code == "game_signature" && !selection.ready() && observations == 0, "Reject mismatched factory before installation");
    }
    wrongFactory = false;
    selection.install(signatures, hooks);
    selection.install(signatures, hooks);
    check(selection.ready() && observations == 1, "Install observer once");
    click(hotbar, 5);
    check(!selection.snapshot().enabled && selection.snapshot().slot == -1, "Disabled observer ignores clicks");
    const std::string revision = std::to_string(worlds.revision());
    const Json subscribed = selection.events("inventoryUi", revision, "");
    check(cJSON_GetArraySize(cJSON_GetObjectItem(subscribed.get(), "events")) == 0, "Exclude pre-subscription events");
    const std::string cursor = stringField(subscribed.get(), "sequence");
    event(abi::ShulkerUi_inventoryOpenEventId, nullptr);
    event(abi::ShulkerUi_inventoryOpenEventId, nullptr);
    click(hotbar, 0);
    click(hotbar, 0);
    click(inventory, 26);
    click(inventory, 27);
    click(dispatch, 2);
    const std::array<char, abi::ShulkerUi_functionCallableOffset + sizeof(void*)> emptyFunction{};
    event(abi::ShulkerUi_slotClickedEventId, emptyFunction.data());
    event(abi::ShulkerUi_screenPopEventId, nullptr);
    event(abi::ShulkerUi_inventoryCloseEventId, nullptr);
    event(abi::ShulkerUi_inventoryCloseEventId, nullptr);
    const Json observed = selection.events("inventoryUi", revision, cursor);
    const cJSON* rows = cJSON_GetObjectItem(observed.get(), "events");
    check(cJSON_GetArraySize(rows) == 5 && integerField(observed.get(), "dropped") == 0, "Keep physical transitions only");
    check(stringField(cJSON_GetArrayItem(rows, 0), "stage") == "opened" &&
        stringField(cJSON_GetArrayItem(rows, 4), "stage") == "closed", "Inventory menu transitions");
    check(!cJSON_HasObjectItem(cJSON_GetArrayItem(rows, 0), "slot") &&
        !cJSON_HasObjectItem(cJSON_GetArrayItem(rows, 4), "slot"), "Only clicks carry slots");
    check(stringField(cJSON_GetArrayItem(rows, 1), "stage") == "slotClicked" &&
        integerField(cJSON_GetArrayItem(rows, 1), "slot") == 0 && integerField(cJSON_GetArrayItem(rows, 2), "slot") == 0 &&
        integerField(cJSON_GetArrayItem(rows, 3), "slot") == 35, "Repeated hotbar clicks and last backpack slot");
    check(selection.snapshot().slot == -1, "UI subscriptions leave preview off");
    check(encode(selection.events("inventoryUi", revision, cursor).get()) == encode(observed.get()), "Independent readers share the same history");
    const std::string next = stringField(observed.get(), "sequence");
    for (int32_t i = 0; i < 40; ++i) click(hotbar, i % 9);
    const Json overflow = selection.events("inventoryUi", revision, next);
    const cJSON* retained = cJSON_GetObjectItem(overflow.get(), "events");
    check(cJSON_GetArraySize(retained) == 32 && integerField(overflow.get(), "dropped") == 8 &&
        integerField(cJSON_GetArrayItem(retained, 0), "slot") == 8 &&
        integerField(cJSON_GetArrayItem(retained, 31), "slot") == 3, "Inventory UI overflow and ordering");
    const std::string beforePreview = stringField(overflow.get(), "sequence");
    selection.setEnabled(true);
    click(hotbar, 7);
    selection.setEnabled(false);
    const Json shared = selection.events("inventoryUi", revision, beforePreview);
    check(cJSON_GetArraySize(cJSON_GetObjectItem(shared.get(), "events")) == 1,
        "Preview toggles preserve the script cursor and do not emit synthetic UI events");
    selection.setEnabled(true);
    for (int32_t index = 0; index < 27; ++index) {
        click(inventory, index);
        check(selection.snapshot().slot == index + 9, "Backpack slot mapping");
    }
    for (int32_t index = 0; index < 9; ++index) {
        click(hotbar, index);
        check(selection.snapshot().slot == index, "Hotbar slot mapping");
    }
    const InventorySelection::Snapshot last = selection.snapshot();
    click(dispatch, 2);
    click(inventory, 27);
    click(hotbar, -1);
    click(hotbar, 9);
    event(0, nullptr);
    check(selection.snapshot() == last, "Other factories and nonphysical slots do not replace the selection");
    click(hotbar, 8);
    check(selection.snapshot() != last, "A second click on the same slot fences a pending result");
    for (uint32_t id : {abi::ShulkerUi_inventoryOpenEventId, abi::ShulkerUi_inventoryCloseEventId, abi::ShulkerUi_screenPopEventId}) {
        click(inventory, 0);
        event(id, nullptr);
        check(selection.snapshot().slot == -1, "Menu transitions release the slot");
    }
    click(hotbar, 7);
    const uint64_t generation = worlds.revision();
    const std::string full = std::string("\0\x24", 2) + std::string(39, '\0');
    const std::string occupied("\0\x23\0\0\0\x01\x07\0\x02\0\0\0", 12);
    const std::string empty("\0\x01\0\0\0\0", 6);
    check(stringField(selection.events("inventoryServer", revision, "").get(), "sequence") == "0",
        "Inventory UI and server cursors are independent");
    selection.receive(generation, ChestMemory::slot, "\x02");
    selection.receive(generation, ChestMemory::slot, occupied);
    selection.receive(generation, ChestMemory::content, full);
    selection.receive(generation, ChestMemory::slot, empty);
    const Json batch = selection.events("inventoryServer", revision, "0");
    const cJSON* records = cJSON_GetObjectItem(batch.get(), "events");
    check(cJSON_GetArraySize(records) == 3 && selection.serverError().empty() && selection.snapshot().slot == 7,
        "Only player inventory messages reach the server stream, independently of preview selection");
    const cJSON* first = cJSON_GetArrayItem(records, 0);
    check(stringField(first, "stage") == "slotUpdated" && integerField(first, "slot") == 35 &&
        cJSON_IsTrue(cJSON_GetObjectItem(first, "occupied")) && integerField(first, "count") == 7 &&
        integerField(first, "runtimeId") == -1 && integerField(first, "aux") == 2, "Signed item update before a full snapshot");
    const cJSON* replacement = cJSON_GetArrayItem(records, 1);
    check(stringField(replacement, "stage") == "replaced" && !cJSON_HasObjectItem(replacement, "slot") &&
        !cJSON_HasObjectItem(replacement, "occupied"), "Full updates carry no slot data");
    const cJSON* cleared = cJSON_GetArrayItem(records, 2);
    check(stringField(cleared, "stage") == "slotUpdated" && integerField(cleared, "slot") == 1 &&
        cJSON_IsFalse(cJSON_GetObjectItem(cleared, "occupied")) && integerField(cleared, "count") == 0 &&
        !cJSON_HasObjectItem(cleared, "runtimeId") && !cJSON_HasObjectItem(cleared, "aux"), "Empty slot metadata");
    selection.receive(generation, ChestMemory::content, full.substr(0, full.size() - 1));
    selection.receive(generation, ChestMemory::content, full + "x");
    selection.receive(generation, ChestMemory::slot, occupied + "x");
    selection.receive(generation, ChestMemory::slot, std::string("\0\x24\0\0\0\0", 6));
    check(selection.serverError() == "inventory_wire" &&
        stringField(selection.events("inventoryServer", revision, "").get(), "sequence") == "3",
        "Incomplete, trailing or out-of-range inventory data publishes an error without advancing the cursor");
    selection.refilled(generation, 12, 2, 64);
    const Json refill = selection.events("hotbarRefill", revision, "0");
    const cJSON* refillRows = cJSON_GetObjectItem(refill.get(), "events");
    const cJSON* refillRow = cJSON_GetArrayItem(refillRows, 0);
    check(cJSON_GetArraySize(refillRows) == 1 && integerField(refillRow, "fromSlot") == 12 &&
        integerField(refillRow, "toSlot") == 2 && integerField(refillRow, "count") == 64 &&
        !cJSON_HasObjectItem(refillRow, "stage"), "Confirmed refill event retains the legacy fields");
    check(stringField(selection.events("hotbarRefill", revision, "1").get(), "sequence") == "1",
        "Refill readers retain independent cursors");
    selection.hotbarSelected(generation, 0, 2, true);
    selection.hotbarSelected(generation, 2, 3, false);
    const Json hotbarEvents = selection.events("hotbarSelection", revision, "0");
    const cJSON* hotbarRows = cJSON_GetObjectItem(hotbarEvents.get(), "events");
    const cJSON* manualSelection = cJSON_GetArrayItem(hotbarRows, 0);
    const cJSON* automaticSelection = cJSON_GetArrayItem(hotbarRows, 1);
    check(cJSON_GetArraySize(hotbarRows) == 2 && integerField(manualSelection, "previousSlot") == 0 &&
        integerField(manualSelection, "slot") == 2 && stringField(manualSelection, "source") == "hud" &&
        !cJSON_HasObjectItem(manualSelection, "stage"), "Manual hotbar events retain the legacy fields");
    check(integerField(automaticSelection, "previousSlot") == 2 && integerField(automaticSelection, "slot") == 3 &&
        stringField(automaticSelection, "source") == "automation", "Automation selections retain their source");
    worlds.changed();
    check(selection.snapshot().slot == -1, "World generation change invalidates the click");
    const Json stale = selection.events("inventoryUi", revision, beforePreview);
    check(stringField(stale.get(), "worldRevision") != revision && !cJSON_HasObjectItem(stale.get(), "events"),
        "World changes close the old event reader");
    const std::string newWorld = std::to_string(worlds.revision());
    selection.hotbarSelected(generation, 0, 2, true);
    check(stringField(selection.events("hotbarSelection", newWorld, "").get(), "sequence") == "0",
        "Hotbar selection history resets with the world");
    selection.refilled(generation, 12, 2, 64);
    check(stringField(selection.events("hotbarRefill", newWorld, "").get(), "sequence") == "0",
        "Old-world refills cannot enter the next world's history");
    check(stringField(selection.events("inventoryUi", newWorld, "").get(), "sequence") == "0", "New world has its own inventory history");
    selection.receive(worlds.revision(), ChestMemory::content, full);
    selection.receive(generation, ChestMemory::slot, occupied);
    check(selection.serverError().empty() && stringField(selection.events("inventoryServer", newWorld, "").get(), "sequence") == "1" &&
        !cJSON_HasObjectItem(selection.events("inventoryServer", revision, "3").get(), "events"),
        "Late packets cannot reset the new world's cursor or carry old errors across generations");
    click(inventory, 10);
    authorized = false;
    click(hotbar, 1);
    check(selection.snapshot().slot == -1, "Revocation clears the previous selection");
    check(stringField(selection.events("inventoryUi", newWorld, "").get(), "sequence") == "1", "Revocation skips UI observations");
    authorized = true;
    click(hotbar, 1);
    selection.setEnabled(false);
    selection.setEnabled(true);
    check(selection.snapshot().slot == -1, "Enable starts with an empty selection");
    std::cout << "PASS " << checks << " inventory selection checks\n";
}
