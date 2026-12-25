#include "game/BlockEntities.cpp"
#include <bit>
#include <iostream>
#include <vector>

using namespace infinite;
using namespace infinite::game;

namespace {
unsigned checks = 0, constructions = 0, destructions = 0, saves = 0, resolutions = 0;
bool saved = true, actorAvailable = true, validRelationship = true, intPortal = true;
std::array<uintptr_t, 12> tagTables{};
std::array<std::array<uintptr_t, 4>, 33> actorTables{};
std::array<uintptr_t, 4> chestTable{};
std::array<unsigned char, 0x300> actor{};

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
template<class T> void put(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void engineText(void* target, std::string_view text) {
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

struct Tree {
    using Storage = std::array<uintptr_t, 16>;
    std::vector<std::unique_ptr<Storage>> allocations;
    void* root = nullptr;
    void* allocate() {
        allocations.push_back(std::make_unique<Storage>());
        return allocations.back()->data();
    }
    void tag(void* destination, const cJSON* input, std::string_view key = {}) {
        if (cJSON_IsObject(input)) {
            put(destination, 0, tagTables[10]);
            std::vector<const cJSON*> entries;
            for (auto* entry = input->child; entry; entry = entry->next) entries.push_back(entry);
            std::sort(entries.begin(), entries.end(), [](auto* a, auto* b) {
                return std::string_view(a->string) < b->string;
            });
            const auto node = [&](auto&& self, size_t begin, size_t end) -> void* {
                if (begin == end) return nullptr;
                const auto middle = begin + (end - begin) / 2;
                void* value = allocate();
                put(value, abi::NativeTag_nodeLeft, self(self, begin, middle));
                put(value, abi::NativeTag_nodeRight, self(self, middle + 1, end));
                engineText(static_cast<unsigned char*>(value) + abi::NativeTag_nodeKey, entries[middle]->string);
                tag(static_cast<unsigned char*>(value) + abi::NativeTag_nodeValue, entries[middle], entries[middle]->string);
                return value;
            };
            put(destination, abi::NativeTag_compoundRoot, node(node, 0, entries.size()));
            put(destination, abi::NativeTag_compoundSize, entries.size());
        } else if (cJSON_IsArray(input)) {
            const bool integers = intPortal && key == "ExitPortal";
            put(destination, 0, tagTables[integers ? 11 : 9]);
            auto* data = static_cast<unsigned char*>(allocate());
            const size_t count = cJSON_GetArraySize(input), stride = integers ? 4 : 8;
            check(count <= 16, "Fixture vector fits its allocation");
            for (size_t index = 0; index < count; ++index) {
                auto* entry = cJSON_GetArrayItem(input, index);
                if (integers) put(data, index * stride, int32_t(entry->valuedouble));
                else {
                    auto* value = allocate();
                    tag(value, entry);
                    put(data, index * stride, value);
                }
            }
            put(destination, abi::NativeTag_vectorBegin, data);
            put(destination, abi::NativeTag_vectorEnd, data + count * stride);
        } else if (cJSON_IsString(input)) {
            put(destination, 0, tagTables[8]);
            engineText(static_cast<unsigned char*>(destination) + abi::NativeTag_payload, input->valuestring);
        } else if (cJSON_IsNumber(input) || cJSON_IsBool(input)) {
            const double number = cJSON_IsBool(input) ? double(cJSON_IsTrue(input)) : input->valuedouble;
            if (std::trunc(number) != number) {
                put(destination, 0, tagTables[6]);
                put(destination, abi::NativeTag_payload, number);
            } else if (number >= INT32_MIN && number <= INT32_MAX) {
                put(destination, 0, tagTables[3]);
                put(destination, abi::NativeTag_payload, int32_t(number));
            } else {
                put(destination, 0, tagTables[4]);
                put(destination, abi::NativeTag_payload, int64_t(number));
            }
        } else put(destination, 0, tagTables[0]);
    }
    explicit Tree(const cJSON* input) { root = allocate(); tag(root, input); }
};
Tree* currentTree = nullptr;

const void* lookup(void*, const void*) { return actorAvailable ? actor.data() : nullptr; }
void construct(void* tag) { ++constructions; put(tag, 0, tagTables[10]); }
void destroy(void*) { ++destructions; }
bool save(const void*, void* tag, const uint8_t* context) {
    check(*context == 1, "Save uses the owned context");
    ++saves;
    std::memcpy(tag, currentTree->root, abi::BlockEntity_tagBytes);
    return saved;
}

Json capture(BlockEntities& entities, Type type, const char* input, const char* id = nullptr, bool preserveNbt = false) {
    const auto data = parse(input);
    Tree tree(data.get());
    currentTree = &tree;
    put(actor.data(), 0, reinterpret_cast<uintptr_t>(actorTables[type].data()));
    auto cell = object();
    const auto alias = std::find_if(std::begin(aliases), std::end(aliases), [type](const auto& alias) {
        return alias.type == type;
    });
    const auto identifier = id ? std::string(id) : "minecraft:" + std::string(alias->id);
    setString(cell.get(), "id", identifier);
    entities.append(cell.get(), nullptr, 2, 64, -3, preserveNbt);
    return cell;
}
void fields(BlockEntities& entities, Type type, const char* input, const char* expected, const char* id = nullptr) {
    auto cell = capture(entities, type, input, id);
    const auto match = parse(expected);
    check(cJSON_Compare(cJSON_GetObjectItemCaseSensitive(cell.get(), "blockEntity"), match.get(), true),
        "Projected block entity fields match the JS contract");
}
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    ++resolutions;
    if (name == "BlockSource_getBlockActor") return reinterpret_cast<uintptr_t>(::lookup);
    if (name == "BlockEntity_tagCtor") return reinterpret_cast<uintptr_t>(construct);
    if (name == "BlockEntity_tagDestructor") return reinterpret_cast<uintptr_t>(destroy);
    if (name == "BlockEntity_packetOwner") return 0x1000;
    if (name == "BlockEntity_saveContext") return 0x2000;
    if (name == "BlockEntity_ChestBlockActorTable") return reinterpret_cast<uintptr_t>(chestTable.data());
    for (size_t index = 0; index < tagNames.size(); ++index)
        if (name == "NativeTag_" + std::string(tagNames[index]) + "TagTable") return tagTables[index];
    for (size_t index = 0; index < typeNames.size(); ++index) {
        const auto type = std::string(typeNames[index]);
        const auto table = index >= BrewingStand ? type + "BlockActor_vtable" :
            "BlockEntity_" + type + (type.ends_with("Block") ? "ActorTable" : "BlockActorTable");
        if (name == table) return reinterpret_cast<uintptr_t>(actorTables[index].data());
        if (name == "BlockEntity_" + type + "Save") return reinterpret_cast<uintptr_t>(save);
    }
    return 0x3000;
}
uintptr_t Image::branch(uintptr_t address, bool) const {
    if (address == 0x102c) return validRelationship ? reinterpret_cast<uintptr_t>(construct) : 0;
    if (address == 0x10bc) return reinterpret_cast<uintptr_t>(destroy);
    if (address == 0x1034) return 0x2000;
    throw std::runtime_error("Unexpected branch");
}
uintptr_t Image::pageAddress(uintptr_t page, uintptr_t consumer) const {
    check(page == reinterpret_cast<uintptr_t>(construct) && consumer == page + 4, "Tag constructor owns its table");
    return tagTables[10];
}
uintptr_t Image::pointer(uintptr_t address) const { return field<uintptr_t>(reinterpret_cast<void*>(address), 0); }
}

int main() {
    try {
        for (size_t index = 0; index < tagTables.size(); ++index) tagTables[index] = 0x10000 + index * 0x100;
        for (auto& table : actorTables) table[3] = reinterpret_cast<uintptr_t>(save);
        chestTable[abi::BlockEntity_saveSlot] = reinterpret_cast<uintptr_t>(save);
        put(actor.data(), abi::BlockEntity_position, std::array<int32_t, 3>{2, 64, -3});
        Signatures signatures(Image{});
        BlockEntities entities;
        entities.install(signatures);
        check(entities.ready(), "Installation completes");
        const auto installedResolutions = resolutions;
        entities.install(signatures);
        check(installedResolutions == resolutions, "Installation reuses resolved ABI");
        fields(entities, Sign, R"({"IsWaxed":1,"TextColor":-1,"IgnoreLighting":0})",
            R"({"kind":"sign","waxed":true,"front":{"textColor":-1,"ignoreLighting":false,"hideGlowOutline":null},"back":null})", "minecraft:oak_sign");
        fields(entities, HangingSign, R"({"IsWaxed":0,"FrontText":{"SignTextColor":2,"IgnoreLighting":1,"HideGlowOutline":0},"BackText":{"TextColor":3}})",
            R"({"kind":"hangingSign","waxed":false,"front":{"textColor":2,"ignoreLighting":true,"hideGlowOutline":false},"back":{"textColor":3,"ignoreLighting":null,"hideGlowOutline":null}})", "minecraft:oak_hanging_sign");
        fields(entities, MobSpawner, R"({"EntityIdentifier":"minecraft:very_long_entity_identifier","RequiredPlayerRange":16})",
            R"({"kind":"mobSpawner","entityId":"minecraft:very_long_entity_identifier","requiredPlayerRange":16})");
        for (const auto type : {Furnace, BlastFurnace, Smoker}) {
            const std::string expected = std::string("{\"kind\":\"") + kinds[type] + "\",\"burnTicks\":20,\"burnDurationTicks\":null,\"cookTicks\":0}";
            fields(entities, type, R"({"BurnTime":20,"BurnDuration":-1,"CookTime":0})", expected.c_str());
        }
        fields(entities, Banner, R"({"Base":4,"Patterns":[{"Pattern":"bs","Color":5}]})",
            R"({"kind":"banner","baseColor":4,"patterns":[{"pattern":"bs","color":5}]})");
        fields(entities, Campfire, R"({"ItemTime1":0,"ItemTime2":5,"ItemTime3":-1})",
            R"({"kind":"campfire","cookTicks":[0,5,null,null]})");
        fields(entities, Lectern, R"({"book":{},"hasBook":1,"page":2,"totalPages":10})",
            R"({"kind":"lectern","hasBook":true,"page":2,"totalPages":10})");
        fields(entities, Jukebox, R"({"RecordItem":{}})", R"({"kind":"jukebox","hasRecord":true})");
        fields(entities, Note, R"({"note":24})", R"({"kind":"noteBlock","note":24})");
        fields(entities, Comparator, R"({"OutputSignal":16})", R"({"kind":"comparator","outputSignal":null})");
        fields(entities, Skull, R"({"SkullType":3,"Rotation":1.5,"DoingAnimation":1,"MouthTickCount":8})",
            R"({"kind":"skull","skullType":3,"rotation":1.5,"animating":true,"mouthTicks":8})");
        fields(entities, FlowerPot, R"({"PlantBlock":{"name":"minecraft:fern"}})",
            R"({"kind":"flowerPot","hasPlant":true,"plantId":"minecraft:fern"})");
        for (auto type : {ItemFrame, GlowItemFrame}) {
            const std::string expected = std::string("{\"kind\":\"") + kinds[type] + "\",\"hasItem\":true,\"rotation\":45}";
            fields(entities, type, R"({"Item":{},"ItemRotation":45})", expected.c_str());
        }
        fields(entities, DecoratedPot, R"({"sherds":["minecraft:brick","minecraft:brick","minecraft:heart_pottery_sherd","BAD"]})",
            R"({"kind":"decoratedPot","sherds":["minecraft:brick","minecraft:brick","minecraft:heart_pottery_sherd",null]})");
        fields(entities, Bed, R"({"color":15})", R"({"kind":"bed","color":15})");
        fields(entities, Bell, R"({"Ringing":1,"Ticks":12,"Direction":2})",
            R"({"kind":"bell","ringing":true,"ticks":12,"direction":2})");
        fields(entities, Beehive, R"({"ShouldSpawnBees":0,"Occupants":[{},{}]})",
            R"({"kind":"beehive","shouldSpawnBees":false,"occupantCount":2})");
        fields(entities, Conduit, R"({"Active":1,"Target":-1})", R"({"kind":"conduit","active":true,"hasTarget":false})");
        fields(entities, Cauldron, R"({"PotionId":-1,"PotionType":2,"CustomColor":-16777216})",
            R"({"kind":"cauldron","potionId":-1,"potionType":2,"customColor":-16777216})");
        fields(entities, Lodestone, R"({"trackingHandle":5})", R"({"kind":"lodestone","hasTrackingHandle":true,"trackingHandle":5})");
        fields(entities, ChiseledBookshelf, R"({"Items":[{}],"LastInteractedSlot":6})",
            R"({"kind":"chiseledBookshelf","hasBooks":true,"lastInteractedSlot":6})");
        fields(entities, Piston, R"({"Progress":0.5,"LastProgress":0.25,"State":2,"NewState":3,"Sticky":1})",
            R"({"kind":"piston","progress":0.5,"lastProgress":0.25,"state":2,"newState":3,"sticky":true})");
        fields(entities, MovingBlock, R"({"movingBlock":{"name":"minecraft:stone"},"movingBlockExtra":{"name":"minecraft:air"},"pistonPosX":2,"pistonPosY":64,"pistonPosZ":-3,"expanding":1,"movingEntity":{}})",
            R"({"kind":"movingBlock","blockId":"minecraft:stone","extraBlockId":"minecraft:air","pistonPos":{"x":2,"y":64,"z":-3},"expanding":true,"hasMovingEntity":true})");
        fields(entities, CreakingHeart, R"({"Cooldown":40,"SpawnedCreakingID":12345678901})",
            R"({"kind":"creakingHeart","cooldownTicks":40,"hasSpawnedCreaking":true})");
        for (bool integers : {true, false}) {
            intPortal = integers;
            fields(entities, EndGateway, R"({"Age":120,"ExitPortal":[2,65,-3]})",
                R"({"kind":"endGateway","ageTicks":120,"exitPortal":{"x":2,"y":65,"z":-3}})");
        }
        fields(entities, Brushable, R"({"brush_direction":4,"brush_count":5,"type":"minecraft:sand","item":{}})",
            R"({"kind":"brushable","brushDirection":4,"brushCount":5,"blockId":"minecraft:sand","hasItem":true})");
        fields(entities, EnchantingTable, R"({"rott":0.75})", R"({"kind":"enchantingTable","rotation":0.75})");
        fields(entities, CommandBlock, R"({"powered":1,"auto":0,"conditionMet":1,"LPCondionalMode":0,"LPRedstoneMode":1,"LPCommandMode":2,"SuccessCount":-1,"TickDelay":20,"TrackOutput":0,"ExecuteOnFirstTick":1,"Command":"secret"})",
            R"({"kind":"commandBlock","powered":true,"autoMode":false,"conditionMet":true,"lastPoweredConditional":false,"lastPoweredRedstone":true,"lastPoweredCommandMode":2,"successCount":-1,"tickDelay":20,"trackOutput":false,"executeOnFirstTick":true})");
        auto commandEntity = capture(entities, CommandBlock,
            R"({"Command":"say hello","LastOutput":"","LPCommandMode":2,"TickDelay":20})", nullptr, true);
        const cJSON* rawNbt = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(commandEntity.get(), "blockEntity"), "rawNbt");
        check(cJSON_IsObject(rawNbt), "Command block export stores native tag data");
        const cJSON* rawEntries = cJSON_GetObjectItemCaseSensitive(rawNbt, "value");
        check(cJSON_IsArray(rawEntries), "Compound tag stores its named entries");
        bool commandPreserved = false;
        for (const cJSON* entry = rawEntries->child; entry; entry = entry->next) {
            if (crypto::decode64(stringField(entry, "name")) != "Command") continue;
            const cJSON* tag = cJSON_GetObjectItemCaseSensitive(entry, "tag");
            commandPreserved = cJSON_GetObjectItemCaseSensitive(tag, "type")->valueint == 8 &&
                crypto::decode64(stringField(tag, "value")) == "say hello";
        }
        check(cJSON_IsObject(rawNbt) && commandPreserved, "Raw command block NBT preserves the command text");
        std::array<unsigned char, 32> byteArrayTag{};
        const std::array<uint8_t, 3> byteArrayValue{0, 1, 255};
        put(byteArrayTag.data(), 0, tagTables[7]);
        put(byteArrayTag.data(), abi::NativeTag_vectorBegin, reinterpret_cast<uintptr_t>(byteArrayValue.data()));
        put(byteArrayTag.data(), abi::NativeTag_vectorEnd,
            reinterpret_cast<uintptr_t>(byteArrayValue.data() + byteArrayValue.size()));
        const Json encodedArray = encodeNativeTag(Tag{byteArrayTag.data(), tagTables}, 0);
        check(crypto::decode64(stringField(encodedArray.get(), "value")) == std::string("\0\1\xff", 3),
            "Raw NBT byte array preserves binary bytes");
        std::array<unsigned char, 32> longTag{};
        put(longTag.data(), 0, tagTables[4]);
        put(longTag.data(), abi::NativeTag_payload, INT64_MIN);
        const Json encodedLong = encodeNativeTag(Tag{longTag.data(), tagTables}, 0);
        check(stringField(encodedLong.get(), "value") == std::to_string(INT64_MIN), "Raw NBT long preserves all signed bits");
        std::array<unsigned char, 32> floatTag{};
        const uint32_t floatBits = 0x3f800001;
        put(floatTag.data(), 0, tagTables[5]);
        put(floatTag.data(), abi::NativeTag_payload, std::bit_cast<float>(floatBits));
        const Json encodedFloat = encodeNativeTag(Tag{floatTag.data(), tagTables}, 0);
        check(stringField(encodedFloat.get(), "value") == std::to_string(floatBits), "Raw NBT float preserves its bit pattern");
        std::array<unsigned char, 32> intArrayTag{};
        const std::array<int32_t, 2> intArrayValue{INT32_MIN, INT32_MAX};
        put(intArrayTag.data(), 0, tagTables[11]);
        put(intArrayTag.data(), abi::NativeTag_vectorBegin, reinterpret_cast<uintptr_t>(intArrayValue.data()));
        put(intArrayTag.data(), abi::NativeTag_vectorEnd,
            reinterpret_cast<uintptr_t>(intArrayValue.data() + intArrayValue.size()));
        const Json encodedIntArray = encodeNativeTag(Tag{intArrayTag.data(), tagTables}, 0);
        const cJSON* intValues = cJSON_GetObjectItemCaseSensitive(encodedIntArray.get(), "value");
        check(cJSON_GetArraySize(intValues) == 2 && cJSON_GetArrayItem(intValues, 0)->valueint == INT32_MIN &&
            cJSON_GetArrayItem(intValues, 1)->valueint == INT32_MAX, "Raw NBT int array preserves signed values");
        const auto chestData = parse(R"({"Items":[{"Slot":1,"Name":"minecraft:diamond","Count":3}],"pairx":3,"pairz":-3,"pairlead":1})");
        Tree chestTree(chestData.get());
        currentTree = &chestTree;
        put(actor.data(), 0, reinterpret_cast<uintptr_t>(chestTable.data()));
        auto chestCell = object();
        setString(chestCell.get(), "id", "minecraft:chest");
        entities.append(chestCell.get(), nullptr, 2, 64, -3, true);
        const cJSON* chestRaw = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetObjectItemCaseSensitive(chestCell.get(), "blockEntity"), "rawNbt");
        check(cJSON_IsObject(chestRaw), "Chest export stores native tag data");
        const cJSON* chestEntries = cJSON_GetObjectItemCaseSensitive(chestRaw, "value");
        check(cJSON_IsArray(chestEntries), "Chest tag stores its named entries");
        bool itemsPreserved = false;
        for (const cJSON* entry = chestEntries->child; entry; entry = entry->next) {
            if (crypto::decode64(stringField(entry, "name")) != "Items") continue;
            const cJSON* list = cJSON_GetObjectItemCaseSensitive(entry, "tag");
            const cJSON* itemList = cJSON_GetObjectItemCaseSensitive(list, "value");
            const cJSON* item = cJSON_GetArrayItem(itemList, 0);
            const cJSON* itemEntries = cJSON_GetObjectItemCaseSensitive(item, "value");
            for (const cJSON* itemEntry = itemEntries->child; itemEntry; itemEntry = itemEntry->next) {
                if (crypto::decode64(stringField(itemEntry, "name")) != "Name") continue;
                const cJSON* name = cJSON_GetObjectItemCaseSensitive(itemEntry, "tag");
                itemsPreserved = crypto::decode64(stringField(name, "value")) == "minecraft:diamond";
            }
        }
        check(cJSON_IsObject(chestRaw) && itemsPreserved, "Raw chest NBT preserves container item data");
        put(actor.data(), abi::BlockEntity_brewTicks, int32_t{100});
        fields(entities, BrewingStand, "{}", R"({"kind":"brewingStand","brewTicks":100,"active":true})");
        put(actor.data(), abi::BlockEntity_beaconLevels, int32_t{4});
        put(actor.data(), abi::BlockEntity_beaconSkyClear, uint8_t{0});
        fields(entities, Beacon, "{}", R"({"kind":"beacon","levels":4,"skyClear":false,"active":false})");

