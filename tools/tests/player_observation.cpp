#include "game/PlayerObservation.h"
#include "game/ActorComponents.h"
#include "game/generated/Layout.h"
#include <array>
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
unsigned checks = 0, resolutions = 0;
bool relationships = true;
std::array<float, 2> angles{12.5f, -45};
std::array<unsigned char, 8192> options{};
void* currentOptions = options.data();
std::array<const unsigned char*, 3> effects{};

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
    ++checks;
}
double numberField(const cJSON* object, const char* name) {
    return cJSON_GetObjectItemCaseSensitive(object, name)->valuedouble;
}
template<class T> void put(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
const float* readAngles(void*) { return angles.data(); }
const void* readEffects(void*) { return effects.data(); }
const void* readOptions(void*) { return currentOptions; }
bool readSneaking(const void* input) { return (field<uint32_t>(input, 0) & 1U) != 0; }
void* readDimension(void* actor) { return field<void*>(actor, 0x240); }
const float* readPosition(void* actor) { return field<const float*>(actor, 0x288); }

struct SceneOwner {
    void* object = nullptr;
    void* control = nullptr;
    ~SceneOwner() {}
};
struct StackBorrow { void* alive; void* control; void* stack; };
std::array<unsigned char, 256> sceneStack{}, scene{}, hudView{};
std::array<unsigned char, 2400> controller{};
std::array<unsigned char, 96> model{};
std::array<unsigned char, 1024> neteaseContext{};
std::array<uintptr_t, 3> netease{};
std::array<unsigned char, 32> hideOption{}, renderOption{}, overrideOption{};
std::array<unsigned char, abi::Hud_optionOverrideOffset + 8> overrideParent{};
uint8_t sceneAlive = 1;
unsigned sceneReleases = 0;
void* currentScene = scene.data();
StackBorrow readStack(void*, uint32_t) { return {&sceneAlive, &sceneStack, sceneStack.data()}; }
SceneOwner readTop(void*, uint32_t) { return {currentScene, currentScene ? &scene : nullptr}; }
void releaseScene(void*) { ++sceneReleases; }
std::array<unsigned char, 32> mode{};
void* currentMode = mode.data();
void* readGameMode(void*) { return currentMode; }
float progress = 0, range = 5.5f;
float readProgress(void*) { return progress; }
float readRange(void*) { return range; }
bool isUsing = false;
int32_t remainingTicks = 12, maximumTicks = 32;
bool readUsing(void*) { return isUsing; }
int32_t readRemaining(void*) { return remainingTicks; }
int32_t readMaximum(void*, void*) { return maximumTicks; }
std::array<unsigned char, 32> identifier{};
const void* readIdentifier(void*) { return identifier.data(); }

struct Actor {
    std::array<unsigned char, 0x450> actor{};
    std::array<unsigned char, 32> record{};
    std::array<unsigned char, 96> storage{};
    std::array<unsigned char, 96> registry{};
    std::array<size_t, 1> buckets{0};
    std::array<uint32_t, 2048> page{};
    std::array<const uint32_t*, 1> pages{page.data()};
    Actor() {
        put(actor.data(), abi::Actor_registryOffset, registry.data());
        put(actor.data(), abi::Actor_entityOffset, uint32_t{7});
        put(registry.data(), abi::ActorRegistry_bucketsOffset, buckets.data());
        put(registry.data(), abi::ActorRegistry_bucketsEndOffset, buckets.data() + 1);
        put(registry.data(), abi::ActorRegistry_recordsOffset, record.data());
        put(record.data(), 0, SIZE_MAX);
        put(record.data(), abi::ActorRegistry_recordHashOffset, abi::ActorComponent_mobEffectsHash);
        put(record.data(), abi::ActorRegistry_recordStorageOffset, storage.data());
        put(storage.data(), abi::ActorStorage_sparseOffset, pages.data());
        put(storage.data(), abi::ActorStorage_sparseEndOffset, pages.data() + 1);
        page.fill(UINT32_MAX);
    }
};

struct ComponentStorage {
    std::array<unsigned char, 96> storage{};
    std::array<uint32_t, 2048> sparse{};
    std::array<const uint32_t*, 1> sparsePages{sparse.data()};
    std::array<unsigned char, 0x88> row{};
    std::array<const unsigned char*, 1> densePages{row.data()};
    ComponentStorage() {
        sparse.fill(UINT32_MAX);
        put(storage.data(), abi::ActorStorage_sparseOffset, sparsePages.data());
        put(storage.data(), abi::ActorStorage_sparseEndOffset, sparsePages.data() + 1);
        put(storage.data(), abi::ActorStorage_denseOffset, densePages.data());
    }
};

struct TargetWorld {
    std::array<unsigned char, 0x450> player{}, target{};
    std::array<unsigned char, 0x1d0> dimension{};
    std::array<unsigned char, 0x100> weakRegistry{};
    void* registry = weakRegistry.data() + abi::ActorRegistry_weakContextOffset;
    std::array<unsigned char, 96> records{};
    std::array<size_t, 1> registryBuckets{0};
    std::array<unsigned char, 48> node{};
    const void* firstNode = node.data();
    std::array<const void*, 1> uidBuckets{&firstNode};
    std::array<float, 3> coordinates{1.5f, 64, -20};
    ComponentStorage owner, passenger, definition;
    int64_t uid = 12345;
    TargetWorld() {
        put(player.data(), abi::Actor_registryOffset, registry);
        put(player.data(), abi::Actor_entityOffset, uint32_t{7});
        put(player.data(), abi::Player_fishingHookUidOffset, uid);
        put(player.data(), 0x240, dimension.data());
        put(target.data(), 0, uintptr_t{0x8100});
        put(target.data(), abi::Actor_registryOffset, registry);
        put(target.data(), abi::Actor_entityOffset, uint32_t{9});
        put(target.data(), abi::Actor_levelOffset, this);
        put(target.data(), 0x240, dimension.data());
        put(target.data(), 0x288, coordinates.data());
        put(dimension.data(), abi::Dimension_levelOffset, this);
        put(dimension.data(), abi::Dimension_uidMapOffset, uidBuckets.data());
        put(dimension.data(), abi::Dimension_uidMapOffset + 8, size_t{1});
        put(node.data(), 8, actorUidHash(uid));
        put(node.data(), 16, uid);
        put(node.data(), 24, weakRegistry.data());
        put(node.data(), 32, this);
        put(node.data(), 40, uint32_t{9});
        put(registry, abi::ActorRegistry_bucketsOffset, registryBuckets.data());
        put(registry, abi::ActorRegistry_bucketsEndOffset, registryBuckets.data() + 1);
        put(registry, abi::ActorRegistry_recordsOffset, records.data());
        const uint32_t hashes[] = {abi::ActorComponent_ownerHash, abi::ActorComponent_passengerHash, abi::ActorComponent_definitionHash};
        const ComponentStorage* storages[] = {&owner, &passenger, &definition};
        for (size_t index = 0; index < 3; ++index) {
            auto* record = records.data() + index * abi::ActorRegistry_recordBytes;
            put(record, 0, index == 2 ? SIZE_MAX : index + 1);
            put(record, abi::ActorRegistry_recordHashOffset, hashes[index]);
            put(record, abi::ActorRegistry_recordStorageOffset, storages[index]->storage.data());
        }
        owner.sparse[9] = 0;
        passenger.sparse[7] = 0;
        definition.sparse[9] = 0;
        put(owner.row.data(), 0, target.data());
        put(passenger.row.data(), 0, uint32_t{9});
        put(passenger.row.data(), 8, uid);
        const std::string name = "minecraft:pig";
        definition.row[abi::AutoBreed_definitionNameOffset] = name.size() * 2;
        std::memcpy(definition.row.data() + abi::AutoBreed_definitionNameOffset + 1, name.data(), name.size());
    }
};
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    ++resolutions;
    if (name == "Actor_getCurrentRotation") return reinterpret_cast<uintptr_t>(readAngles);
    if (name == "Actor_getAllEffects") return reinterpret_cast<uintptr_t>(readEffects);
    if (name == "ClientInstance_getFreeCameraOptions") return reinterpret_cast<uintptr_t>(readOptions);
    if (name == "Options_getFreeCameraPerspective") return 0x1000;
    if (name == "Actor_effectsComponentLookup") return 0x2000;
    if (name == "Actor_activeEffectsSaveWitness") return 0x3000;
    if (name == "MobEffectInstance_saveWitness") return 0x4000;
    if (name == "MobEffectInstance_showParticlesSaveWitness") return 0x4000 + 600;
    if (name == "NavigationMoveInput_componentWitness") return 0x5000;
    if (name == "NavigationMoveInput_setAxes") return 0x5100;
    if (name == "NavigationMoveInput_isSneaking") return reinterpret_cast<uintptr_t>(readSneaking);
    if (name == "NavigationMoveInput_setLock") return 0x5200;
    if (name == "NavigationMoveInput_setMode") return 0x5300;
    if (name == "NavigationMoveInput_setSneaking") return 0x5400;
    if (name == "NavigationMoveInput_bitset32SetterWitness") return 0x5500;
    if (name == "NavigationMoveInput_bitset16SetterWitness") return 0x5600;
    if (name == "NavigationMoveInput_bitset32GetterWitness") return 0x5700;
    if (name == "Dimension_motionFetchActorWitness") return 0x6000;
    if (name == "EntityContext_motionWeakLockWitness") return 0x7000;
    if (name == "Actor_motionFromContextWitness") return 0x7100;
    if (name == "ActorOwner_motionGetWitness") return 0x7200;
    if (name == "Actor_getDimension") return reinterpret_cast<uintptr_t>(readDimension);
    if (name == "Actor_getPositionRef") return reinterpret_cast<uintptr_t>(readPosition);
    if (name == "Actor_motionIsRidingWitness") return 0x7300;
    if (name == "Actor_motionPassengerWitness") return 0x7400;
    if (name == "Passenger_motionEmptyReferenceWitness") return 0x7600;
    if (name == "Actor_getDefinitionIdentifierComponent") return 0x7700;
    if (name == "ActorDefinitionIdentifierComponent_getCanonicalName") return 0x7800;
    if (name == "FishingHook_fishingAddressPoint") return 0x8100;
    if (name == "FishingHook_handleEntityEventWitness") return 0x8200;
    if (name == "Player_fishingUidWitness") return 0x8300;
    const std::pair<const char*, uintptr_t> added[] = {
        {"ChestPager_visibleStackGet", reinterpret_cast<uintptr_t>(readStack)},
        {"ChestPager_visibleStackTop", reinterpret_cast<uintptr_t>(readTop)},
        {"ChestPager_releaseScene", reinterpret_cast<uintptr_t>(releaseScene)},
        {"ChestPager_sceneTable", 0x9000}, {"HudScreenController_vtableAddressPoint", 0x9100},
        {"ClientInstanceScreenModel_vtableAddressPoint", 0x9200}, {"AtlasHud_boolOptionAddressPoint", 0x9300},
        {"AtlasHud_neteaseState", reinterpret_cast<uintptr_t>(netease.data())},
        {"ChestPager_visibleClientTable", 0xa000}, {"ChestPager_visibleStackTable", 0xb000},
        {"Options_freeCameraAddressPoint", 0xc000}, {"AtlasHud_hideOption", 0xd000},
        {"AtlasHud_boolOptionRead", 0xd200}, {"AtlasHud_visibilityBinding", 0xe000 + abi::Hud_bindingDelta},
        {"AtlasHud_optionLookupBody", 0xd300}, {"Player_getGameMode", reinterpret_cast<uintptr_t>(readGameMode)},
        {"GameMode_getDestroyProgress", reinterpret_cast<uintptr_t>(readProgress)},
        {"NavigationFood_isUsing", reinterpret_cast<uintptr_t>(readUsing)},
        {"LocalPlayer_getRemainingUseTicks", reinterpret_cast<uintptr_t>(readRemaining)},
        {"ItemStack_getIdentifierRef", reinterpret_cast<uintptr_t>(readIdentifier)},
        {"Trajectory_maximumUse", reinterpret_cast<uintptr_t>(readMaximum)},
        {"NavigationFood_releaseSdkWitness", 0xf000}, {"NavigationFood_useStackEmpty", 0xf100},
        {"ChestPager_pickRange", reinterpret_cast<uintptr_t>(readRange)},
        {"ChestPager_pickModeAdapter", 0xf200}, {"ChestPager_gameModeRange", 0xf300},
        {"NavigationFood_gameModeTable", 0x10000}, {"AutoBreed_survivalTable", 0x11000}
    };
    for (const auto& [key, address] : added) if (name == key) return address;
    throw std::runtime_error("Unexpected dependency " + name);
}
uintptr_t Image::branch(uintptr_t instruction, bool) const {
    if (!relationships) return 0;
    if (instruction == reinterpret_cast<uintptr_t>(readEffects)) return 0x2000;
    if (instruction == 0x3000 + 1260) return reinterpret_cast<uintptr_t>(readEffects);
    if (instruction == 0x3000 + 1324) return 0x4000;
    if (instruction == 0x5200 + 8) return 0x5600;
    if (instruction == 0x5300 + 28 || instruction == 0x5400 + 12) return 0x5500;
    if (instruction == reinterpret_cast<uintptr_t>(readSneaking) + 4) return 0x5700;
    if (instruction == 0x6000 + 83 * 4 || instruction == 0x6000 + 105 * 4) return 0x7000;
    if (instruction == 0x6000 + 90 * 4 || instruction == 0x6000 + 112 * 4) return 0x7100;
    if (instruction == 0x7100 + 53 * 4) return 0x7200;
    if (instruction == 0x7300 + 4 * 4) return 0x7400;
    if (instruction == 0x7400 + 53 * 4) return 0x7600;
    if (instruction == 0x7800 + 4) return 0x7900;
    if (instruction == 0xd000 + 0xa8 || instruction == 0xd000 + 0xd0) return 0xd200;
    if (instruction == 0xd400) return 0xd300;
    if (instruction == 0xf000 + 0x24) return reinterpret_cast<uintptr_t>(readUsing);
    if (instruction == reinterpret_cast<uintptr_t>(readUsing) + 0xc) return 0xf100;
    if (instruction == reinterpret_cast<uintptr_t>(readRange) + 0x30 ||
        instruction == reinterpret_cast<uintptr_t>(readRange) + 0xa0) return 0xf200;
    if (instruction == reinterpret_cast<uintptr_t>(readRange) + 0x60 ||
        instruction == reinterpret_cast<uintptr_t>(readRange) + 0x84) return reinterpret_cast<uintptr_t>(readGameMode);
    throw std::runtime_error("Unexpected witness");
}
uint32_t Image::instruction(uintptr_t address) const {
    if (address == 0x7900) return 0x91002000U;
    if (address == 0x7904) return 0xd65f03c0U;
    throw std::runtime_error("Unexpected instruction");
}
uintptr_t Image::pointer(uintptr_t address) const {
    if (address == 0x8100 + 75 * 8) return 0x8200;
    if (address == 0xa000 + abi::Hud_clientStackSlot * 8) return reinterpret_cast<uintptr_t>(readStack);
    if (address == 0xb000 + abi::Hud_stackTopSlot * 8) return reinterpret_cast<uintptr_t>(readTop);
    if (address == 0xa000 + abi::ClientInstance_freeCameraOptionsVirtualSlot * 8) return reinterpret_cast<uintptr_t>(readOptions);
    if (address == 0xc000 + abi::Hud_hideOptionSlot * 8) return 0xd000;
    if (address == 0x9100 + abi::Hud_bindingSlot * 8) return 0xe000;
    if (address == 0xc000 + 2 * 8) return 0xd400;
    if (address == 0x10000 + abi::InteractionRange_gameModeSlot * 8 ||
        address == 0x11000 + abi::InteractionRange_gameModeSlot * 8) return 0xf300;
    throw std::runtime_error("Unexpected pointer");
}
}

