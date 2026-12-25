#include "game/InventoryReader.h"
#include "game/ActorComponents.h"
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
unsigned checks = 0, resolutions = 0, packets = 0, streams = 0, slotReads = 0;
bool relationships = true, failStream = false, failWrite = false, overrideWire = false;
std::string customWire, streamBytes;
std::vector<char> releases;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
template<class T> void put(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void setText(void* target, const std::string& text) {
    EngineString value;
    if (text.size() <= 22) {
        value.bytes[0] = text.size() * 2;
        std::memcpy(value.bytes.data() + 1, text.data(), text.size());
    } else {
        value.bytes[0] = 1;
        put(&value, 8, text.size());
        put(&value, 16, text.data());
    }
    std::memcpy(target, &value, sizeof(value));
}
struct Stack {
    uintptr_t padding = 0;
    const void* holder = nullptr;
    const void* tag = nullptr;
    const void* block = nullptr;
    std::array<unsigned char, 32> identifier{};
    std::string name;
    int32_t maximum = 0, damage = 0;
    uint32_t count = 64, aux = 2;
    int32_t numeric = 5, network = -7;
    bool hasNetwork = true;
    uint8_t stackMaximum = 64;
    bool charged = false;
    std::string extra = std::string(10, '\0');
};
unsigned limitCalls = 0, compareCalls = 0, chargeCalls = 0;
const void* compareFirst = nullptr;
const void* compareSecond = nullptr;
uint8_t getStackLimit(const void* object) { ++limitCalls; return static_cast<const Stack*>(object)->stackMaximum; }
bool canStack(const void* first, const void* second) {
    ++compareCalls;
    compareFirst = first;
    compareSecond = second;
    return static_cast<const Stack*>(first)->name == static_cast<const Stack*>(second)->name;
}
bool isCharged(const void* object) { ++chargeCalls; return static_cast<const Stack*>(object)->charged; }
std::array<uintptr_t, 54> itemTable{};
std::array<unsigned char, 0x200> itemStorage{};
const void* nativeItem = itemStorage.data();
std::array<uintptr_t, 12> tagTables{};
bool enchanted = false, glint = false;
bool miningRelationships = true;
float miningProgress = 0.25f;
int32_t miningEfficiency = 2;
unsigned farmingEnchantmentReads = 0;
int32_t getMiningEfficiency(int32_t id, const void*) {
    if (id == 18) { ++farmingEnchantmentReads; return 3; }
    if (id == 16) { ++farmingEnchantmentReads; return 0; }
    check(id == 15, "Stock Efficiency enchantment ID");
    return miningEfficiency;
}
float getMiningProgress(const void*, const void*, const int32_t* modifiers) {
    check(modifiers[0] == 0 && modifiers[1] == 0 && modifiers[2] == 0 && modifiers[3] == miningEfficiency,
        "Mining progress receives the legacy Efficiency formula input");
    return miningProgress;
}
uint8_t animation = 0;
int32_t duration = 0, rarityBase = 0, rarityEffective = 0;
std::array<unsigned, 6> getterCalls{};
bool hasEnchantment(const void*) { ++getterCalls[0]; return enchanted; }
uint8_t getAnimation(const void*) { ++getterCalls[1]; return animation; }
int32_t getDuration(const void*, const void*) { ++getterCalls[2]; return duration; }
bool getGlint(const void*) { ++getterCalls[3]; return glint; }
int32_t getBaseRarity(const void*) { ++getterCalls[4]; return rarityBase; }
int32_t getEffectiveRarity(const void*, const void*) { ++getterCalls[5]; return rarityEffective; }

struct Tags {
    std::vector<std::unique_ptr<std::array<uintptr_t, 16>>> storage;
    void* allocate() {
        storage.push_back(std::make_unique<std::array<uintptr_t, 16>>());
        return storage.back()->data();
    }
    void* tag(size_t type) {
        void* value = allocate();
        put(value, 0, tagTables[type]);
        return value;
    }
    void* shortTag(int16_t number) {
        void* value = tag(2);
        put(value, abi::NativeTag_payload, number);
        return value;
    }
    void* text(const std::string& name) {
        void* value = tag(8);
        setText(static_cast<unsigned char*>(value) + abi::NativeTag_payload, name);
        return value;
    }
    void* compound(std::initializer_list<std::pair<std::string, void*>> members) {
        void* value = tag(10);
        void* previous = nullptr;
        for (const auto& [key, tag] : members) {
            auto* node = static_cast<unsigned char*>(allocate());
            setText(static_cast<unsigned char*>(node) + abi::NativeTag_nodeKey, key);
            std::memcpy(static_cast<unsigned char*>(node) + abi::NativeTag_nodeValue, tag, 32);
            if (previous) put(previous, abi::NativeTag_nodeRight, node);
            else put(value, abi::NativeTag_compoundRoot, node);
            previous = node;
        }
        return value;
    }
    void* list(std::initializer_list<void*> elements) {
        void* value = tag(9);
        auto* data = static_cast<unsigned char*>(allocate());
        size_t index = 0;
        for (auto* element : elements) put(data, index++ * 8, element);
        put(value, abi::NativeTag_vectorBegin, data);
        put(value, abi::NativeTag_vectorEnd, data + index * 8);
        return value;
    }
};
Stack empty, stone, helmet;
struct Container {
    std::array<const Stack*, 36> items{};
    Container() { items.fill(&empty); }
};
// The engine container starts with its vtable pointer.
struct NativeContainer {
    const uintptr_t* vtable;
    Container* contents;
};
const void* getNativeSlot(void* object, int index) {
    ++slotReads;
    return static_cast<NativeContainer*>(object)->contents->items[index];
}
std::array<unsigned char, 0x130> inventory{};
void* currentInventory = inventory.data();
uint64_t selectedState = uint64_t{2} << 32;
void* getInventory(void*) { return currentInventory; }
uint64_t getSelected(void*) { return selectedState; }
const void* getIdentifier(const void* object) { return static_cast<const Stack*>(object)->identifier.data(); }
unsigned durabilityReads = 0;
int32_t getMaximum(const void* object) {
    ++durabilityReads;
    return static_cast<const Stack*>(object)->maximum;
}
int32_t getDamage(const void* object) {
    ++durabilityReads;
    return static_cast<const Stack*>(object)->damage;
}

void number(std::string& bytes, uint32_t value) {
    do {
        const auto low = value & 127;
        value >>= 7;
        bytes.push_back(static_cast<char>(low | (value ? 128 : 0)));
    } while (value);
}
void signedNumber(std::string& bytes, int32_t value) {
    number(bytes, (static_cast<uint32_t>(value) << 1) ^ static_cast<uint32_t>(value >> 31));
}
std::string wire(const Stack& item, int index) {
    std::string bytes;
    number(bytes, 0);
    number(bytes, index);
    bytes.push_back(0);
    bytes.push_back(1);
    bytes.append(4, '\0');
    number(bytes, 0); // Empty storage item.
    signedNumber(bytes, item.numeric);
    bytes.push_back(static_cast<char>(item.count));
    bytes.push_back(static_cast<char>(item.count >> 8));
    number(bytes, item.aux);
    bytes.push_back(item.hasNetwork);
    if (item.hasNetwork) signedNumber(bytes, item.network);
    signedNumber(bytes, -1);
    number(bytes, item.extra.size());
    bytes.append(item.extra);
    return bytes;
}
struct Slot { const Stack* stack; uint32_t index; };
void slotConstructor(void* object, int8_t container, uint32_t index, const void* stack) {
    check(container == 0, "Stock inventory container ID");
    put(object, 0, Slot{static_cast<const Stack*>(stack), index});
    ++packets;
}
void slotDestructor(void*) { --packets; releases.push_back('p'); }
void streamConstructor(void*) {
    if (failStream) throw Error("fixture", "stream construction failed");
    ++streams;
}
void streamDestructor(void* object) {
    --streams;
    releases.push_back('s');
    std::memset(object, 0xa5, abi::InventoryRead_streamBytes);
    streamBytes.clear();
}
void slotWrite(void* object, void* stream) {
    if (failWrite) throw Error("fixture", "serialization failed");
    const auto packet = field<Slot>(object, 0);
    streamBytes = overrideWire ? customWire : wire(*packet.stack, packet.index);
    setText(static_cast<unsigned char*>(stream) + abi::InventoryRead_streamStringOffset, streamBytes);
}

struct Player {
    std::array<unsigned char, 0x450> actor{};
    std::array<unsigned char, 96> registry{}, storage{};
    std::array<unsigned char, 32> record{};
    std::array<size_t, 1> buckets{0};
    std::array<uint32_t, 2048> sparse{};
    std::array<const uint32_t*, 1> sparsePages{sparse.data()};
    std::array<void*, 2> equipment{};
    std::array<const void*, 1> densePages{equipment.data()};
    Player() {
        put(actor.data(), abi::Actor_registryOffset, registry.data());
        put(actor.data(), abi::Actor_entityOffset, uint32_t{7});
        put(registry.data(), abi::ActorRegistry_bucketsOffset, buckets.data());
        put(registry.data(), abi::ActorRegistry_bucketsEndOffset, buckets.data() + 1);
        put(registry.data(), abi::ActorRegistry_recordsOffset, record.data());
        put(record.data(), 0, SIZE_MAX);
        put(record.data(), abi::ActorRegistry_recordHashOffset, abi::InventoryRead_equipmentHash);
        put(record.data(), abi::ActorRegistry_recordStorageOffset, storage.data());
        put(storage.data(), abi::ActorStorage_sparseOffset, sparsePages.data());
        put(storage.data(), abi::ActorStorage_sparseEndOffset, sparsePages.data() + 1);
        put(storage.data(), abi::ActorStorage_denseOffset, densePages.data());
        sparse.fill(UINT32_MAX);
    }
};
template<class F> void rejects(F action, const char* code) {
    bool caught = false;
    try { action(); }
    catch (const Error& error) { caught = error.code == code; }
    check(caught && packets == 0 && streams == 0, "Failure releases constructed native owners");
}
const cJSON* member(const cJSON* object, const char* name) { return cJSON_GetObjectItemCaseSensitive(object, name); }
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    ++resolutions;
    if (name == "InventoryRead_getInventory") return reinterpret_cast<uintptr_t>(getInventory);
    if (name == "InventoryRead_getSelectedState") return reinterpret_cast<uintptr_t>(getSelected);
    if (name == "ItemStack_getIdentifierRef") return reinterpret_cast<uintptr_t>(getIdentifier);
    if (name == "ItemStack_getMaximumDurability") return reinterpret_cast<uintptr_t>(getMaximum);
    if (name == "ItemStack_getDamageValue") return reinterpret_cast<uintptr_t>(getDamage);
    if (name == "ScriptPlayerPlace_inventorySlotCtor") return reinterpret_cast<uintptr_t>(slotConstructor);
    if (name == "InventoryRead_slotWrite") return reinterpret_cast<uintptr_t>(slotWrite);
    if (name == "InventoryRead_slotDestroy") return reinterpret_cast<uintptr_t>(slotDestructor);
    if (name == "InventoryRead_streamCtor") return reinterpret_cast<uintptr_t>(streamConstructor);
    if (name == "InventoryRead_streamDestroy") return reinterpret_cast<uintptr_t>(streamDestructor);
    if (name == "InventoryWire_slotTable") return 0x1000;
    if (name == "InventoryWire_streamTable") return 0x2000;
    if (name == "ItemStack_hasEnchantmentData") return reinterpret_cast<uintptr_t>(hasEnchantment);
    if (name == "ItemStack_getUseAnimation") return reinterpret_cast<uintptr_t>(getAnimation);
    if (name == "Trajectory_maximumUse") return reinterpret_cast<uintptr_t>(getDuration);
    if (name == "ItemStack_hasGlint") return reinterpret_cast<uintptr_t>(getGlint);
    if (name == "Item_hasGlint") return 0x4000;
    if (name == "ComponentItem_hasGlint") return 0x5000;
    if (name == "Item_getBaseRarity") return reinterpret_cast<uintptr_t>(getBaseRarity);
    if (name == "Item_getEffectiveRarity") return reinterpret_cast<uintptr_t>(getEffectiveRarity);
    if (name == "ChestPager_stackLimit") return reinterpret_cast<uintptr_t>(getStackLimit);
    if (name == "ChestPager_canStack") return reinterpret_cast<uintptr_t>(canStack);
    if (name == "ItemStack_isCharged") return reinterpret_cast<uintptr_t>(isCharged);
    if (name == "AutoTool_destroyProgressForStack") return reinterpret_cast<uintptr_t>(getMiningProgress);
    if (name == "ItemStack_getEnchantmentLevel") return reinterpret_cast<uintptr_t>(getMiningEfficiency);
    if (name == "Block_getDestroySpeed") return 0x7000;
    if (name == "ItemStack_CanHarvestForMining") return 0x8000;
    if (name == "ItemStack_GetDestroySpeedForBlock") return 0x9000;
    if (name == "NativeTag_ByteTagTable") return tagTables[1];
    if (name == "NativeTag_IntTagTable") return tagTables[3];
    if (name == "NativeTag_Int64TagTable") return tagTables[4];
    if (name == "NativeTag_ShortTagTable") return tagTables[2];
    if (name == "NativeTag_StringTagTable") return tagTables[8];
    if (name == "NativeTag_ListTagTable") return tagTables[9];
    if (name == "NativeTag_CompoundTagTable") return tagTables[10];
    return 0x3000;
}
uintptr_t Image::pointer(uintptr_t address) const {
    if (address == 0x1000) return relationships ? reinterpret_cast<uintptr_t>(slotDestructor) : 0;
    if (address == 0x1040) return reinterpret_cast<uintptr_t>(slotWrite);
    if (address == 0x2000) return reinterpret_cast<uintptr_t>(streamDestructor);
    throw std::runtime_error("Unexpected ownership witness");
}