        saved = false;
        fields(entities, Sign, R"({"IsWaxed":0})", R"({"kind":"sign","waxed":false,"front":null,"back":null})", "minecraft:sign");
        auto cell = capture(entities, Furnace, R"({"CookTime":1})");
        check(stringField(cell.get(), "blockEntityError") == "block_entity_unavailable", "False Save releases then reports unavailable");
        saved = true;
        actorAvailable = false;
        cell = capture(entities, Furnace, "{}");
        check(stringField(cell.get(), "blockEntityError") == "block_entity_unavailable", "Missing actor reports unavailable");
        actorAvailable = true;
        cell = capture(entities, Furnace, "{}", "minecraft:stone");
        check(stringField(cell.get(), "blockEntityError") == "block_entity_unsupported", "Unsupported block reports its contract error");
        check(constructions == destructions && saves == constructions, "Every saved tag is destroyed once");
        check(resolutions == installedResolutions, "Queries reuse the installed ABI");

        const auto data = parse(R"({"Items":[{}],"IsWaxed":1})");
        Tree tree(data.get());
        Tag root{tree.root, tagTables};
        auto omitted = root.member("Items");
        put(const_cast<void*>(omitted.value), abi::NativeTag_vectorBegin, uintptr_t{1});
        put(const_cast<void*>(omitted.value), abi::NativeTag_vectorEnd, uintptr_t{9});
        auto output = object();
        describe(output.get(), Sign, root);
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(output.get(), "waxed")), "Unused Items payload is never traversed");

        validRelationship = false;
        BlockEntities changed;
        try { changed.install(signatures); throw std::runtime_error("Changed owner was accepted"); }
        catch (const Error& error) { check(error.code == "game_signature", "ABI changes fail at installation"); }
        std::cout << "PASS " << checks << " block entity projection and ownership checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
