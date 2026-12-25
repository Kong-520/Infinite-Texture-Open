#include "game/PlayerEnvironment.h"
#include "game/ActorComponents.h"
#include <cmath>
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
unsigned checks = 0, resolutions = 0, blockReads = 0;
bool relationships = true, chunkLoaded = true, blockPresent = true;
int32_t currentDimension = 0;
struct Vec3 { float x, y, z; };
struct Shape { Vec3 lower, upper; float width, height; };
struct BlockPos { int32_t x, y, z; };
Vec3 position{-0.25f, 65.62f, -16.1f};
std::array<float, 4> rotation{12, -30, 10, -31};
int32_t health = 16, maximumHealth = 20;
bool activeItem = false;
float temperature = 0.8f;
uint32_t brightness = 0x0b0f;
bool biomeAvailable = true;
int terrainMode = 0, surfaceY = 64;
std::array<unsigned char, 48> hungerDefinition{};
void* definitionPointer = hungerDefinition.data();
std::array<uint32_t, 3> attributeKeys{1, 9, 15};
std::array<unsigned char, 3 * abi::NavigationFood_attributeValueStride> attributeValues{};
std::array<unsigned char, 0x130> source{};
std::array<unsigned char, 0x700> dimension{};
std::array<unsigned char, 0x350> level{}, levelData{};
std::array<unsigned char, 0x50> weather{};
std::array<unsigned char, 0x138> chunk{};
std::array<unsigned char, 24 * abi::Surface_sectionStride> sections{};
std::array<unsigned char, 0xe0> airBlock{};
std::array<unsigned char, 0x350> airLegacy{};
std::array<uintptr_t, 4> uniformTable{};
std::array<uintptr_t, 2> airPalette{}, otherPalette{};
bool separateAir = false;
std::array<unsigned char, 16> control{};
std::array<unsigned char, 0xe0> block{};
std::array<unsigned char, 0x350> legacy{};
std::array<unsigned char, 48> stateNode{}, stateLeft{}, stateRight{};
std::array<uintptr_t, 53> sourceTable{};
std::array<unsigned char, 40> filter{};
void* filterPointer = filter.data();
unsigned rayCalls = 0, hitReleases = 0;
bool rayRelationships = true;
struct NativeHit {
    alignas(8) std::array<unsigned char, 0x88> bytes{};
    ~NativeHit() noexcept {}
};
NativeHit nextHit;
NativeHit aimedHit;
std::array<unsigned char, 0x300> aimedActor{};
const void* aimedEntity = aimedActor.data();
EngineString aimedNameTag{};
std::array<unsigned char, 32> selectedName{};
bool heldItem = false, canHarvest = false, juvenile = false;
const void* selectedStack(const void*) { return selectedName.data(); }
const void* rendererItem(const void* stack) { return heldItem ? stack : nullptr; }
const void* stackName(const void* stack) { return stack; }
uint32_t readItemId(const void*) { return 257; }
bool harvestCheck(const void* stack, const void* target) {
    if (stack != selectedName.data() || target != block.data()) throw std::runtime_error("Borrowed stack and target");
    return canHarvest;
}
float destroySpeed(const void*, const void*) { return 6.123456f; }
bool isBaby(const void*) { return juvenile; }
int32_t timer(const void* record) { return field<int32_t>(record, 0); }
unsigned aimReads = 0, aimEntityReads = 0, aimNameReads = 0;
constexpr std::array<uint64_t, 14> stateKeys{98,119,120,113,104,99,92,114,25,16,131,132,34,52};
constexpr std::array<uint64_t, 14> stateCounts{2,2,4,5,6,9,2,5,16,2,6,4,2,6};
constexpr std::array<const char*, 14> stateSignatures{
    "BlockState_ExtinguishedDescriptor", "BlockState_LitDescriptor", "BlockState_CandlesDescriptor",
    "BlockState_AnchorChargeDescriptor", "BlockState_HoneyLevelDescriptor", "BlockState_ComposterDescriptor",
    "BlockState_HangingDescriptor", "BlockState_DripstoneThicknessDescriptor", "BlockState_LiquidDepthDescriptor",
    "BlockState_EndPortalEyeDescriptor", "BlockState_TrialSpawnerStateDescriptor", "BlockState_VaultStateDescriptor",
    "BlockState_PoweredDescriptor", "BlockState_TorchFacingDescriptor"};