uintptr_t Image::branch(uintptr_t address, bool link) const {
    check(link, "Mining formula calls its semantic helpers with BL");
    const uintptr_t progress = reinterpret_cast<uintptr_t>(getMiningProgress);
    if (!miningRelationships) return 0x9000;
    if (address == progress + abi::AutoTool_firstBlockSpeedCallOffset ||
        address == progress + abi::AutoTool_secondBlockSpeedCallOffset) return 0x7000;
    if (address == progress + abi::AutoTool_harvestCallOffset) return 0x8000;
    if (address == progress + abi::AutoTool_stackSpeedCallOffset) return 0x9000;
    throw std::logic_error("Unexpected mining helper call");
}
}

int main() {
    try {
        Signatures signatures({});
        InventoryReader reader;
        check(!reader.ready(), "Uninstalled inventory reader");
        relationships = false;
        rejects([&] { reader.install(signatures); }, "game_signature");
        relationships = true;
        reader.install(signatures);
        check(!reader.inspectionReady(), "Inspection ABI installs independently");
        for (size_t index = 0; index < tagTables.size(); ++index) tagTables[index] = 0x10000 + index * 0x100;
        reader.installInspection(signatures);
        miningRelationships = false;
        rejects([&] { reader.installMining(signatures); }, "game_signature");
        check(!reader.miningReady(), "Changed native mining formula is rejected during preparation");
        miningRelationships = true;
        reader.installMining(signatures);
        const auto initialResolutions = resolutions;
        reader.install(signatures);
        reader.installInspection(signatures);
        check(reader.inspectionReady(), "Inspection ABI installed once");
        put(itemStorage.data(), 0, itemTable.data());
        itemTable[abi::Trajectory_maximumUseSlot] = reinterpret_cast<uintptr_t>(getDuration);
        itemTable[abi::Item_hasGlintVirtualSlot] = 0x4000;
        itemTable[abi::Item_baseRarityVirtualSlot] = reinterpret_cast<uintptr_t>(getBaseRarity);
        itemTable[abi::Item_effectiveRarityVirtualSlot] = reinterpret_cast<uintptr_t>(getEffectiveRarity);
        check(reader.ready() && resolutions == initialResolutions, "ABI installed once");
        Container backpack, armor, hands;
        std::array<uintptr_t, 9> table{};
        table[8] = reinterpret_cast<uintptr_t>(getNativeSlot);
        NativeContainer nativeBackpack{table.data(), &backpack}, nativeArmor{table.data(), &armor}, nativeHands{table.data(), &hands};
        put(inventory.data(), abi::InventoryRead_containerOffset, &nativeBackpack);
        Player player;
        auto capture = [&] { return reader.capture(player.actor.data()); };
        auto result = capture();
        check(member(result.get(), "selectedSlot")->valueint == 2 && cJSON_GetArraySize(member(result.get(), "items")) == 0, "Empty inventory");
        check(!member(result.get(), "armor") && !member(result.get(), "offhand"), "Unavailable equipment omitted");
        constexpr InventoryTransactions::Position hotbar{InventoryTransactions::Position::playerInventory, 2};
        check(reader.transactionSlot(player.actor.data(), hotbar) == InventoryTransactions::Slot{hotbar, 0, 0},
            "An empty slot has an exact empty transaction readback");
        result = reader.previewShulker(player.actor.data(), -1);
        check(cJSON_IsTrue(member(result.get(), "ok")) && cJSON_IsFalse(member(result.get(), "isShulkerBox")) &&
            stringField(result.get(), "source") == "held" && member(result.get(), "selectedSlot")->valueint == 2 &&
            stringField(member(result.get(), "outer"), "id").empty() && cJSON_GetArraySize(member(result.get(), "items")) == 0,
            "Empty hand has an empty shulker preview");
        result = InventoryReader::previewError("feature_disabled");
        check(cJSON_IsFalse(member(result.get(), "ok")) && stringField(result.get(), "error") == "feature_disabled" &&
            stringField(result.get(), "source") == "auto" && member(result.get(), "selectedSlot")->valueint == -1,
            "Disabled preview retains response schema");
        result = reader.equipment(player.actor.data(), 3);
        check(stringField(result.get(), "error") == "equipment_unavailable", "Absent equipment component reports unavailable");
        stone.holder = &nativeItem;
        stone.name = "minecraft:stone";
        setText(stone.identifier.data() + 8, stone.name);
        backpack.items[2] = &stone;
        result = capture();
        const auto* item = cJSON_GetArrayItem(member(result.get(), "items"), 0);
        check(stringField(item, "id") == stone.name && member(item, "slot")->valueint == 2, "Short engine identifier and occupied slot");
        check(member(item, "count")->valueint == 64 && member(item, "aux")->valueint == 2 && member(item, "numericId")->valueint == 5 &&
            member(item, "networkId")->valueint == -7, "Stock item metadata");
        check(packets == 0 && streams == 0 && releases == std::vector<char>{'s','p'}, "Native owners released in reverse order");
        check(!reader.transactionSlot(player.actor.data(), hotbar), "Predicted stack IDs are not server readback");
        stone.network = 17;
        check(reader.transactionSlot(player.actor.data(), hotbar) == InventoryTransactions::Slot{hotbar, 17, 64},
            "Readback retains the authoritative native stack ID and count");
        const ToolInventory tools = reader.tools(player.actor.data(), &player, true);
        check(tools.selected == 2 && tools.slots[2].identifier == stone.name && tools.slots[2].progress == 0.25f &&
            tools.slots[2].stackId == 17 && tools.slots[2].count == 64 && tools.slots[2].remainingDurability == 0,
            "Native tool inventory preserves formula progress and exact source identity");
        miningEfficiency = -1;
        check(reader.tools(player.actor.data(), &player, false).slots[2].progress == 0,
            "Unsupported enchantment input is excluded from mining candidates");
        miningEfficiency = 2;
        const farming::Inventory identity = reader.automationInventory(player.actor.data(), InventoryReader::AutomationFields::Identity);
        check(identity.selected == 2 && identity.slots[2].identifier == stone.name && identity.slots[2].networkId == 17 &&
            identity.slots[2].count == 64 && farmingEnchantmentReads == 0,
            "Breeding inventory reuses the native identity without reading farming enchantments");
        const farming::Inventory farm = reader.automationInventory(player.actor.data(), InventoryReader::AutomationFields::Farming);
        check(farm.slots[2].fortune == 3 && farm.slots[2].silkTouch == 0 && farm.slots[2].remaining == 0 && farmingEnchantmentReads == 2,
            "Farming inventory preserves stock Fortune, Silk Touch and durability fields");
        constexpr InventoryTransactions::Position sourcePosition{0, 12};
        constexpr InventoryTransactions::Position destinationPosition{0, 1};
        InventoryTransactions::Transfer transfer{InventoryTransactions::Transfer::Kind::WholeMove,
            {sourcePosition, 17, 64}, {destinationPosition, 0, 0}, 64};
        backpack.items[12] = &stone;
        check(reader.transferError(player.actor.data(), transfer).empty(), "Whole move admits the exact live pre-image");
        selectedState = uint64_t{1} << 32;
        check(reader.transferError(player.actor.data(), transfer) == "destination_selected",
            "Whole move rejects a destination selected after snapshot");
        transfer.kind = InventoryTransactions::Transfer::Kind::Refill;
        check(reader.transferError(player.actor.data(), transfer).empty(), "Refill requires the consumed selected slot");
        selectedState = uint64_t{2} << 32;
        check(reader.transferError(player.actor.data(), transfer) == "selection_changed", "Refill yields to a new user selection");
        transfer.kind = InventoryTransactions::Transfer::Kind::Move;
        stone.network = 18;
        check(reader.transferError(player.actor.data(), transfer) == "source_changed", "Replaced server stack cannot be submitted");
        stone.network = 17;
        Stack other = stone;
        other.network = 19;
        other.count = 8;
        backpack.items[1] = &other;
        check(reader.transferError(player.actor.data(), transfer) == "destination_changed", "Occupied destination preserves refusal code");
        transfer.destination = {destinationPosition, 19, 8};
        transfer.quantity = 8;
        check(reader.transferError(player.actor.data(), transfer).empty(), "Compatible partial merge uses native stack semantics");
        HotbarRefill::Snapshot refillSnapshot = reader.refillSnapshot(player.actor.data());
        check(refillSnapshot.selected == 2 && refillSnapshot.slots[1].count == 8 &&
            refillSnapshot.slots[12].networkId == 17 && refillSnapshot.slots[12].runtimeId == 5 &&
            refillSnapshot.slots[12].aux == 2 && !refillSnapshot.slots[12].identity.empty() &&
            refillSnapshot.slots[1].identity == refillSnapshot.slots[12].identity,
            "Refill identity retains the serialized item and excludes count and network ID");
        other.extra.push_back('x');
        refillSnapshot = reader.refillSnapshot(player.actor.data());
        check(refillSnapshot.slots[1].identity != refillSnapshot.slots[12].identity,
            "Refill identity preserves exact ItemExtra bytes");
        other.extra.pop_back();
        other.name = "minecraft:dirt";
        check(reader.transferError(player.actor.data(), transfer) == "incompatible_stacks", "Merge rejects native incompatibility");
        other.name = stone.name;
        other.stackMaximum = 15;
        check(reader.transferError(player.actor.data(), transfer) == "destination_full", "Merge rejects excess capacity without clamping");
        other.stackMaximum = 0;
        check(reader.transferError(player.actor.data(), transfer) == "stack_limit_unavailable", "Missing native capacity is explicit");
        transfer.kind = InventoryTransactions::Transfer::Kind::Swap;
        transfer.quantity = 0;
        check(reader.transferError(player.actor.data(), transfer).empty(), "Swap does not apply merge capacity");
        backpack.items[1] = &empty;
        backpack.items[12] = &empty;
        stone.network = -7;
        helmet.holder = &nativeItem;
        helmet.name = "minecraft:netherite_helmet";
        helmet.maximum = 407;
        helmet.damage = 12;
        helmet.hasNetwork = false;
        setText(helmet.identifier.data() + 8, helmet.name);
        player.sparse[7] = 0;
        player.equipment = {&nativeHands, &nativeArmor};
        armor.items[0] = &helmet;
        hands.items[1] = &stone;
        result = capture();
        const auto* worn = cJSON_GetArrayItem(member(result.get(), "armor"), 0);
        check(cJSON_GetArraySize(member(result.get(), "armor")) == 4 && stringField(worn, "id") == helmet.name, "Long identifier and four armor slots");
        check(member(worn, "maxDamage")->valueint == 407 && member(worn, "damage")->valueint == 12 &&
            !member(worn, "networkId") && !member(worn, "slot"), "Equipment metadata and optional network ID");
        check(cJSON_IsNull(cJSON_GetArrayItem(member(result.get(), "armor"), 1)) && stringField(member(result.get(), "offhand"), "id") == stone.name,
            "Empty armor and offhand item");
        slotReads = 0;
        currentInventory = nullptr;
        result = reader.equipment(player.actor.data(), 1);
        check(slotReads == 4 && !member(result.get(), "offhand") && !member(result.get(), "error"), "Armor query reads four equipment slots independently of backpack");
        slotReads = 0;
        result = reader.equipment(player.actor.data(), 2);
        check(slotReads == 1 && !member(result.get(), "armor") && stringField(member(result.get(), "offhand"), "id") == stone.name,
            "Offhand query reads one equipment slot");
        currentInventory = inventory.data();
        player.equipment[1] = nullptr;
        result = reader.equipment(player.actor.data(), 1);
        check(stringField(result.get(), "error") == "equipment_unavailable", "Requested armor container unavailable");
        result = reader.equipment(player.actor.data(), 3);
        check(!member(result.get(), "armor") && member(result.get(), "offhand") && !member(result.get(), "error"), "All query preserves available offhand group");
        player.equipment[1] = &nativeArmor;

        slotReads = 0;
        result = reader.inspectEquipment(player.actor.data(), 1, 0);
        auto* inspected = member(result.get(), "item");
        check(slotReads == 1 && stringField(result.get(), "region") == "armor" && member(result.get(), "slot")->valueint == 0,
            "Inspection borrows only the requested armor slot");
        check(cJSON_IsNull(member(inspected, "customName")) && !cJSON_IsTrue(member(member(inspected, "enchantments"), "hasEnchantmentData")) &&
            cJSON_GetArraySize(member(member(inspected, "enchantments"), "entries")) == 0, "Absent NBT has no custom name or enchantments");
        check(member(member(inspected, "useProperties"), "maxUseTicks")->valueint == 0 &&
            member(member(inspected, "rarity"), "tint")->valueint == 0xffffff && !cJSON_IsTrue(member(inspected, "hasGlint")),
            "Stock use, glint and rarity metadata");
        Tags tags;
        const std::string customName = "A custom equipment name longer than the engine inline string";
        auto* first = tags.compound({{"id", tags.shortTag(15)}, {"lvl", tags.shortTag(3)}});
        auto* duplicate = tags.compound({{"id", tags.shortTag(15)}, {"lvl", tags.shortTag(9)}});
        auto* fortune = tags.compound({{"id", tags.shortTag(18)}, {"lvl", tags.shortTag(2)}});
        auto* enchantList = tags.list({first, duplicate, fortune});
        helmet.tag = tags.compound({{"display", tags.compound({{"Name", tags.text(customName)}})}, {"ench", enchantList}});
        enchanted = glint = true;
        animation = 3;
        duration = 72000;
        rarityBase = 1;
        rarityEffective = 2;
        result = reader.inspectEquipment(player.actor.data(), 1, 0);
        inspected = member(result.get(), "item");
        const auto* enchantments = member(inspected, "enchantments");
        check(stringField(inspected, "customName") == customName && cJSON_IsTrue(member(enchantments, "hasEnchantmentData")),
            "Direct tag view projects custom name and enchantment presence");
        check(cJSON_GetArraySize(member(enchantments, "entries")) == 3 && member(member(enchantments, "levels"), "efficiency")->valueint == 3 &&
            member(member(enchantments, "levels"), "fortune")->valueint == 2, "Enchantment order and first duplicate match stock semantics");
        check(member(member(inspected, "useProperties"), "animation")->valueint == 3 &&
            member(member(inspected, "useProperties"), "maxUseTicks")->valueint == 72000 && cJSON_IsTrue(member(inspected, "hasGlint")) &&
            member(member(inspected, "rarity"), "effective")->valueint == 2 && member(member(inspected, "rarity"), "tint")->valueint == 0x55ffff,
            "Native getters retain use, enchanted glint and effective rarity");
        constexpr int64_t mapId = 9007199254741011LL;
        void* mapTag = tags.tag(4);
        put(mapTag, abi::NativeTag_payload, mapId);
        stone.tag = tags.compound({{"map_uuid", mapTag}});
        check(!reader.heldMap(player.actor.data()), "Only map items provide clues");
        stone.name = "minecraft:filled_map";
        setText(stone.identifier.data() + 8, stone.name);
        const std::optional<infinite::atlas::HeldMap> held = reader.heldMap(player.actor.data());
        check(held && held->slot == 2 && held->id == mapId, "Preserve the full signed map UUID");
        check(held->item == 5 && held->stack == -7, "Map hold uses the same item and stack identities as inventory");
        stone.name = "minecraft:stone";
        setText(stone.identifier.data() + 8, stone.name);
        stone.tag = helmet.tag;
        durabilityReads = 0;
        for (const auto* name : {"requestInventoryEnchantments", "requestInventoryRarity",
                "requestInventoryCustomName", "requestInventoryUseProperties"}) {
            getterCalls.fill(0);
            slotReads = 0;
            releases.clear();
            result = reader.inspectInventory(player.actor.data(), name, 2);
            check(slotReads == 1 && packets == 0 && streams == 0 && releases == std::vector<char>{'s','p'},
                "Inventory detail borrows and serializes the requested slot once");
            check(member(result.get(), "slot")->valueint == 2 && cJSON_IsTrue(member(result.get(), "occupied")),
                "Inventory detail preserves slot and occupancy");
            const std::string operation = name;
            if (operation == "requestInventoryEnchantments") {
                check(member(result.get(), "count")->valueint == 64 && member(result.get(), "networkId")->valueint == -7 &&
                    cJSON_GetArraySize(member(result.get(), "entries")) == 3 && cJSON_IsTrue(member(result.get(), "hasGlint")),
                    "Inventory enchantments preserve flat legacy metadata");
                check(getterCalls == std::array<unsigned,6>{1,0,0,1,0,0}, "Enchantments read only their getters");
            } else if (operation == "requestInventoryRarity") {
                check(member(member(result.get(), "rarity"), "tint")->valueint == 0x55ffff && member(result.get(), "count")->valueint == 64,
                    "Inventory rarity retains count and tint");
                check(getterCalls == std::array<unsigned,6>{0,0,0,0,1,1}, "Rarity reads only its getters");
            } else if (operation == "requestInventoryCustomName") {
                check(stringField(result.get(), "id") == stone.name && stringField(result.get(), "customName") == customName,
                    "Inventory custom name reads the borrowed tag");
                check(getterCalls == std::array<unsigned,6>{}, "Custom name avoids unrelated getters");
            } else {
                check(member(result.get(), "animation")->valueint == 3 && member(result.get(), "maxUseTicks")->valueint == 72000,
                    "Inventory use properties preserve flat legacy fields");
                check(getterCalls == std::array<unsigned,6>{0,1,1,0,0,0}, "Use properties read only their getters");
            }
            getterCalls.fill(0);
            slotReads = 0;
            result = reader.inspectInventory(player.actor.data(), name, 35);
            check(slotReads == 1 && cJSON_IsFalse(member(result.get(), "occupied")) && getterCalls == std::array<unsigned,6>{},
                "Empty inventory detail avoids native getters");
            if (operation == "requestInventoryEnchantments")
                check(member(result.get(), "count")->valueint == 0 && cJSON_IsNull(member(result.get(), "levels")) &&
                    cJSON_IsNull(member(result.get(), "hasEnchantmentData")), "Empty enchantment fields remain unknown");
            else if (operation == "requestInventoryRarity")
                check(cJSON_IsNull(member(result.get(), "rarity")), "Empty rarity");
            else if (operation == "requestInventoryCustomName")
                check(cJSON_IsNull(member(result.get(), "customName")) && cJSON_IsNull(member(result.get(), "id")), "Empty name");
            else check(cJSON_IsNull(member(result.get(), "animation")) && cJSON_IsNull(member(result.get(), "maxUseTicks")), "Empty use properties");
        }
        stone.tag = nullptr;
        slotReads = limitCalls = compareCalls = 0;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryStackInfo", 2);
        const auto* firstSlot = member(result.get(), "first");
        check(slotReads == 1 && limitCalls == 1 && compareCalls == 0 && member(firstSlot, "maxStackSize")->valueint == 64 &&
            cJSON_IsNull(member(result.get(), "second")) && cJSON_IsNull(member(result.get(), "canStack")), "Single-slot stack inspection");
        backpack.items[3] = &helmet;
        slotReads = limitCalls = compareCalls = 0;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryStackInfo", 2, 3);
        check(slotReads == 2 && limitCalls == 2 && compareCalls == 1 && compareFirst == &helmet && compareSecond == &stone &&
            cJSON_IsFalse(member(result.get(), "canStack")), "Stack comparison keeps native destination-first order");
        compareCalls = 0;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryStackInfo", 2, 35);
        check(compareCalls == 0 && cJSON_IsFalse(member(member(result.get(), "second"), "occupied")) &&
            !member(member(result.get(), "second"), "maxStackSize"), "Empty second stack avoids limit and comparison getters");
        stone.stackMaximum = 0;
        rejects([&] { reader.inspectInventory(player.actor.data(), "requestInventoryStackInfo", 2); }, "stack_limit_unavailable");
        stone.stackMaximum = 64;
        backpack.items[3] = &empty;

        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockMapping", 35);
        check(stringField(result.get(), "state") == "empty" && cJSON_IsNull(member(result.get(), "itemId")) &&
            cJSON_IsNull(member(result.get(), "blockRuntimeId")), "Empty block mapping");
        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockMapping", 2);
        check(stringField(result.get(), "state") == "none" && member(result.get(), "blockRuntimeId")->valueint == 0 &&
            cJSON_IsNull(member(result.get(), "block")), "Item without a block mapping");
        std::array<unsigned char, 0x200> block{}, legacy{};
        const std::string blockName = "stone";
        put(block.data(), abi::PlayerEnvironment_blockLegacy, legacy.data());
        put(block.data(), abi::InventoryInspection_blockRuntimeId, int32_t{913});
        setText(legacy.data() + abi::PlayerEnvironment_blockName, blockName);
        put(legacy.data(), abi::PlayerEnvironment_blockId, uint16_t{300});
        stone.block = block.data();
        slotReads = 0;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockMapping", 2);
        check(slotReads == 1 && stringField(result.get(), "state") == "block" && member(result.get(), "blockRuntimeId")->valueint == 913 &&
            stringField(member(result.get(), "block"), "id") == "minecraft:stone" &&
            member(member(result.get(), "block"), "legacyId")->valueint == -45, "Borrowed block mapping preserves legacy ID encoding");
        stone.block = nullptr;

        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockRestrictions", 2);
        check(cJSON_GetArraySize(member(result.get(), "canPlaceOn")) == 0 && cJSON_GetArraySize(member(result.get(), "canDestroy")) == 0,
            "Known unrestricted stack has empty restriction arrays");
        const auto appendLittle = [](std::string& bytes, uint32_t value, unsigned width) {
            for (unsigned index = 0; index < width; ++index) bytes.push_back(static_cast<char>(value >> (index * 8)));
        };
        const auto appendText = [&](std::string& bytes, const std::string& value) {
            appendLittle(bytes, value.size(), 2);
            bytes.append(value);
        };
        stone.extra = std::string{char(0xff),char(0xff),1,10,0,0,1,1,0,'x',42,0}; // Root {x:byte(42)}.
        appendLittle(stone.extra, 1, 4);
        appendText(stone.extra, "minecraft:stone");
        appendLittle(stone.extra, 1, 4);
        appendText(stone.extra, "minecraft:dirt");
        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockRestrictions", 2);
        check(std::string(cJSON_GetArrayItem(member(result.get(), "canPlaceOn"), 0)->valuestring) == "minecraft:stone" &&
            std::string(cJSON_GetArrayItem(member(result.get(), "canDestroy"), 0)->valuestring) == "minecraft:dirt",
            "Restriction projection skips named NBT and reads both wire lists");
        const auto validExtra = stone.extra;
        for (size_t length = 0; length < validExtra.size(); ++length) {
            stone.extra = validExtra.substr(0, length);
            rejects([&] { reader.inspectInventory(player.actor.data(), "requestInventoryBlockRestrictions", 2); }, "inventory_wire");
        }
        for (const char invalid : {'\0', '\n', '\x7f', '\xff'}) {
            stone.extra = validExtra;
            stone.extra.back() = invalid;
            rejects([&] { reader.inspectInventory(player.actor.data(), "requestInventoryBlockRestrictions", 2); }, "inventory_wire");
        }
        check(durabilityReads == 0, "Inventory details skip durability getters");
        stone.extra = std::string(10, '\0');
        result = reader.inspectInventory(player.actor.data(), "requestInventoryBlockRestrictions", 35);
        check(cJSON_IsNull(member(result.get(), "canPlaceOn")) && cJSON_IsNull(member(result.get(), "canDestroy")), "Empty restrictions remain unknown");

        result = reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 2);
        check(cJSON_IsFalse(member(result.get(), "isShulkerBox")) && cJSON_IsNull(member(result.get(), "items")) &&
            stringField(member(result.get(), "outer"), "id") == stone.name, "Non-shulker stack preserves outer item");
        result = reader.previewShulker(player.actor.data(), 35);
        check(cJSON_IsFalse(member(result.get(), "isShulkerBox")) && member(result.get(), "selectedSlot")->valueint == 35 &&
            stringField(result.get(), "source") == "selected_inventory" && stringField(member(result.get(), "outer"), "id").empty(),
            "An empty click takes precedence over an ordinary hand");
        stone.name = "minecraft:blue_shulker_box";
        setText(stone.identifier.data() + 8, stone.name);
        result = reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 2);
        check(cJSON_IsTrue(member(result.get(), "isShulkerBox")) && cJSON_GetArraySize(member(result.get(), "items")) == 0,
            "Absent Items tag is an empty shulker");
        auto* shulkerA = tags.compound({{"Count", tags.shortTag(4)}, {"Damage", tags.shortTag(2)},
            {"Name", tags.text("minecraft:stone")}, {"Slot", tags.shortTag(26)}});
        auto* shulkerB = tags.compound({{"COUNT", tags.shortTag(1)}, {"Name", tags.text("")},
            {"SLOT", tags.shortTag(0)}, {"id", tags.shortTag(7)}});
        stone.tag = tags.compound({{"items", tags.list({shulkerA, shulkerB})}});
        result = reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 2);
        const auto* contents = member(result.get(), "items");
        check(cJSON_GetArraySize(contents) == 2 && member(cJSON_GetArrayItem(contents, 0), "slot")->valueint == 0 &&
            stringField(cJSON_GetArrayItem(contents, 0), "id") == "7" && member(cJSON_GetArrayItem(contents, 1), "aux")->valueint == 2,
            "Native shulker entries preserve aliases, case, integer IDs and sorted slots");
        result = reader.previewShulker(player.actor.data(), -1);
        check(cJSON_IsTrue(member(result.get(), "isShulkerBox")) && stringField(result.get(), "selectionMethod") == "native_held" &&
            stringField(member(result.get(), "outer"), "id") == stone.name && cJSON_GetArraySize(member(result.get(), "items")) == 2,
            "Hand preview reads the same native Items list");
        backpack.items[35] = &helmet;
        result = reader.previewShulker(player.actor.data(), 35);
        check(stringField(result.get(), "source") == "held" && member(result.get(), "selectedSlot")->valueint == 2,
            "Held box takes precedence over an ordinary click");
        backpack.items[35] = &stone;
        slotReads = 0;
        result = reader.previewShulker(player.actor.data(), 35);
        check(slotReads == 1 && member(result.get(), "selectedSlot")->valueint == 35 &&
            stringField(result.get(), "selectionMethod") == "native_slot_button_live" &&
            member(cJSON_GetArrayItem(member(result.get(), "items"), 1), "slot")->valueint == 26,
            "Clicked box takes precedence over a held box and reads one physical slot");
        backpack.items[35] = &empty;
        stone.tag = tags.compound({{"Items", tags.list({shulkerA, shulkerA})}});
        rejects([&] { reader.previewShulker(player.actor.data(), -1); }, "invalid_native_user_data");
        rejects([&] { reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 2); }, "invalid_native_user_data");
        stone.tag = tags.compound({{"Items", tags.list({shulkerA})}, {"items", tags.list({shulkerB})}});
        rejects([&] { reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 2); }, "ambiguous_native_items");
        rejects([&] { reader.previewShulker(player.actor.data(), 2); }, "ambiguous_native_items");
        stone.tag = nullptr;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryShulkerContents", 35);
        check(cJSON_IsNull(member(result.get(), "outer")) && cJSON_IsNull(member(result.get(), "items")), "Empty shulker query");
        stone.name = "minecraft:crossbow";
        setText(stone.identifier.data() + 8, stone.name);
        chargeCalls = 0;
        stone.charged = true;
        result = reader.inspectInventory(player.actor.data(), "requestInventoryCrossbowCharge", 2);
        check(chargeCalls == 1 && stringField(result.get(), "state") == "crossbow" && cJSON_IsTrue(member(result.get(), "charged")),
            "Crossbow charge calls the getter once");
        stone.name = "minecraft:stone";
        setText(stone.identifier.data() + 8, stone.name);
        result = reader.inspectInventory(player.actor.data(), "requestInventoryCrossbowCharge", 2);
        check(chargeCalls == 1 && stringField(result.get(), "state") == "other_item" && cJSON_IsNull(member(result.get(), "charged")),
            "Non-crossbow has unknown charge without a getter call");
        result = reader.inspectInventory(player.actor.data(), "requestInventoryCrossbowCharge", 35);
        check(chargeCalls == 1 && stringField(result.get(), "state") == "empty" && cJSON_IsNull(member(result.get(), "charged")), "Empty crossbow query");
        put(field<void*>(fortune, abi::NativeTag_compoundRoot), abi::NativeTag_nodeValue + abi::NativeTag_payload, int16_t{42});
        result = reader.inspectEquipment(player.actor.data(), 1, 0);
        check(cJSON_IsNull(member(member(member(result.get(), "item"), "enchantments"), "levels")), "Unknown enchantment keeps entries and reports unavailable levels");
        itemTable[abi::Trajectory_maximumUseSlot] = 0;
        itemTable[abi::Item_hasGlintVirtualSlot] = 0;
        itemTable[abi::Item_baseRarityVirtualSlot] = 0;
        result = reader.inspectEquipment(player.actor.data(), 1, 0);
        inspected = member(result.get(), "item");
        check(cJSON_IsNull(member(member(inspected, "useProperties"), "maxUseTicks")) && cJSON_IsNull(member(inspected, "hasGlint")) &&
            cJSON_IsNull(member(inspected, "rarity")), "Unrecognized subclass contracts leave optional details unavailable");
        itemTable[abi::Trajectory_maximumUseSlot] = reinterpret_cast<uintptr_t>(getDuration);
        itemTable[abi::Item_hasGlintVirtualSlot] = 0x5000;
        itemTable[abi::Item_baseRarityVirtualSlot] = reinterpret_cast<uintptr_t>(getBaseRarity);
        duration = 72001;
        rarityEffective = 4;
        result = reader.inspectEquipment(player.actor.data(), 1, 0);
        inspected = member(result.get(), "item");
        check(cJSON_IsNull(member(member(inspected, "useProperties"), "maxUseTicks")) && cJSON_IsNull(member(inspected, "rarity")) &&
            cJSON_IsTrue(member(inspected, "hasGlint")), "Optional metadata respects getter domains and component glint");
        helmet.tag = nullptr;
        enchanted = glint = false;
        slotReads = 0;
        result = reader.inspectEquipment(player.actor.data(), 1, 3);
        check(slotReads == 1 && cJSON_IsNull(member(result.get(), "item")), "Empty requested armor slot");
        result = reader.inspectEquipment(player.actor.data(), 2, 1);
        check(stringField(result.get(), "region") == "offhand" && stringField(member(result.get(), "item"), "id") == stone.name,
            "Offhand inspection preserves region and native slot");
        player.equipment[0] = nullptr;
        result = reader.inspectEquipment(player.actor.data(), 2, 1);
        check(stringField(result.get(), "error") == "equipment_inspection_unavailable", "Unavailable requested inspection container");
        player.equipment[0] = &nativeHands;
        hands.items[1] = &empty;
        helmet.damage = 408;
        result = capture();
        check(cJSON_IsNull(member(result.get(), "offhand")) && !member(cJSON_GetArrayItem(member(result.get(), "armor"), 0), "damage"), "Known empty offhand and invalid durability omitted");
        player.sparse[7] = UINT32_MAX;

        overrideWire = true;
        const auto valid = wire(stone, 2);
        for (size_t size = 0; size < valid.size(); ++size) {
            customWire = valid.substr(0, size);
            rejects(capture, "inventory_wire");
        }
        customWire = std::string(5, static_cast<char>(0xff));
        rejects(capture, "inventory_wire");
        customWire = valid + 'x';
        rejects(capture, "inventory_wire");
        customWire = valid;
        customWire[1] = 3;
        rejects(capture, "inventory_wire");
        customWire = valid;
        customWire[3] = 2;
        rejects(capture, "inventory_wire");
        // A short stock body exercises libc++'s inline string representation.
        customWire = std::string{0,2,0,0,0,10,1,0,0,0,0,0};
        result = capture();
        check(member(cJSON_GetArrayItem(member(result.get(), "items"), 0), "count")->valueint == 1, "Inline serializer string");
        // 3.10.5 emits two presence flags (containerName + storage item) before the slot item.
        customWire = std::string{0,2,1,0,0,1,0,10,2,0,0,0,0,0};
        result = capture();
        check(member(cJSON_GetArrayItem(member(result.get(), "items"), 0), "count")->valueint == 2, "3.10.5 optional presence-flag slot wire");
        customWire = std::string{0,2,0,0,10,3,0,0,0,0,0};
        result = capture();
        check(member(cJSON_GetArrayItem(member(result.get(), "items"), 0), "count")->valueint == 3, "3.10.5 absent optional slot wire");
        overrideWire = false;
        stone.count = 0;
        rejects(capture, "inventory_wire");
        stone.count = 256;
        rejects(capture, "inventory_wire");
        stone.count = 64;
        stone.aux = 65536;
        rejects(capture, "inventory_wire");
        stone.aux = 2;
        failStream = true;
        releases.clear();
        rejects(capture, "fixture");
        check(releases == std::vector<char>{'p'}, "Constructor failure releases packet only");
        failStream = false;
        failWrite = true;
        rejects(capture, "fixture");
        failWrite = false;
        currentInventory = nullptr;
        rejects(capture, "inventory_unavailable");
        currentInventory = inventory.data();
        put(inventory.data(), abi::InventoryRead_unavailableOffset, uint8_t{1});
        rejects(capture, "inventory_unavailable");
        put(inventory.data(), abi::InventoryRead_unavailableOffset, uint8_t{0});
        selectedState = uint64_t{9} << 32;
        rejects(capture, "inventory_unavailable");
        check(resolutions == initialResolutions, "Sampling reuses installed ABI");
        std::cout << "PASS " << checks << " inventory reader checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