int main() {
    try {
        Signatures signatures({});
        PlayerObservation reader;
        check(!reader.ready() && !reader.sample(PlayerObservation::Kind::View, nullptr, nullptr), "Uninstalled reader unavailable");
        relationships = false;
        try { reader.install(signatures); throw std::runtime_error("Changed layout accepted"); }
        catch (const Error& error) { check(error.code == "game_signature", "Changed relationship rejected at installation"); }
        check(reader.ready(PlayerObservation::Kind::View) && !reader.ready(PlayerObservation::Kind::Effects),
            "Independent view remains available when effects dependency fails");
        relationships = true;
        reader.install(signatures);
        const auto count = resolutions;
        reader.install(signatures);
        check(reader.ready() && resolutions == count, "One initialization");
        const auto view = reader.sample(PlayerObservation::Kind::View, nullptr, nullptr);
        check(numberField(view.get(), "pitch") == 12.5 && numberField(view.get(), "yaw") == -45, "View JSON");
        constexpr const char* modes[] = {"firstPerson", "thirdPersonBack", "thirdPersonFront"};
        for (int32_t mode = 0; mode < 3; ++mode) {
            put(options.data(), abi::CameraPerspective_valueOffset, mode);
            const auto sample = reader.sample(PlayerObservation::Kind::Perspective, nullptr, nullptr);
            check(stringField(sample.get(), "perspective") == modes[mode] && numberField(sample.get(), "code") == mode, "Perspective modes");
        }
        put(options.data(), abi::CameraPerspective_valueOffset, int32_t{8});
        auto perspective = reader.sample(PlayerObservation::Kind::Perspective, nullptr, nullptr);
        check(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(perspective.get(), "perspective")) &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(perspective.get(), "code")), "Unknown perspective");
        currentOptions = nullptr;
        perspective = reader.sample(PlayerObservation::Kind::Perspective, nullptr, nullptr);
        check(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(perspective.get(), "code")), "Options absent during lifecycle");

        Actor player;
        auto sample = reader.sample(PlayerObservation::Kind::Effects, player.actor.data(), nullptr);
        check(stringField(sample.get(), "state") == "known" &&
            cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(sample.get(), "effects")) == 0, "Missing component gives empty list");
        player.page[7] = 0;
        std::array<unsigned char, abi::PlayerEffects_recordBytes * 4> records{};
        effects = {records.data(), records.data() + records.size(), records.data() + records.size()};
        auto* row = records.data();
        put(row, 8, int32_t{16}); put(row, 12, int32_t{400}); put(row, 40, int32_t{4});
        put(row, 16, int32_t{100}); put(row, 20, uint8_t{1});
        put(row, 32, int32_t{-1}); put(row, 36, uint8_t{1});
        put(row, 44, uint8_t{1}); put(row, 46, uint8_t{0}); put(row, 47, uint8_t{2});
        row += abi::PlayerEffects_recordBytes;
        put(row, 8, int32_t{3}); // Zero-duration record is omitted.
        row += abi::PlayerEffects_recordBytes;
        put(row, 12, int32_t{20}); // Zero-id record is omitted.
        row += abi::PlayerEffects_recordBytes;
        put(row, 8, int32_t{5}); put(row, 12, int32_t{-1}); put(row, 40, int32_t{-1});
        sample = reader.sample(PlayerObservation::Kind::Effects, player.actor.data(), nullptr);
        const auto rows = cJSON_GetObjectItemCaseSensitive(sample.get(), "effects");
        check(cJSON_GetArraySize(rows) == 2, "Inactive effects omitted");
        const auto first = cJSON_GetArrayItem(rows, 0);
        check(numberField(first, "id") == 16 && numberField(first, "durationTicks") == 400 &&
            numberField(first, "amplifier") == 4, "Effect numbers");
        check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(first, "screenTextureAnimation")) &&
            cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(first, "ambient")) &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(first, "showParticles")), "Optional boolean contract");
        const auto difficulties = cJSON_GetObjectItemCaseSensitive(first, "durationByDifficultyTicks");
        check(numberField(difficulties, "easy") == 100 && numberField(difficulties, "normal") == 400 &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(difficulties, "hard")), "Difficulty override and inherited duration");
        const auto last = cJSON_GetArrayItem(rows, 1);
        check(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(last, "durationTicks")) &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(last, "amplifier")), "Infinite or unavailable negative values");
        put(player.record.data(), abi::ActorRegistry_recordHashOffset, abi::ActorComponent_movementInputHash);
        player.page[7] = 0x40000;
        check(!reader.sample(PlayerObservation::Kind::Movement, player.actor.data(), nullptr), "Recycled entity has no movement input");
        std::array<unsigned char, abi::MovementInput_recordBytes * 128> input{};
        std::array<const unsigned char*, 2> dense{nullptr, input.data()};
        put(player.storage.data(), abi::ActorStorage_denseOffset, dense.data());
        player.page[7] = 130;
        auto* component = input.data() + abi::MovementInput_recordBytes * 2;
        put(component, 0, uint32_t{1});
        put(component, abi::MovementInput_axesOffset, 0.5f);
        put(component, abi::MovementInput_axesOffset + 4, -0.25f);
        put(component, abi::MovementInput_requestsOffset, uint32_t{0x101});
        put(component, abi::MovementInput_lockOffset, uint16_t{0x40});
        sample = reader.sample(PlayerObservation::Kind::Movement, player.actor.data(), nullptr);
        check(numberField(sample.get(), "x") == 0.5 && numberField(sample.get(), "z") == -0.25, "Dense component page and row addressing");
        for (const auto* flag : {"sneaking", "sneakRequested", "sprintRequested", "movementLocked", "manualMovement"})
            check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(sample.get(), flag)), "Movement input flags");
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(sample.get(), "navigationOwnsMovement")), "No navigation writer installed");
        put(component, abi::MovementInput_requestsOffset, uint32_t{0});
        put(component, abi::MovementInput_axesOffset, 0.025f);
        put(component, abi::MovementInput_axesOffset + 4, 0.0f);
        sample = reader.sample(PlayerObservation::Kind::Movement, player.actor.data(), nullptr);
        check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(sample.get(), "manualMovement")), "Movement threshold matches old contract");
        TargetWorld world;
        auto mount = [&] { return reader.sample(PlayerObservation::Kind::Mount, world.player.data(), nullptr); };
        auto floating = [&] { return reader.sample(PlayerObservation::Kind::FishingFloat, world.player.data(), nullptr); };
        check(actorUidHash(0) == 0x28cd94bfdeULL && actorUidHash(-1) == 0x29cd94bf9eULL, "Signed UID hashing");
        sample = mount();
        auto* mounted = cJSON_GetObjectItemCaseSensitive(sample.get(), "mount");
        check(stringField(sample.get(), "state") == "mounted" && stringField(mounted, "identifier") == "minecraft:pig", "Mount identifier");
        check(numberField(cJSON_GetObjectItemCaseSensitive(mounted, "position"), "y") == 64, "Mount position copied");
        sample = floating();
        check(stringField(sample.get(), "state") == "present" &&
            numberField(cJSON_GetObjectItemCaseSensitive(sample.get(), "position"), "x") == 1.5, "Fishing float position");
        world.coordinates[0] = 900;
        check(numberField(cJSON_GetObjectItemCaseSensitive(sample.get(), "position"), "x") == 1.5, "Query retains copied values");
        put(world.target.data(), 0x240, world.player.data());
        sample = floating();
        check(stringField(sample.get(), "state") == "present" &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(sample.get(), "position")), "Cross dimension float position unavailable");
        put(world.target.data(), 0x240, world.dimension.data());
        put(world.target.data(), 0, uintptr_t{0x1111});
        check(stringField(floating().get(), "state") == "unknown", "Float type identity");
        put(world.target.data(), 0, uintptr_t{0x8100});
        put(world.player.data(), abi::Player_fishingHookUidOffset, int64_t{-1});
        check(stringField(floating().get(), "state") == "none", "No fishing UID");
        put(world.player.data(), abi::Player_fishingHookUidOffset, world.uid);
        world.passenger.sparse[7] = UINT32_MAX;
        check(stringField(mount().get(), "state") == "notRiding", "Absent passenger component");
        world.passenger.sparse[7] = 0;
        put(world.passenger.row.data(), 0, uint32_t{0x3ffff});
        check(stringField(mount().get(), "state") == "notRiding", "Empty passenger reference");
        put(world.passenger.row.data(), 0, uint32_t{9});
        world.owner.sparse[9] = 0x40000;
        check(stringField(mount().get(), "state") == "unknown", "Recycled target entity");
        world.owner.sparse[9] = 0;
        put(world.node.data(), 24, world.player.data());
        check(stringField(floating().get(), "state") == "unknown", "Foreign weak registry");
        put(world.node.data(), 24, world.weakRegistry.data());
        put(world.target.data(), abi::Actor_removedOffset, uint8_t{1});
        check(stringField(mount().get(), "state") == "unknown", "Removed target entity");
        put(world.target.data(), abi::Actor_removedOffset, uint8_t{0});
        put(world.target.data(), abi::Actor_levelOffset, world.target.data());
        check(stringField(floating().get(), "state") == "unknown", "Foreign world target");
        put(world.target.data(), abi::Actor_levelOffset, &world);
        world.definition.row[abi::AutoBreed_definitionNameOffset + 1] = 'M';
        sample = mount();
        mounted = cJSON_GetObjectItemCaseSensitive(sample.get(), "mount");
        check(stringField(sample.get(), "state") == "mounted" &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(mounted, "identifier")), "Noncanonical mount name unavailable");
        world.uidBuckets[0] = nullptr;
        check(stringField(floating().get(), "state") == "unknown", "Unindexed float");
        std::array<unsigned char, 5500> samplePlayer{};
        auto mining = [&] { return reader.sample(PlayerObservation::Kind::Mining, samplePlayer.data(), nullptr); };
        check(stringField(mining().get(), "state") == "idle", "Idle mining state");
        progress = 0.5f;
        sample = mining();
        check(stringField(sample.get(), "state") == "settling" && numberField(sample.get(), "progress") == 0.5 &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(sample.get(), "target")), "Settling has no mining target");
        put(samplePlayer.data(), abi::NavigationMining_playerFlagOffset, uint8_t{1});
        put(mode.data(), abi::NavigationMining_modeTargetOffset, int32_t{12});
        put(mode.data(), abi::NavigationMining_modeTargetOffset + 4, int32_t{-64});
        put(mode.data(), abi::NavigationMining_modeTargetOffset + 8, int32_t{-30});
        sample = mining();
        const auto* target = cJSON_GetObjectItemCaseSensitive(sample.get(), "target");
        check(stringField(sample.get(), "state") == "mining" && numberField(target, "x") == 12 &&
            numberField(target, "y") == -64 && numberField(target, "z") == -30, "Mining target coordinates");
        check(numberField(reader.sample(PlayerObservation::Kind::InteractionRange, samplePlayer.data(), nullptr).get(), "range") == range,
            "Native interaction range");
        currentMode = nullptr;
        sample = mining();
        check(stringField(sample.get(), "state") == "unknown" && cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(sample.get(), "progress")),
            "Missing game mode mining state");
        check(!reader.sample(PlayerObservation::Kind::InteractionRange, samplePlayer.data(), nullptr), "Missing game mode has no range");
        currentMode = mode.data();

        auto itemUse = [&] { return reader.sample(PlayerObservation::Kind::ItemUse, samplePlayer.data(), nullptr); };
        check(encode(itemUse().get()) == R"({"state":"idle","itemId":null,"remainingTicks":null,"maximumTicks":null,"elapsedTicks":null})",
            "Idle item use JSON");
        std::array<uintptr_t, 7> itemTable{};
        itemTable[abi::Trajectory_maximumUseSlot] = reinterpret_cast<uintptr_t>(readMaximum);
        void* item = itemTable.data();
        void* itemObject = &item;
        put(samplePlayer.data(), abi::NavigationFood_useStackOffset + 8, &itemObject);
        const std::string itemName = "minecraft:bow";
        identifier[8] = itemName.size() * 2;
        std::memcpy(identifier.data() + 9, itemName.data(), itemName.size());
        isUsing = true;
        sample = itemUse();
        check(stringField(sample.get(), "state") == "using" && stringField(sample.get(), "itemId") == itemName &&
            numberField(sample.get(), "remainingTicks") == 12 && numberField(sample.get(), "maximumTicks") == 32 &&
            numberField(sample.get(), "elapsedTicks") == 20 && cJSON_GetArraySize(sample.get()) == 5,
            "Item use detail JSON has unique fields");
        itemTable[abi::Trajectory_maximumUseSlot] = 0;
        sample = itemUse();
        check(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(sample.get(), "maximumTicks")) &&
            cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(sample.get(), "elapsedTicks")), "Other item subclass has no maximum");
        remainingTicks = 72001;
        check(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(itemUse().get(), "remainingTicks")), "Legacy use counter range");
        put(samplePlayer.data(), abi::NavigationFood_useStackOffset + 8, static_cast<void*>(nullptr));
        check(stringField(itemUse().get(), "state") == "using", "Use state survives absent item details");

        auto hudState = [&] { return reader.sample(PlayerObservation::Kind::Hud, nullptr, samplePlayer.data()); };
        currentOptions = options.data();
        put(sceneStack.data(), abi::Hud_stackCountsOffset, uint32_t{1});
        put(scene.data(), 0, uintptr_t{0x9000});
        put(scene.data(), abi::Hud_sceneViewOffset, hudView.data());
        put(hudView.data(), abi::Hud_viewControllerOffset, controller.data());
        put(controller.data(), 0, uintptr_t{0x9100});
        put(controller.data(), abi::Hud_controllerModelOffset, model.data());
        put(model.data(), 0, uintptr_t{0x9200});
        put(model.data(), abi::Hud_modelClientOffset, samplePlayer.data());
        netease = {reinterpret_cast<uintptr_t>(&sceneAlive), 0, reinterpret_cast<uintptr_t>(neteaseContext.data())};
        put(hideOption.data(), 0, uintptr_t{0x9300});
        put(renderOption.data(), 0, uintptr_t{0x9300});
        put(options.data(), abi::Hud_optionArrayOffset + abi::Hud_hideOptionId * 8, hideOption.data());
        put(options.data(), abi::Hud_optionArrayOffset + abi::Hud_disableRenderOptionId * 8, renderOption.data());
        const auto beforeRelease = sceneReleases;
        check(stringField(hudState().get(), "state") == "visible", "Visible HUD");
        check(sceneReleases == beforeRelease + 2, "HUD borrows release both native owners");
        put(hideOption.data(), abi::Hud_optionValueOffset, uint8_t{1});
        check(stringField(hudState().get(), "state") == "hiddenByOption", "HUD hidden option");
        put(hideOption.data(), abi::Hud_optionParentOffset, overrideParent.data());
        put(overrideParent.data(), abi::Hud_optionOverrideOffset, overrideOption.data());
        put(overrideOption.data(), 0, uintptr_t{0x9300});
        check(stringField(hudState().get(), "state") == "visible", "HUD option follows parent override");
        put(neteaseContext.data(), abi::Hud_neteaseHiddenOffset, uint8_t{1});
        check(stringField(hudState().get(), "state") == "hiddenByOption", "NetEase HUD flag");
        put(neteaseContext.data(), abi::Hud_neteaseHiddenOffset, uint8_t{0});
        put(scene.data(), 0, uintptr_t{0x9999});
        check(stringField(hudState().get(), "state") == "covered", "Other screen covers HUD");
        put(sceneStack.data(), abi::Hud_stackCountsOffset + 4, uint32_t{1});
        check(stringField(hudState().get(), "state") == "unknown", "Pending screen transition");
        put(sceneStack.data(), abi::Hud_stackCountsOffset + 4, uint32_t{0});
        currentScene = nullptr;
        const auto noTopRelease = sceneReleases;
        check(stringField(hudState().get(), "state") == "unknown" && sceneReleases == noTopRelease + 1,
            "Empty top releases only stack owner");
        sceneAlive = 0;
        check(stringField(hudState().get(), "state") == "unknown", "Expired stack lifetime");
        check(resolutions == count, "Sampling reuses initialized ABI");
        std::cout << "PASS " << checks << " player observation checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