template<class T> void put(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
    ++checks;
}
const cJSON* member(const cJSON* object, const char* name) { return cJSON_GetObjectItemCaseSensitive(object, name); }
double number(const cJSON* object, const char* name) { return member(object, name)->valuedouble; }
void setText(std::string_view name) {
    EngineString value;
    if (name.size() <= 22) {
        value.bytes[0] = name.size() * 2;
        std::memcpy(value.bytes.data() + 1, name.data(), name.size());
    } else {
        value.bytes[0] = 1;
        put(&value, 8, name.size());
        put(&value, 16, name.data());
    }
    put(legacy.data(), abi::PlayerEnvironment_blockName, value);
}
const Vec3* readPosition(void*) { return &position; }
const float* readRotation(void*) { return rotation.data(); }
const float* readPreviousRotation(void*) { return rotation.data() + 2; }
int32_t readHealth(void*) { return health; }
int32_t readMaximumHealth(void*) { return maximumHealth; }
bool readUsingItem(void*) { return activeItem; }
void* readDimension(void*) { return dimension.data(); }
const void* readActorLevel(const void*) { return level.data(); }
const void* readAim(const void*) {
    ++aimReads;
    return aimedHit.bytes.data();
}
const void* readAimEntity(const void* hit) {
    check(hit == aimedHit.bytes.data(), "Entity lookup borrows the stock crosshair hit");
    ++aimEntityReads;
    return aimedEntity;
}
const EngineString* readNameTag(const void* actor) {
    check(actor == aimedActor.data(), "Name tag belongs to the hit actor");
    ++aimNameReads;
    return &aimedNameTag;
}
int32_t readDimensionId(void*) { return currentDimension; }
void* readRegion(void*) { return source.data(); }
const void* readBiome(const void* region, const BlockPos*) { return biomeAvailable ? region : nullptr; }
float readTemperature(const void*, const void*, const BlockPos*) { return temperature; }
uint32_t readBrightness(const void*, const BlockPos*) { return brightness; }
const void* readBlock(void*, const BlockPos* target) {
    ++blockReads;
    auto chunkCoordinate = [](int32_t value) { return value / 16 - (value % 16 < 0); };
    put(source.data(), abi::PlayerEnvironment_sourceChunkX, chunkCoordinate(target->x));
    put(source.data(), abi::PlayerEnvironment_sourceChunkZ, chunkCoordinate(target->z));
    put(source.data(), abi::PlayerEnvironment_sourceChunk, chunkLoaded ? chunk.data() : nullptr);
    if (separateAir && target->y > surfaceY) return blockPresent ? airBlock.data() : nullptr;
    if (terrainMode == 1) setText(target->y <= surfaceY ? "stone" : "air");
    if (terrainMode == 3) setText(target->y < surfaceY ? "stone" : target->y == surfaceY ? "water" : "air");
    if (terrainMode == 4) setText(target->y < surfaceY ? "stone" : target->y == surfaceY ? "short_grass" : "air");
    if (terrainMode == 2) put(block.data(), abi::PlayerEnvironment_blockData,
        static_cast<uint16_t>(target->x + 100 * target->z + 10000 * target->y));
    return blockPresent ? block.data() : nullptr;
}
void releaseHit(void* owner) {
    check(owner == &hitReleases, "Stock HitResult owner");
    ++hitReleases;
}
NativeHit castRay(void* region, const Vec3*, const Vec3*, bool liquids, int mode, int count,
    bool first, bool second, const void* optional, const void* suppliedFilter, bool third, bool fourth) {
    check(region == source.data() && liquids && mode == 2 && count == 32 && !first && !second &&
        !optional && suppliedFilter == filter.data() && !third && !fourth, "Stock block clip arguments");
    ++rayCalls;
    return nextHit;
}
struct Component {
    std::array<unsigned char, 96> storage{};
    std::array<uint32_t, 2048> sparse{};
    std::array<const uint32_t*, 1> sparsePages{sparse.data()};
    std::array<unsigned char, 96> row{};
    std::array<const unsigned char*, 1> densePages{row.data()};
    Component() {
        sparse.fill(UINT32_MAX);
        sparse[7] = 0;
        put(storage.data(), abi::ActorStorage_sparseOffset, sparsePages.data());
        put(storage.data(), abi::ActorStorage_sparseEndOffset, sparsePages.data() + 1);
        put(storage.data(), abi::ActorStorage_denseOffset, densePages.data());
    }
};
struct Player {
    std::array<unsigned char, 0x450> actor{};
    std::array<unsigned char, 96> registry{};
    std::array<unsigned char, 288> records{};
    std::array<size_t, 1> buckets{0};
    std::array<Component, 9> components;
    Player() {
        put(actor.data(), abi::Actor_registryOffset, registry.data());
        put(actor.data(), abi::Actor_entityOffset, uint32_t{7});
        put(registry.data(), abi::ActorRegistry_bucketsOffset, buckets.data());
        put(registry.data(), abi::ActorRegistry_bucketsEndOffset, buckets.data() + 1);
        put(registry.data(), abi::ActorRegistry_recordsOffset, records.data());
        const uint32_t hashes[]{abi::PlayerEnvironment_shapeHash, abi::PlayerEnvironment_groundHash,
            abi::PlayerEnvironment_headWaterHash, abi::NavigationWater_airHash, abi::PlayerFacts_uidHash,
            abi::PlayerFacts_runtimeHash, abi::PlayerFacts_gameTypeHash, abi::PlayerFacts_flagHash,
            abi::NavigationFood_attributeHash};
        for (size_t index = 0; index < components.size(); ++index) {
            auto* record = records.data() + index * abi::ActorRegistry_recordBytes;
            put(record, 0, index + 1 == components.size() ? SIZE_MAX : index + 1);
            put(record, abi::ActorRegistry_recordHashOffset, hashes[index]);
            put(record, abi::ActorRegistry_recordStorageOffset, components[index].storage.data());
        }
        put(components[0].row.data(), 0, Shape{{-0.55f, 64, -16.4f}, {0.05f, 65.8f, -15.8f}, 0.6f, 1.8f});
        put(components[3].row.data(), abi::NavigationWater_airOffset, int16_t{200});
    }
};
template<class F> void rejects(F action, const char* code) {
    bool rejected = false;
    try { action(); } catch (const Error& error) { rejected = error.code == code; }
    check(rejected, "Expected typed environment error");
}
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    ++resolutions;
    if (name == "BlockState_treeLayoutWitness") return 0x30000;
    if (name == "BlockState_extractBitsWitness") return 0x30000 + abi::BlockState_extractDelta;
    if (name == "BlockState_TorchFacingDescriptorGot") return 0x31000;
    for (size_t index = 0; index < stateSignatures.size(); ++index)
        if (name == stateSignatures[index]) return 0x20000 + index * 0x100;
    if (name == "Actor_aabbShapeComponentWitness") return 0x1000;
    if (name == "Actor_aabbShapeBoundsOwnerWitness") return 0x2000;
    if (name == "Actor_aabbShapeBoundsDispatchWitness") return 0x3000;
    if (name == "Actor_aabbShapeBoundsLayoutWitness") return relationships ? 0x2268 : 0;
    if (name == "Actor_getCurrentAirSupply") return 0x4000;
    if (name == "BreathableComponent_getCurrentAirSupply") return 0x5000;
    if (name == "BlockLegacy_canonicalNameWitness") return 0x6000;
    if (name == "Level_skyTimeGetter") return 0x9000;
    if (name == "LevelData_skyTimeGetter") return 0xa000;
    if (name == "Level_climateLevelDataGetter") return 0xb000;
    if (name == "Level_skyMutableDataGetter") return 0xc000;
    if (name == "Actor_getPositionRef") return reinterpret_cast<uintptr_t>(readPosition);
    if (name == "Actor_getDimension") return reinterpret_cast<uintptr_t>(readDimension);
    if (name == "Actor_getLevel") return reinterpret_cast<uintptr_t>(readActorLevel);
    if (name == "AutoFishing_useItemDispatch") return 0x36000;
    if (name == "Level_getFishingHitResult") return reinterpret_cast<uintptr_t>(readAim);
    if (name == "HitResult_getEntity") return reinterpret_cast<uintptr_t>(readAimEntity);
    if (name == "LocalPlayer_getSelectedItem") return reinterpret_cast<uintptr_t>(selectedStack);
    if (name == "ItemStack_rendererItem") return reinterpret_cast<uintptr_t>(rendererItem);
    if (name == "ItemStack_getIdentifierRef") return reinterpret_cast<uintptr_t>(stackName);
    if (name == "Item_getId") return reinterpret_cast<uintptr_t>(readItemId);
    if (name == "ItemStack_CanHarvestForMining") return reinterpret_cast<uintptr_t>(harvestCheck);
    if (name == "ItemStack_GetDestroySpeedForBlock") return reinterpret_cast<uintptr_t>(destroySpeed);
    if (name == "Actor_isBaby") return reinterpret_cast<uintptr_t>(isBaby);
    if (name == "AgeableComponent_getAge" || name == "BreedableComponent_getCooldown") return reinterpret_cast<uintptr_t>(timer);
    if (name == "Actor_getNameTag") return reinterpret_cast<uintptr_t>(readNameTag);
    if (name == "Dimension_skyIdGetter") return reinterpret_cast<uintptr_t>(readDimensionId);
    if (name == "ClientInstance_getRegion") return reinterpret_cast<uintptr_t>(readRegion);
    if (name == "BlockSource_getBlock") return reinterpret_cast<uintptr_t>(readBlock);
    if (name == "NativeCamera_apiRayQuery") return 0x34000;
    if (name == "Trajectory_blockClip") return reinterpret_cast<uintptr_t>(castRay);
    if (name == "Trajectory_sourceTable") return reinterpret_cast<uintptr_t>(sourceTable.data());
    if (name == "Trajectory_filterGot") return reinterpret_cast<uintptr_t>(&filterPointer);
    if (name == "Trajectory_deleteOwner") return reinterpret_cast<uintptr_t>(releaseHit);
    if (name == "Block_getDestroySpeed") return 0x32000;
    if (name == "BlockPalette_zeroBitAddressPoint") return reinterpret_cast<uintptr_t>(uniformTable.data());
    if (name == "BlockPalette_zeroBitUniformWitness") return 0x35000;
    if (name == "BlockSource_getBiome") return reinterpret_cast<uintptr_t>(readBiome);
    if (name == "Biome_getTemperature") return reinterpret_cast<uintptr_t>(readTemperature);
    if (name == "BlockSource_getPackedBrightness") return reinterpret_cast<uintptr_t>(readBrightness);
    if (name == "Actor_getCurrentRotation") return reinterpret_cast<uintptr_t>(readRotation);
    if (name == "Actor_getPreviousRotation") return reinterpret_cast<uintptr_t>(readPreviousRotation);
    if (name == "Actor_getHealth") return reinterpret_cast<uintptr_t>(readHealth);
    if (name == "Actor_getMaxHealth") return reinterpret_cast<uintptr_t>(readMaximumHealth);
    if (name == "NavigationFood_isUsing") return reinterpret_cast<uintptr_t>(readUsingItem);
    if (name == "BuildingRpc_localIdQueryWitness") return 0x10000;
    if (name == "BuildingRpc_uniqueIdWitness") return 0x11000;
    if (name == "ActorData_getFlag") return 0x12000;
    if (name == "Actor_getStatusFlag") return 0x13000;
    if (name == "Molang_isSleepingEvaluator") return 0x14000;
    if (name == "NavigationWater_swim") return 0x15000;
    if (name == "NavigationFood_releaseSdkWitness") return 0x16000;
    if (name == "NavigationFood_useStackEmpty") return 0x17000;
    if (name == "NavigationFood_hungerClientWitness") return 0x18000;
    if (name == "NavigationFood_attributeReader") return 0x19000;
    if (name == "NavigationFood_attributeComponent") return 0x1a000;
    if (name == "NavigationFood_attributeMap") return 0x1b000;
    if (name == "NavigationFood_attributeCtor") return 0x1c000;
    if (name == "NavigationFood_hashedNameCopy") return 0x1d000;
    if (name == "NavigationFood_hungerValue") return 0x1e000;
    if (name == "NavigationFood_hungerDefinitionGot") return reinterpret_cast<uintptr_t>(&definitionPointer);
    return 0xd000;
}
uintptr_t Image::branch(uintptr_t address, bool) const {
    if (address == 0x3000 + 18 * 4) return 0x1000;
    if (address == 0x3000 + 56 * 4) return 0x2000;
    if (address == 0x4000 + abi::NavigationWater_airCall) return 0x5000;
    if (address == 0x6000 + 44 * 4) return 0x7000;
    if (address == 0x7000) return 0x8000;
    if (address == 0x9000 + 24) return 0xa000;
    if (address == 0x10000 + 0xa4) return 0x11000;
    if (address == 0x13000 + 4 || address == 0x15000 + 8) return 0x12000;
    if (address == 0x14000 + 0x14) return 0x13000;
    if (address == 0x16000 + 0x24) return reinterpret_cast<uintptr_t>(readUsingItem);
    if (address == reinterpret_cast<uintptr_t>(readUsingItem) + 0xc) return 0x17000;
    if (address == 0x18000 + 0x60) return 0x19000;
    if (address == 0x19000 + 0x10) return 0x1a000;
    if (address == 0x19000 + 0x20) return 0x1b000;
    if (address == 0x1c000 + 0x38) return 0x1d000;
    if (address == 0x18000 + 0x78) return 0x1e000;
    if (address == 0x32004) return 0x33000;
    if (address == 0x34000 + 51 * 4 || address == 0x34000 + 71 * 4)
        return rayRelationships ? reinterpret_cast<uintptr_t>(releaseHit) : 0;
    if (address == 0x36408) return reinterpret_cast<uintptr_t>(readAimEntity);
    throw std::runtime_error("Unexpected call witness");
}
uint32_t Image::instruction(uintptr_t address) const {
    if (address == 0x8000) return 0x91002000U;
    if (address == 0x8004) return 0xd65f03c0U;
    if (address == 0x32000) return 0x91028000U;
    if (address == 0x33000) return 0xbd403c00U;
    if (address == 0x33004) return 0xd65f03c0U;
    throw std::runtime_error("Unexpected instruction witness");
}
uintptr_t Image::pageAddress(uintptr_t page, uintptr_t add) const {
    if (page == 0x18000 + 0x54 && add == 0x18000 + 0x5c) return reinterpret_cast<uintptr_t>(&definitionPointer);
    throw std::runtime_error("Unexpected data witness");
}
uintptr_t Image::pointer(uintptr_t address) const {
    if (address == reinterpret_cast<uintptr_t>(uniformTable.data()) + abi::Surface_uniformSlot * 8) return 0x35000;
    if (address == reinterpret_cast<uintptr_t>(sourceTable.data()) + 52 * 8)
        return reinterpret_cast<uintptr_t>(castRay);
    if (address == 0x31000) return 0x20d00;
    for (size_t index = 0; index < stateSignatures.size(); ++index) {
        const auto descriptor = 0x20000 + index * 0x100;
        if (address == descriptor + abi::BlockState_descriptorKey) return stateKeys[index];
        if (address == descriptor + abi::BlockState_descriptorValues) return stateCounts[index];
    }
    throw std::runtime_error("Unexpected descriptor witness");
}
}

int main() {
    try {
        Signatures signatures({});
        PlayerEnvironment reader;
        check(!reader.ready(PlayerEnvironment::Kind::Spatial), "Uninstalled spatial reader");
        relationships = false;
        rejects([&] { reader.install(PlayerEnvironment::Kind::Spatial, signatures); }, "game_signature");
        relationships = true;
        reader.install(PlayerEnvironment::Kind::Spatial, signatures);
        Player player;
        auto capture = [&](int dx = 0, int dy = 0, int dz = 0) { return reader.capture(player.actor.data(), source.data(), dx, dy, dz, 1); };
        auto sample = capture();
        check(number(member(sample.get(), "feetBlock"), "x") == -1 && number(member(sample.get(), "feetBlock"), "z") == -17,
            "Negative coordinates use floor");
        check(number(sample.get(), "feetY") == 64 && number(sample.get(), "airTicks") == 200, "Feet and signed air fields");
        check(cJSON_IsTrue(member(sample.get(), "onGround")) && cJSON_IsTrue(member(sample.get(), "headInWater")), "Component flags");
        check(cJSON_IsNull(member(sample.get(), "block")) && stringField(sample.get(), "blockError") == "block_reader_unavailable", "Independent block capability");
        check(!member(sample.get(), "timeOfDay"), "Independent clock capability");
        player.components[1].sparse[7] = UINT32_MAX;
        player.components[2].sparse[7] = UINT32_MAX;
        put(player.components[3].row.data(), abi::NavigationWater_airOffset, int16_t{-1});
        sample = capture();
        check(cJSON_IsFalse(member(sample.get(), "onGround")) && cJSON_IsFalse(member(sample.get(), "headInWater")) &&
            !member(sample.get(), "airTicks"), "Missing flags and unavailable air");
        const auto oldX = position.x;
        position.x = NAN;
        rejects([&] { capture(); }, "player_position_unavailable");
        position.x = float(INT32_MAX);
        rejects([&] { capture(); }, "player_position_unavailable");
        position.x = oldX;
        player.components[0].sparse[7] = UINT32_MAX;
        rejects([&] { capture(); }, "player_position_unavailable");
        player.components[0].sparse[7] = 0;

        reader.install(PlayerEnvironment::Kind::Blocks, signatures);
        reader.install(PlayerEnvironment::Kind::Clock, signatures);
        const auto installed = resolutions;
        reader.install(PlayerEnvironment::Kind::Spatial, signatures);
        reader.install(PlayerEnvironment::Kind::Blocks, signatures);
        reader.install(PlayerEnvironment::Kind::Clock, signatures);
        check(resolutions == installed, "ABI installed once per capability");
        std::array<uintptr_t, 36> clientTable{};
        std::array<uintptr_t, 4> dimensionTable{};
        std::array<uintptr_t, abi::Level_getFishingHitResultVirtualSlot + 1> levelTable{};
        clientTable[abi::PlayerEnvironment_regionSlot] = reinterpret_cast<uintptr_t>(readRegion);
        sourceTable[abi::BlockSource_blockVirtualSlot] = reinterpret_cast<uintptr_t>(readBlock);
        dimensionTable[abi::Dimension_climateIdVirtualSlot] = reinterpret_cast<uintptr_t>(readDimensionId);
        levelTable[abi::Level_skyTimeVirtualSlot] = 0x9000;
        levelTable[abi::Level_climateLevelDataVirtualSlot] = 0xb000;
        levelTable[abi::Level_climateSecondaryDataVirtualSlot] = 0xc000;
        levelTable[abi::Level_getFishingHitResultVirtualSlot] = reinterpret_cast<uintptr_t>(readAim);
        std::array<unsigned char, 8> client{};
        put(client.data(), 0, clientTable.data());
        put(source.data(), 0, sourceTable.data());
        put(source.data(), abi::PlayerEnvironment_sourceDimension, dimension.data());
        put(source.data(), abi::PlayerEnvironment_sourceMinY, int16_t{-64});
        put(source.data(), abi::PlayerEnvironment_sourceMaxY, int16_t{320});
        put(source.data(), abi::PlayerEnvironment_sourceChunkControl, control.data());
        put(chunk.data(), abi::PlayerEnvironment_chunkDimension, dimension.data());
        put(chunk.data(), abi::Surface_sectionsBegin, sections.data());
        put(chunk.data(), abi::Surface_sectionsEnd, sections.data() + sections.size());
        put(block.data(), abi::PlayerEnvironment_blockLegacy, legacy.data());
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{2});
        put(legacy.data(), abi::PlayerEnvironment_blockId, uint16_t{300});
        setText("stone");
        put(dimension.data(), 0, dimensionTable.data());
        put(dimension.data(), abi::Dimension_levelOffset, level.data());
        put(dimension.data(), abi::PlayerEnvironment_weather, weather.data());
        put(level.data(), 0, levelTable.data());
        put(level.data(), abi::PlayerEnvironment_levelData, levelData.data());
        put(levelData.data(), abi::PlayerEnvironment_dataTime, int32_t{25000});
        put(weather.data(), abi::PlayerEnvironment_rain, 0.5f);
        put(weather.data(), abi::PlayerEnvironment_lightning, 0.25f);
        auto world = [&](int dx = 0, int dy = 0, int dz = 0) { return reader.capture(player.actor.data(), client.data(), dx, dy, dz, 1); };
        sample = world(1, -2, -1);
        const auto* value = member(sample.get(), "block");
        check(stringField(value, "id") == "minecraft:stone" && number(value, "aux") == 2 && number(value, "legacyId") == -45,
            "Canonical name, aux and signed legacy ID");
        check(number(value, "x") == 0 && number(value, "y") == 62 && number(value, "z") == -18, "Offset uses feet block");
        check(number(sample.get(), "minY") == -64 && number(sample.get(), "maxYExclusive") == 320 && blockReads == 2,
            "Loaded chunk point borrow");
        check(number(sample.get(), "timeOfDay") == 1000 && number(sample.get(), "rainLevel") == 0.5 &&
            cJSON_IsTrue(member(sample.get(), "raining")) && cJSON_IsTrue(member(sample.get(), "thundering")), "Clock and weather");
        setText("minecraft:weathered_copper_grate");
        sample = world();
        check(stringField(member(sample.get(), "block"), "id") == "minecraft:weathered_copper_grate", "Long engine string copied");
        chunkLoaded = false;
        sample = world();
        check(stringField(sample.get(), "blockError") == "chunk_unloaded", "Unloaded chunk explicit");
        chunkLoaded = true;
        put(control.data(), 8, int64_t{-1});
        sample = world();
        check(stringField(sample.get(), "blockError") == "chunk_unloaded", "Expired cached chunk owner");
        put(control.data(), 8, int64_t{0});
        blockPresent = false;
        sample = world();
        check(stringField(sample.get(), "blockError") == "block_unavailable", "Missing block explicit");
        blockPresent = true;
        put(source.data(), abi::PlayerEnvironment_sourceMode, uint8_t{1});
        sample = world();
        check(stringField(sample.get(), "blockError") == "block_source_unavailable", "Source mode contract");
        put(source.data(), abi::PlayerEnvironment_sourceMode, uint8_t{0});
        sample = world(0, 256, 0);
        check(stringField(sample.get(), "blockError") == "block_out_of_world", "Exclusive maximum Y");
        put(dimension.data(), abi::PlayerEnvironment_useLocalTime, uint8_t{1});
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{12345});
        sample = world();
        check(number(sample.get(), "timeOfDay") == 12345, "Dimension time override");
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{-1});
        sample = world();
        check(!member(sample.get(), "timeOfDay"), "Unavailable time omitted");
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{0});
        currentDimension = 1;
        sample = world();
        check(number(sample.get(), "timeOfDay") == 0 && !member(sample.get(), "rainLevel"), "Nether clock without overworld weather");
        currentDimension = 0;
        put(weather.data(), abi::PlayerEnvironment_rain, NAN);
        sample = world();
        check(!member(sample.get(), "rainLevel") && !member(sample.get(), "lightningLevel"), "Invalid weather omitted");
        for (auto kind : {PlayerEnvironment::Kind::Identifiers, PlayerEnvironment::Kind::Rotation,
            PlayerEnvironment::Kind::State, PlayerEnvironment::Kind::Health, PlayerEnvironment::Kind::Hunger})
            reader.install(kind, signatures);
        put(player.components[4].row.data(), 0, int64_t{-9007199254740993LL});
        put(player.components[5].row.data(), 0, UINT64_MAX);
        put(player.components[6].row.data(), 0, int32_t{5});
        put(player.components[7].row.data(), 0, std::array<uint64_t, 2>{(uint64_t{1} << 3) | (uint64_t{1} << 32) |
            (uint64_t{1} << 57), uint64_t{1} << 12});
        put(player.components[8].row.data(), 0, attributeKeys.data());
        put(player.components[8].row.data(), 8, attributeKeys.data() + attributeKeys.size());
        put(player.components[8].row.data(), 24, attributeValues.data());
        EngineString hungerName;
        constexpr std::string_view name = "minecraft:player.hunger";
        hungerName.bytes[0] = name.size() * 2;
        std::memcpy(hungerName.bytes.data() + 1, name.data(), name.size());
        put(hungerDefinition.data(), abi::NavigationFood_attributeNameOffset, hungerName);
        put(hungerDefinition.data(), 4, uint32_t{9});
        auto* hunger = attributeValues.data() + abi::NavigationFood_attributeValueStride;
        put(hunger, abi::PlayerFacts_attributeMaximum, 20.f);
        put(hunger, abi::NavigationFood_attributeCurrentOffset, 17.5f);
        sample = world();
        check(stringField(sample.get(), "uniqueId") == "-9007199254740993" &&
            stringField(sample.get(), "runtimeId") == "18446744073709551615", "Lossless signed and unsigned actor IDs");
        check(number(member(sample.get(), "rotation"), "pitch") == 12 &&
            number(member(sample.get(), "rotationPrev"), "yaw") == -31, "Current and previous rotation");
        check(number(sample.get(), "gameType") == 5 && cJSON_IsTrue(member(sample.get(), "sprinting")) &&
            cJSON_IsTrue(member(sample.get(), "swimming")) && cJSON_IsTrue(member(sample.get(), "gliding")) &&
            cJSON_IsTrue(member(sample.get(), "sleeping")), "Full-width flags and supported game mode");
        check(number(sample.get(), "health") == 16 && number(sample.get(), "maxHealth") == 20 &&
            number(sample.get(), "hunger") == 17, "Health and actual hunger attribute");
        const uint64_t firstLife = reader.playerAnchor(1).value().life;
        check(firstLife != 0 && stringField(sample.get(), "entityLife") == std::to_string(firstLife) &&
            !reader.playerAnchor(2), "Anchor shares the entity lifetime and world revision");
        activeItem = true;
        health = 0;
        sample = world();
        check(cJSON_IsTrue(member(sample.get(), "usingItem")) && number(sample.get(), "health") == 0,
            "Item predicate and zero health preserved");
        check(reader.playerAnchor(1).value().life == 0, "Dead entity anchor is unavailable");
        health = 16;
        reader.trackPlayer(player.actor.data(), 1, reader.playerPosition(player.actor.data()));
        check(reader.playerAnchor(1).value().life != firstLife, "Same-ID respawn invalidates the old anchor");
        reader.clearPlayerAnchor();
        check(!reader.playerAnchor(1), "Pause clears the anchor sample");
        health = 21;
        put(hunger, abi::NavigationFood_attributeCurrentOffset, NAN);
        put(player.components[4].row.data(), 0, int64_t{-1});
        put(player.components[5].row.data(), 0, uint64_t{0});
        put(player.components[6].row.data(), 0, int32_t{4});
        player.components[7].sparse[7] = UINT32_MAX;
        rotation[0] = NAN;
        sample = world();
        check(!member(sample.get(), "health") && !member(sample.get(), "maxHealth") && !member(sample.get(), "hunger"),
            "Unavailable vitals omitted");
        check(!member(sample.get(), "uniqueId") && !member(sample.get(), "runtimeId") && !member(sample.get(), "gameType") &&
            !member(sample.get(), "sprinting") && !member(sample.get(), "rotation") && member(sample.get(), "rotationPrev"),
            "Unassigned IDs and absent or invalid optional facts omitted independently");
        put(hunger, abi::NavigationFood_attributeCurrentOffset, 20.f);
        put(hungerDefinition.data(), 4, uint32_t{7});
        sample = world();
        check(!member(sample.get(), "hunger"), "Missing hunger attribute stays unavailable");
        put(weather.data(), abi::PlayerEnvironment_rain, 0.f);
        put(weather.data(), abi::PlayerEnvironment_lightning, 0.f);
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{6000});
        sample = world();
        check(number(sample.get(), "nightFactor") == 0 && number(member(sample.get(), "solar"), "y") > 0.99 &&
            cJSON_IsTrue(member(member(sample.get(), "solar"), "directSunlight")), "Overworld noon orbit and sunlight");
        check(reader.nightSkyBrightness(player.actor.data()) == 0.0f, "Night sky hidden at noon");
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{18000});
        sample = world();
        check(number(sample.get(), "nightFactor") == 1 && number(member(sample.get(), "solar"), "y") < -0.99 &&
            cJSON_IsFalse(member(member(sample.get(), "solar"), "directSunlight")), "Overworld midnight orbit");
        check(reader.nightSkyBrightness(player.actor.data()) == 1.0f, "Night sky fully visible at midnight");
        currentDimension = 1;
        check(reader.nightSkyBrightness(player.actor.data()) == 0.0f, "Night sky hidden in the Nether");
        currentDimension = 2;
        check(reader.nightSkyBrightness(player.actor.data()) == 0.0f, "Night sky hidden in the End");
        currentDimension = 0;
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{13000});
        check(reader.nightSkyBrightness(player.actor.data()) == 0.5f, "Night sky fades in at dusk");
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{23000});
        check(reader.nightSkyBrightness(player.actor.data()) == 0.5f, "Night sky fades out at dawn");
        put(dimension.data(), abi::PlayerEnvironment_localTime, int32_t{18000});
        BlockStates states;
        states.install(signatures);
        const auto stateResolutions = resolutions;
        states.install(signatures);
        check(states.ready() && resolutions == stateResolutions, "State ABI installs once");
        put(legacy.data(), abi::BlockState_treeRoot, stateNode.data());
        put(stateNode.data(), abi::BlockState_nodeKey, uint64_t{98});
        put(stateNode.data(), abi::BlockState_nodeUpper, uint32_t{2});
        put(stateNode.data(), abi::BlockState_nodeCount, uint32_t{1});
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{4});
        sample = reader.blockState(player.actor.data(), client.data(), {0,0,0}, 0, states);
        check(cJSON_IsTrue(member(sample.get(), "value")) && number(sample.get(), "property") == 0, "Boolean state bit");
        put(stateNode.data(), abi::BlockState_nodeLeft, stateLeft.data());
        put(stateNode.data(), abi::BlockState_nodeRight, stateRight.data());
        put(stateLeft.data(), abi::BlockState_nodeKey, uint64_t{25});
        put(stateLeft.data(), abi::BlockState_nodeUpper, uint32_t{3});
        put(stateLeft.data(), abi::BlockState_nodeCount, uint32_t{4});
        put(stateRight.data(), abi::BlockState_nodeKey, uint64_t{120});
        put(stateRight.data(), abi::BlockState_nodeUpper, uint32_t{5});
        put(stateRight.data(), abi::BlockState_nodeCount, uint32_t{2});
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{0x35});
        check(states.read(block.data(), 8) == 5 && states.read(block.data(), 2) == 3, "State tree left and right traversal");
        sample = reader.blockState(player.actor.data(), client.data(), {1,-1,2}, 2, states);
        check(number(sample.get(), "value") == 3 && number(sample.get(), "x") == 0 && number(sample.get(), "y") == 63 &&
            number(sample.get(), "z") == -15, "Enum state and feet-relative target");
        sample = reader.blockState(player.actor.data(), client.data(), {0,0,0}, 3, states);
        check(cJSON_IsNull(member(sample.get(), "value")) && stringField(sample.get(), "error") == "block_property_unavailable",
            "Missing block property");
        put(stateRight.data(), abi::BlockState_nodeUpper, uint32_t{16});
        check(!states.read(block.data(), 2), "Invalid state upper bit");
        put(stateRight.data(), abi::BlockState_nodeUpper, uint32_t{5});
        put(stateRight.data(), abi::BlockState_nodeCount, uint32_t{0});
        check(!states.read(block.data(), 2), "Empty state bit range");
        put(stateRight.data(), abi::BlockState_nodeCount, uint32_t{3});
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{0x38});
        check(!states.read(block.data(), 2), "Out-of-enum state value");
        put(stateRight.data(), abi::BlockState_nodeCount, uint32_t{2});
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{0x35});
        sample = reader.blockBatch(player.actor.data(), client.data(), {{1,0,0},{0,256,0},{-1,0,2}}, 0x10d, false, states, BlockEntities{});
        const auto* cells = member(sample.get(), "blocks");
        const auto* first = cJSON_GetArrayItem(cells, 0);
        const auto* values = member(first, "states");
        check(cJSON_GetArraySize(cells) == 3 && cJSON_IsNull(cJSON_GetArrayItem(cells, 1)) &&
            number(cJSON_GetArrayItem(cells, 2), "x") == -2, "Batch order and null cells");
        check(cJSON_IsTrue(member(values, "extinguished")) && number(values, "candles") == 3 &&
            number(values, "liquidDepth") == 5 && cJSON_IsNull(member(values, "anchorCharge")), "Selected batch states");
        sample = reader.blockBatch(player.actor.data(), client.data(), {{31,64,-17},{32,64,-17}}, 0, true, states, BlockEntities{});
        cells = member(sample.get(), "blocks");
        check(number(cJSON_GetArrayItem(cells, 0), "x") == 31 && cJSON_IsNull(cJSON_GetArrayItem(cells, 1)),
            "Absolute batch distance is inclusive at 32");
        setText("stone");
        sample = reader.worldBlockBatch(player.actor.data(), client.data(), {{1000,64,-1000}}, states, BlockEntities{});
        first = cJSON_GetArrayItem(member(sample.get(), "blocks"), 0);
        check(number(sample.get(), "visited") == 1 && number(first, "x") == 1000 && number(first, "y") == 64 && number(first, "z") == -1000 &&
            stringField(first, "id") == "minecraft:stone", "World export reads absolute loaded chunks beyond player range");
        check(cJSON_IsObject(member(first, "states")) && cJSON_IsNull(member(first, "blockEntity")) &&
            !member(first, "blockEntityError"), "World export omits entity data for an ordinary block");
        reader.install(PlayerEnvironment::Kind::Hardness, signatures);
        reader.install(PlayerEnvironment::Kind::Climate, signatures);
        put(block.data(), abi::Block_hardness, -1.f);
        sample = reader.blockBatch(player.actor.data(), client.data(), {{0,0,0}}, 0x14000, false, states, BlockEntities{});
        first = cJSON_GetArrayItem(member(sample.get(), "blocks"), 0);
        check(number(first, "hardness") == -1 && std::abs(number(first, "temperature") - 0.8) < 0.0001 &&
            number(first, "blockLight") == 11 && number(first, "skyLight") == 15,
            "Hardness and stock biome/light getters");
        biomeAvailable = false;
        brightness = 0x10000;
        put(block.data(), abi::Block_hardness, NAN);
        sample = reader.blockBatch(player.actor.data(), client.data(), {{0,0,0}}, 0x14000, false, states, BlockEntities{});
        first = cJSON_GetArrayItem(member(sample.get(), "blocks"), 0);
        check(cJSON_IsNull(member(first, "temperature")) && cJSON_IsNull(member(first, "blockLight")) &&
            cJSON_IsNull(member(first, "skyLight")) && cJSON_IsNull(member(first, "hardness")),
            "Unavailable climate and nonfinite hardness use null");
        biomeAvailable = true;
        temperature = NAN;
        brightness = 0;
        sample = reader.blockBatch(player.actor.data(), client.data(), {{0,0,0}}, 0x4000, false, states, BlockEntities{});
        first = cJSON_GetArrayItem(member(sample.get(), "blocks"), 0);
        check(cJSON_IsNull(member(first, "temperature")) && number(first, "blockLight") == 0 &&
            number(first, "skyLight") == 0 && !member(first, "hardness"), "Optional fields are independent");
        chunkLoaded = false;
        sample = reader.blockState(player.actor.data(), client.data(), {0,0,0}, 0, states);
        check(cJSON_IsNull(member(sample.get(), "value")) && stringField(sample.get(), "error") == "block_unavailable",
            "Unloaded state retains legacy result");
        rayRelationships = false;
        rejects([&] { reader.install(PlayerEnvironment::Kind::Ray, signatures); }, "game_signature");
        rayRelationships = true;
        sourceTable[52] = reinterpret_cast<uintptr_t>(castRay);
        put(filter.data(), 0x20, uintptr_t{1});
        reader.install(PlayerEnvironment::Kind::Ray, signatures);
        const std::array<double, 6> ray{-0.25,65.62,-16.1,-0.25,65.62,-12.1};
        put(nextHit.bytes.data(), 0x18, int32_t{3});
        put(nextHit.bytes.data(), 0x40, &hitReleases);
        auto trace = [&] { return reader.blockRay(player.actor.data(), client.data(), ray); };
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable" && rayCalls == 0, "Unloaded ray avoids stock traversal");
        chunkLoaded = true;
        sample = trace();
        check(stringField(sample.get(), "state") == "clear" && cJSON_IsNull(member(sample.get(), "hit")) &&
            hitReleases == 1, "Clear ray releases stock owner");
        put(nextHit.bytes.data(), 0x18, int32_t{0});
        put(nextHit.bytes.data(), 0x1c, uint8_t{2});
        put(nextHit.bytes.data(), 0x20, BlockPos{-1,65,-15});
        put(nextHit.bytes.data(), 0x2c, Vec3{-0.25f,65.62f,-15.f});
        put(nextHit.bytes.data(), 0x68, uint8_t{1});
        put(nextHit.bytes.data(), 0x69, uint8_t{3});
        put(nextHit.bytes.data(), 0x6c, BlockPos{-1,65,-16});
        put(nextHit.bytes.data(), 0x78, Vec3{-0.25f,65.62f,-15.8f});
        sample = trace();
        check(stringField(sample.get(), "state") == "block" && number(member(sample.get(), "hit"), "face") == 2 &&
            number(member(member(sample.get(), "hit"), "block"), "z") == -15 &&
            number(member(sample.get(), "liquidHit"), "face") == 3 && hitReleases == 2, "Block and liquid payloads");
        put(nextHit.bytes.data(), 0x18, int32_t{3});
        sample = trace();
        check(stringField(sample.get(), "state") == "clear" && !cJSON_IsNull(member(sample.get(), "liquidHit")),
            "Miss may retain a liquid intersection");
        put(nextHit.bytes.data(), 0x18, int32_t{1});
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable" && hitReleases == 4, "Unexpected hit type still retires owner");
        put(nextHit.bytes.data(), 0x18, int32_t{0});
        put(nextHit.bytes.data(), 0x1c, uint8_t{6});
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable", "Invalid hit face");
        put(nextHit.bytes.data(), 0x1c, uint8_t{2});
        put(nextHit.bytes.data(), 0x2c, Vec3{NAN,65.62f,-15.f});
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable", "Nonfinite native hit point");
        put(nextHit.bytes.data(), 0x2c, Vec3{-0.25f,65.62f,0.f});
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable", "Hit beyond segment");
        const auto calls = rayCalls;
        filterPointer = nullptr;
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable" && rayCalls == calls, "Filter lifecycle boundary");
        filterPointer = filter.data();
        sample = reader.blockRay(player.actor.data(), client.data(), {100,65,-16,104,65,-16});
        check(stringField(sample.get(), "state") == "unavailable" && rayCalls == calls, "Ray remains within local player area");
        sample = reader.blockRay(player.actor.data(), client.data(), {30000000,65,0,29999999.9,65,0});
        check(stringField(sample.get(), "state") == "unavailable" && rayCalls == calls, "Float-collapsed segment");
        put(source.data(), abi::PlayerEnvironment_sourceMaxY, int16_t{65});
        sample = trace();
        check(stringField(sample.get(), "state") == "unavailable" && rayCalls == calls, "Ray respects dimension bounds");
        put(source.data(), abi::PlayerEnvironment_sourceMaxY, int16_t{320});
        terrainMode = 0;
        setText("stone");
        put(block.data(), abi::PlayerEnvironment_blockData, uint16_t{2});
        reader.install(PlayerEnvironment::Kind::Aim, signatures);
        using Mode = PlayerEnvironment::AimMode;
        const auto aim = [&](Mode mode = Mode::Basic) { return reader.aim(player.actor.data(), client.data(), mode, 7); };
        put(aimedHit.bytes.data(), abi::Trajectory_hitTypeOffset, int32_t{2});
        sample = aim();
        check(stringField(sample.get(), "kind") == "none" && aimReads == 1 && aimEntityReads == 0,
            "Aim borrows the engine miss once");
        put(aimedHit.bytes.data(), abi::Trajectory_hitTypeOffset, int32_t{0});
        put(aimedHit.bytes.data(), 0, Vec3{-0.25f, 65.62f, -17});
        put(aimedHit.bytes.data(), abi::Trajectory_hitPositionOffset, Vec3{-0.25f, 65.62f, -15});
        put(aimedHit.bytes.data(), abi::Trajectory_hitFaceOffset, uint8_t{2});
        put(aimedHit.bytes.data(), abi::Trajectory_hitBlockOffset, BlockPos{-1, 65, -15});
        sample = aim();
        check(stringField(sample.get(), "kind") == "block" && number(sample.get(), "face") == 2 &&
            number(sample.get(), "distance") == 2 && stringField(sample.get(), "id") == "minecraft:stone" &&
            number(sample.get(), "aux") == 2 && !member(sample.get(), "legacyId"), "Aim block projection");
        put(aimedHit.bytes.data(), abi::Trajectory_hitTypeOffset, int32_t{1});
        put(aimedActor.data(), abi::Actor_registryOffset, player.registry.data());
        aimedNameTag.bytes = {6, 'P', 'i', 'g'};
        sample = aim();
        const cJSON* aimHandle = member(sample.get(), "entity");
        check(stringField(sample.get(), "kind") == "entity" &&
            stringField(aimHandle, "key") == std::to_string(actorMap::remoteKey(aimedActor.data())) &&
            stringField(aimHandle, "worldRevision") == "7" &&
            !member(sample.get(), "entityDetails") && aimNameReads == 0, "Basic aim skips actor details");
        sample = aim(Mode::Details);
        const cJSON* details = member(sample.get(), "entityDetails");
        check(stringField(details, "nameTag") == "Pig" && cJSON_IsNull(member(details, "identifier")) &&
            aimNameReads == 1, "Aim details preserve the copied name tag");
        aimedNameTag.bytes = {2, 0xc0};
        sample = aim(Mode::Details);
        check(cJSON_IsNull(member(member(sample.get(), "entityDetails"), "nameTag")), "Malformed actor text stays unknown");
        aimedEntity = nullptr;
        sample = aim();
        check(stringField(sample.get(), "kind") == "unknown" && aimReads == 6 && rayCalls == calls,
            "Expired aim entity returns unknown without invoking a raycast");
        reader.install(PlayerEnvironment::Kind::Crosshair, signatures);
        sample = aim(Mode::Crosshair);
        check(stringField(sample.get(), "error") == "entity_target_unavailable", "Expired HUD entity");
        aimedEntity = aimedActor.data();
        aimedNameTag.bytes = {6, 'P', 'i', 'g'};
        const void* typeInfo[] = {nullptr, "N4Test3PigE"};
        const void* table[] = {typeInfo, nullptr};
        put(aimedActor.data(), 0, table + 1);
        put(aimedActor.data(), abi::Actor_entityOffset, uint32_t{7});
        put(player.records.data(), abi::ActorRegistry_recordHashOffset, abi::ActorComponent_ageableHash);
        put(player.records.data() + abi::ActorRegistry_recordBytes, abi::ActorRegistry_recordHashOffset,
            abi::ActorComponent_breedableHash);
        put(player.components[0].row.data(), 0, int32_t{-21});
        put(player.components[1].row.data(), 0, int32_t{401});
        player.components[1].sparse[7] = 0;
        juvenile = true;
        health = 0;
        maximumHealth = 10;
        sample = aim(Mode::Crosshair);
        const cJSON* entity = member(sample.get(), "entity");
        check(stringField(entity, "type") == "Pig" && stringField(entity, "displayName") == "Pig" &&
            number(entity, "health") == 0 && number(entity, "maxHealth") == 10, "HUD resolves actor type, tag and zero HP");
        check(number(entity, "juvenileGrowUpSeconds") == 2 && number(entity, "breedCooldownSeconds") == 0 &&
            cJSON_IsFalse(member(entity, "canBreed")), "Juvenile growth is independent of breeding cooldown");
        juvenile = false;
        sample = aim(Mode::Crosshair);
        check(number(member(sample.get(), "entity"), "breedCooldownSeconds") == 21, "Adult cooldown rounds up");
        put(player.components[1].row.data(), 0, int32_t{-1});
        sample = aim(Mode::Crosshair);
        check(cJSON_IsTrue(member(member(sample.get(), "entity"), "canBreed")), "Ready adult sentinel");
        put(player.records.data(), abi::ActorRegistry_recordHashOffset, abi::PlayerEnvironment_shapeHash);
        put(player.records.data() + abi::ActorRegistry_recordBytes, abi::ActorRegistry_recordHashOffset,
            abi::PlayerEnvironment_groundHash);
        put(player.components[0].row.data(), 0, Shape{{-0.55f, 64, -16.4f}, {0.05f, 65.8f, -15.8f}, 0.6f, 1.8f});
        put(aimedHit.bytes.data(), abi::Trajectory_hitTypeOffset, int32_t{0});
        sample = aim(Mode::Crosshair);
        check(cJSON_IsTrue(member(sample.get(), "ok")) && stringField(sample.get(), "face") == "north" &&
            number(sample.get(), "distance") == 2 && number(member(sample.get(), "block"), "x") == -1,
            "HUD uses the same hit with the legacy block shape");
        check(stringField(member(sample.get(), "mining"), "verdict") == "tool_required" &&
            cJSON_IsTrue(member(member(sample.get(), "held"), "empty")), "Stone requires a tool");
        put(aimedHit.bytes.data(), abi::Trajectory_hitPositionOffset, Vec3{-0.25f, 65.62f, -9.9994f});
        sample = aim(Mode::Crosshair);
        check(number(sample.get(), "distance") == 7.001, "HUD accepts the legacy tolerance and rounds to milliblocks");
        sample = aim(Mode::Basic);
        check(stringField(sample.get(), "kind") == "unknown", "Basic aim keeps its strict seven-block limit");
        put(aimedHit.bytes.data(), abi::Trajectory_hitPositionOffset, Vec3{-0.25f, 65.62f, -9.998f});
        sample = aim(Mode::Crosshair);
        check(stringField(sample.get(), "error") == "no_target_in_range", "HUD rejects hits outside its tolerance");
        put(aimedHit.bytes.data(), abi::Trajectory_hitPositionOffset, Vec3{-0.25f, 65.62f, -15});
        setText("dirt");
        sample = aim(Mode::Crosshair);
        check(stringField(member(sample.get(), "mining"), "verdict") == "hand_ok", "Empty hand can harvest dirt");
        heldItem = true;
        constexpr std::string_view ironPickaxe = "minecraft:iron_pickaxe";
        EngineString heldName{};
        heldName.bytes[0] = ironPickaxe.size() * 2;
        std::memcpy(heldName.bytes.data() + 1, ironPickaxe.data(), ironPickaxe.size());
        put(selectedName.data(), abi::ItemIdentifier_nameOffset, heldName);
        sample = aim(Mode::Crosshair);
        check(stringField(member(sample.get(), "mining"), "verdict") == "can_harvest" &&
            cJSON_IsFalse(member(member(sample.get(), "mining"), "engineCanHarvest")), "Hand drops apply with an ordinary stack");
        setText("obsidian");
        sample = aim(Mode::Crosshair);
        check(stringField(member(sample.get(), "mining"), "minimumTier") == "diamond" &&
            stringField(member(sample.get(), "mining"), "verdict") == "cannot_harvest", "Mining predicate controls obsidian");
        setText("diamond_ore");
        canHarvest = true;
        sample = aim(Mode::Crosshair);
        check(stringField(member(sample.get(), "held"), "tool") == "pickaxe" &&
            stringField(member(sample.get(), "held"), "tier") == "iron" &&
            number(member(sample.get(), "held"), "engineDestroySpeed") == 6.1235 &&
            cJSON_IsTrue(member(member(sample.get(), "mining"), "canHarvest")), "Selected pickaxe and live engine values");
        setText("bedrock");
        sample = aim(Mode::Crosshair);
        check(stringField(member(sample.get(), "mining"), "verdict") == "unbreakable", "Unbreakable overrides specialty predicate");
        put(aimedHit.bytes.data(), abi::Trajectory_hitTypeOffset, int32_t{2});
        sample = aim(Mode::Crosshair);
        check(stringField(sample.get(), "error") == "no_target_in_range" && number(sample.get(), "range") == 7,
            "Crosshair miss preserves the legacy range field");
        setText("stone");
        reader.install(PlayerEnvironment::Kind::Surface, signatures);
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0},{0,0,0},{1,0,1}}, false, false);
        auto* columns = member(sample.get(), "columns");
        check(cJSON_GetArraySize(columns) == 3 && number(member(sample.get(), "origin"), "x") == -1 &&
            number(cJSON_GetArrayItem(columns, 0), "scanUpperY") == 319 &&
            number(cJSON_GetArrayItem(columns, 0), "minY") == -64 &&
            cJSON_Compare(cJSON_GetArrayItem(columns, 0), cJSON_GetArrayItem(columns, 1), true), "Loaded columns and duplicate order");
        chunkLoaded = false;
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(cJSON_IsNull(cJSON_GetArrayItem(member(sample.get(), "columns"), 0)), "Unloaded column is null");
        sample = reader.columns(player.actor.data(), client.data(), {{0,4096,0}}, true, false);
        check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "unavailable", "Unloaded surface is unavailable");
        chunkLoaded = true;
        sample = reader.columns(player.actor.data(), client.data(), {{0,4096,0},{0,4096,0}}, true, false);
        columns = member(sample.get(), "columns");
        check(stringField(cJSON_GetArrayItem(columns, 0), "state") == "surface" &&
            number(member(cJSON_GetArrayItem(columns, 0), "surface"), "y") == 319 &&
            cJSON_Compare(cJSON_GetArrayItem(columns, 0), cJSON_GetArrayItem(columns, 1), true), "Surface payload and duplicates");
        terrainMode = 1;
        int cursor = 4096, scanned = 0;
        for (;;) {
            sample = reader.columns(player.actor.data(), client.data(), {{-1,cursor,-17},{-1,cursor,-17}}, true, true);
            columns = member(sample.get(), "columns");
            const auto* row = cJSON_GetArrayItem(columns, 0);
            check(cJSON_Compare(row, cJSON_GetArrayItem(columns, 1), true), "Duplicate scan consumes no extra reads");
            if (stringField(row, "state") == "surface") {
                check(number(member(row, "surface"), "y") == 64, "Continued surface reaches first retained block");
                break;
            }
            check(stringField(row, "state") == "pending", "Surface continues after its read budget");
            const auto next = int(number(row, "nextY"));
            check(next < cursor && (cursor == 4096 ? 319 : cursor) - next <= 64, "Surface cursor advances by at most 64 reads");
            cursor = next;
            check(++scanned < 384, "Surface makes progress");
        }
        terrainMode = 0;
        for (const auto name : {"water", "flowing_water", "bubble_column", "lava", "oak_leaves", "flowering_azalea_leaves"}) {
            setText(name);
            sample = reader.columns(player.actor.data(), client.data(), {{0,64,0}}, true, false);
            check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "surface", "Fluids and leaves remain surface");
        }
        for (const auto name : {"air", "cave_air", "void_air", "barrier", "structure_void", "light_block", "light", "moving_block",
            "short_grass", "tallgrass", "fern", "large_fern", "deadbush", "seagrass", "kelp", "vine", "red_flower", "oak_sapling", "torch", "rail"}) {
            setText(name);
            sample = reader.columns(player.actor.data(), client.data(), {{0,-64,0}}, true, false);
            check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "empty", "Excluded terrain reaches empty bottom");
        }
        setText("grass");
        put(legacy.data(), abi::PlayerEnvironment_blockId, uint16_t{2});
        sample = reader.columns(player.actor.data(), client.data(), {{0,-64,0}}, true, false);
        check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "surface", "Legacy grass block is retained");
        put(legacy.data(), abi::PlayerEnvironment_blockId, uint16_t{31});
        sample = reader.columns(player.actor.data(), client.data(), {{0,-64,0}}, true, false);
        check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "empty", "Legacy grass plant is skipped");
        sample = reader.columns(player.actor.data(), client.data(), {{32,4096,-17},{-1,-65,-17}}, true, true);
        columns = member(sample.get(), "columns");
        check(stringField(cJSON_GetArrayItem(columns, 0), "state") == "unavailable" &&
            stringField(cJSON_GetArrayItem(columns, 1), "state") == "unavailable", "Surface horizontal reach and invalid cursor");
        terrainMode = 2;
        setText("stone");
        sample = reader.regionBlocks(player.actor.data(), client.data(), {-2,200,-18}, {-1,201,-17}, 0, 4);
        check(number(sample.get(), "total") == 8 && number(sample.get(), "nextOffset") == 4 &&
            cJSON_GetArraySize(member(sample.get(), "indices")) == 4 && number(sample.get(), "unavailable") == 0, "Region page and vertical reach");
        auto* palette = member(sample.get(), "palette");
        for (int index = 0; index < 4; ++index) {
            const auto* entry = cJSON_GetArrayItem(palette, index);
            const auto expected = static_cast<uint16_t>(-2 + index % 2 + 100 * (-18 + index / 2) + 2000000);
            check(number(entry, "aux") == expected && !member(entry, "x") && !member(entry, "y"), "Region x then z then y palette order");
        }
        sample = reader.regionBlocks(player.actor.data(), client.data(), {-2,200,-18}, {-1,201,-17}, 4, 64);
        check(cJSON_IsNull(member(sample.get(), "nextOffset")) && cJSON_GetArraySize(member(sample.get(), "indices")) == 4, "Region final page");
        terrainMode = 0;
        sample = reader.regionBlocks(player.actor.data(), client.data(), {-2,200,-18}, {-1,201,-17}, 0, 64);
        check(cJSON_GetArraySize(member(sample.get(), "palette")) == 1, "Region deduplicates identical block states");
        terrainMode = 1;
        surfaceY = 64;
        blockReads = 0;
        sample = reader.standingColumns(player.actor.data(), client.data(), {{-1,65,-17},{-1,65,-17}}, true);
        columns = member(sample.get(), "columns");
        const auto* levels = member(cJSON_GetArrayItem(columns, 0), "levels");
        check(blockReads == 10 && cJSON_Compare(cJSON_GetArrayItem(columns, 0), cJSON_GetArrayItem(columns, 1), true),
            "Standing columns read five cells once and deduplicate centers");
        check(number(cJSON_GetArrayItem(levels, 0), "y") == 64 &&
            stringField(cJSON_GetArrayItem(levels, 0), "state") == "blocked" &&
            stringField(cJSON_GetArrayItem(levels, 1), "state") == "stand" &&
            stringField(cJSON_GetArrayItem(levels, 2), "state") == "blocked", "Standing three-level support and clearance");
        terrainMode = 3;
        sample = reader.standingColumns(player.actor.data(), client.data(), {{-1,64,-17}}, true);
        levels = member(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "levels");
        check(stringField(cJSON_GetArrayItem(levels, 1), "state") == "surfaceWater" &&
            stringField(cJSON_GetArrayItem(levels, 1), "feet") == "water", "Standing water surface");
        terrainMode = 4;
        sample = reader.standingColumns(player.actor.data(), client.data(), {{-1,64,-17}}, true);
        levels = member(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "levels");
        check(stringField(cJSON_GetArrayItem(levels, 1), "state") == "stand", "Standing recognized plant clearance");
        terrainMode = 0;
        for (const auto name : {"example:stone", "unknown", "stone_slab", "ladder", "cactus", "oak_leaves", "ice"}) {
            setText(name);
            sample = reader.standingColumns(player.actor.data(), client.data(), {{0,0,0}}, false);
            levels = member(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "levels");
            check(stringField(cJSON_GetArrayItem(levels, 1), "state") != "stand", "Standing classification preserves reviewed shape rules");
        }
        sample = reader.standingColumns(player.actor.data(), client.data(), {{32,65,-17}}, true);
        levels = member(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "levels");
        check(stringField(cJSON_GetArrayItem(levels, 1), "state") == "unknown", "Standing horizontal reach");
        chunkLoaded = false;
        sample = reader.standingColumns(player.actor.data(), client.data(), {{0,0,0}}, false);
        levels = member(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "levels");
        check(stringField(cJSON_GetArrayItem(levels, 1), "state") == "unknown" &&
            cJSON_IsNull(member(cJSON_GetArrayItem(levels, 1), "feet")), "Unloaded standing column");
        sample = reader.regionBlocks(player.actor.data(), client.data(), {-2,200,-18}, {-1,201,-17}, 0, 64);
        check(number(sample.get(), "unavailable") == 8 && cJSON_GetArrayItem(member(sample.get(), "indices"), 0)->valueint == -1 &&
            cJSON_GetArraySize(member(sample.get(), "palette")) == 0, "Region preserves unavailable cells");
        chunkLoaded = true;
        setText("stone");
        sample = reader.blockBatch(player.actor.data(), client.data(), {{0,0,0}}, 0x8000, false, states, BlockEntities{});
        const auto* entityCell = cJSON_GetArrayItem(member(sample.get(), "blocks"), 0);
        check(entityCell && stringField(entityCell, "blockEntityError") == "block_entity_unsupported",
            "Normal block batch entry preserves unsupported entity result");
        separateAir = true;
        terrainMode = 0;
        surfaceY = 64;
        put(airBlock.data(), abi::PlayerEnvironment_blockLegacy, airLegacy.data());
        EngineString airName;
        airName.bytes[0] = 6;
        std::memcpy(airName.bytes.data() + 1, "air", 3);
        put(airLegacy.data(), abi::PlayerEnvironment_blockName, airName);
        airPalette = {reinterpret_cast<uintptr_t>(uniformTable.data()), reinterpret_cast<uintptr_t>(airBlock.data())};
        otherPalette = {reinterpret_cast<uintptr_t>(uniformTable.data()), reinterpret_cast<uintptr_t>(block.data())};
        const auto setPalette = [&](int section, const void* primary, const void* extra = nullptr) {
            auto* row = sections.data() + section * abi::Surface_sectionStride;
            put(row, abi::Surface_primaryPalette, primary);
            put(row, abi::Surface_extraPalette, extra);
        };
        for (int index = 9; index < 24; ++index) setPalette(index, airPalette.data());
        atlas::Survey journal;
        journal.session = 2;
        reader.survey(player.actor.data(), client.data(), {}, journal);
        check(journal.layer == atlas::surface && journal.yaw == -30 && journal.maxY == 319 && !journal.footprint,
            "Journal captures player pose and dimension bounds");
        check(!journal.cells.empty() && journal.cells.size() <= 64 && journal.cells.size() == size_t(journal.cursor),
            "Journal survey produces a bounded batch of observed cells");
        const atlas::Observation& firstCell = journal.cells.front();
        check(firstCell.cell.x == -1 && firstCell.cell.z == -5 && firstCell.tile.y == 64 &&
            firstCell.tile.material == atlas::Terrain::Rock, "Atlas cell floors negative player coordinates");
        check(firstCell.detail && firstCell.detail->at(3).y == 64, "All four quarters contribute terrain");
        atlas::Survey next;
        next.session = 2;
        reader.survey(player.actor.data(), client.data(), {2, atlas::surface, 1, journal.center}, next);
        check(next.cells.front().cell.x == 0 && next.cells.front().cell.z == -6, "Survey spiral resumes on the next cell");
        atlas::Survey end;
        end.session = 3;
        end.dimension = 2;
        reader.survey(player.actor.data(), client.data(), {2, atlas::surface, 14}, end);
        check(end.layer == atlas::endIslands && end.cells.front().cell == firstCell.cell, "New session restarts on its own layer");
        atlas::Survey nether;
        nether.dimension = 1;
        reader.survey(player.actor.data(), client.data(), {}, nether);
        check(nether.layer == 4 && nether.cells.front().tile.y == 64, "Nether band includes a reachable floor");
        blockReads = 0;
        sample = reader.columns(player.actor.data(), client.data(), {{0,4096,0}}, true, false);
        const auto* surface = cJSON_GetArrayItem(member(sample.get(), "columns"), 0);
        check(stringField(surface, "state") == "surface" && number(member(surface, "surface"), "y") == 64 &&
            blockReads == 33, "Uniform-air sections skip top 240 cells before normal surface scan");
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(number(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "scanUpperY") == 79,
            "Negative minimum produces inclusive section upper bound");
        setPalette(23, airPalette.data(), otherPalette.data());
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(number(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "scanUpperY") == 319,
            "Second-layer fluid or other block retains section");
        setPalette(23, nullptr);
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(number(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "scanUpperY") == 319,
            "Unknown primary palette retains section");
        for (int index = 0; index < 24; ++index) setPalette(index, airPalette.data(), airPalette.data());
        blockReads = 0;
        sample = reader.columns(player.actor.data(), client.data(), {{0,4096,0}}, true, false);
        check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "empty" && blockReads == 1,
            "All-air chunk returns empty without cell scan");
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(number(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "scanUpperY") == -65,
            "All-air bound lies below minimum");
        put(chunk.data(), abi::Surface_sectionsEnd, sections.data());
        sample = reader.columns(player.actor.data(), client.data(), {{0,4096,0}}, true, false);
        check(stringField(cJSON_GetArrayItem(member(sample.get(), "columns"), 0), "state") == "empty",
            "Empty native section vector");
        chunkLoaded = false;
        sample = reader.columns(player.actor.data(), client.data(), {{0,0,0}}, false, false);
        check(cJSON_IsNull(cJSON_GetArrayItem(member(sample.get(), "columns"), 0)), "Unloaded chunk keeps null column");

        Player observer;
        Component owner;
        const size_t ownerIndex = observer.components.size() - 1;
        unsigned char* ownerRecord = observer.records.data() + ownerIndex * abi::ActorRegistry_recordBytes;
        put(ownerRecord, abi::ActorRegistry_recordHashOffset, abi::ActorComponent_ownerHash);
        put(ownerRecord, abi::ActorRegistry_recordStorageOffset, owner.storage.data());
        constexpr uint32_t remoteEntity = 8;
        owner.sparse[remoteEntity] = 0;
        put(owner.row.data(), 0, aimedActor.data());
        observer.components[0].sparse[remoteEntity] = 1;
        put(observer.components[0].row.data(), sizeof(Shape),
            Shape{{-0.5f, 64, -16.5f}, {0.5f, 65.5f, -15.5f}, 1.0f, 1.5f});
        put(observer.components[4].row.data(), 0, int64_t{21});
        put(observer.components[5].row.data(), 0, uint64_t{22});

        std::array<unsigned char, 48> entry{};
        std::array<const void*, 1> sentinel{entry.data()};
        std::array<const void*, 1> buckets{sentinel.data()};
        unsigned char* map = dimension.data() + abi::Dimension_uidMapOffset;
        put(map, actorMap::bucketsOffset, buckets.data());
        put(map, actorMap::bucketCountOffset, buckets.size());
        put(dimension.data(), abi::Dimension_levelOffset, level.data());
        put(entry.data(), actorMap::hashOffset, actorUidHash(23));
        put(entry.data(), actorMap::uidOffset, int64_t{23});
        const uintptr_t registry = reinterpret_cast<uintptr_t>(observer.registry.data());
        put(entry.data(), actorMap::registryOffset, registry - abi::ActorRegistry_weakContextOffset);
        put(entry.data(), actorMap::weakControlOffset, &entry);
        put(entry.data(), actorMap::entityOffset, remoteEntity);
        put(aimedActor.data(), abi::Actor_entityOffset, remoteEntity);
        put(aimedActor.data(), abi::Actor_registryOffset, observer.registry.data());
        put(aimedActor.data(), abi::Actor_levelOffset, level.data());
        aimedNameTag.bytes = {6, 'P', 'i', 'g'};
        health = 16;
        maximumHealth = 20;
        const uint64_t remoteKey = actorMap::remoteKey(aimedActor.data());
        sample = reader.entities(observer.actor.data(), 7, 3, {});
        const cJSON* rows = member(sample.get(), "entities");
        const cJSON* remote = cJSON_GetArrayItem(rows, 1);
        check(cJSON_GetArraySize(rows) == 2 && cJSON_IsFalse(member(remote, "local")) &&
            stringField(remote, "key") == std::to_string(remoteKey) &&
            number(member(member(remote, "bounds"), "max"), "y") == 65.5, "Current-dimension remote entity snapshot");
        sample = reader.entities(observer.actor.data(), 7, 7, remoteKey);
        check(stringField(member(sample.get(), "entity"), "nameTag") == "Pig", "Refresh copies matching actor name");
        const std::array<uint64_t, 1> tracked{remoteKey};
        reader.trackEntities(observer.actor.data(), 7, tracked);
        const std::vector<PlayerEnvironment::EntityAnchor> anchors = reader.entityAnchors(7);
        check(anchors.size() == 1 && anchors.front().key == remoteKey && anchors.front().point[1] == position.y &&
            reader.entityAnchors(8).empty(), "Game-thread entity anchors are copied and scoped to their world");
        put(aimedActor.data(), abi::Actor_removedOffset, uint8_t{1});
        sample = reader.entities(observer.actor.data(), 7, 3, remoteKey);
        check(cJSON_IsNull(member(sample.get(), "entity")), "Removed actor handle expires");
        put(aimedActor.data(), abi::Actor_removedOffset, uint8_t{0});
        owner.sparse[remoteEntity] = 1u << 20;
        sample = reader.entities(observer.actor.data(), 7, 3, remoteKey);
        check(cJSON_IsNull(member(sample.get(), "entity")), "Recycled actor context does not satisfy the old key");
        reader.trackEntities(observer.actor.data(), 7, tracked);
        check(reader.entityAnchors(7).empty(), "Removed entity anchors are replaced");
        std::cout << "PASS " << checks << " player environment checks\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
