#include "core/Json.h"
#include "game/EngineTypes.h"
#include "game/HookManager.h"
#include "game/Signatures.h"
#include "game/generated/Layout.h"
#include "platform/crypto/Crypto.h"
#include <chrono>
#include <mutex>
#include <optional>
#include <iostream>
#define private public
#include "game/WorldSession.h"
#undef private

using namespace infinite;
using namespace infinite::game;

namespace {
unsigned checks = 0;
WorldSession* current = nullptr;
uint64_t before = 0;
int receiveResult = 0;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
EngineString text(std::string_view value) {
    EngineString result;
    if (value.size() < 23) {
        result.bytes[0] = static_cast<unsigned char>(value.size() << 1U);
        std::memcpy(result.bytes.data() + 1, value.data(), value.size());
    } else {
        result.bytes[0] = 1;
        const auto size = value.size();
        const auto* data = value.data();
        std::memcpy(result.bytes.data() + 8, &size, sizeof(size));
        std::memcpy(result.bytes.data() + 16, &data, sizeof(data));
    }
    return result;
}
uintptr_t open(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3, uintptr_t a4,
    uintptr_t a5, uintptr_t a6, uintptr_t a7, uintptr_t a8) {
    check(current->revision() == before + 1, "Bootstrap invalidates the world before the native call");
    check(std::array{a0, a1, a2, a3, a4, a5, a6, a7, a8} ==
        std::array<uintptr_t, 9>{1, 2, 3, 4, 5, 6, 7, 8, 9}, "Bootstrap forwards every native argument");
    return 99;
}
uintptr_t identify(uintptr_t level, uintptr_t identity) {
    check(current->revision() == before, "Identity changes publish after the native setter");
    check(level == 10 && identity == 20, "Identity setter forwards native arguments");
    return 30;
}
int receive(void* connection, EngineString& packet, void* sender, uint64_t context) {
    check(connection == current && sender == &before && context == 42, "Receive forwards native arguments");
    packet = text("\x0b");
    return receiveResult;
}

template<class T> void put(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}

struct IdentityFixture;
IdentityFixture* engine = nullptr;
struct IdentityFixture {
    WorldSession world;
    GameClient clients;
    std::array<unsigned char, 4096> game{}, client{}, level{}, otherLevel{};
    std::array<unsigned char, 64> node{}, actor{}, otherActor{}, id{};
    std::array<unsigned char, 80> options{};
    std::array<unsigned char, 856> controller{};
    uint8_t initialized = 1, live = 1;
    int dimension = 0;
    void* player = actor.data();
    void* currentLevel = level.data();
    std::string localPath = "/data/games/com.mojang/minecraftWorlds/save";
    bool reportPath = true, reportLevel = true, bootstrapSuccess = true;

    static void* getPlayer(void*) { return engine->player; }
    static void* getLevel(void*) { return engine->currentLevel; }
    static void* getDimension(void*) { return &engine->dimension; }
    static int getDimensionId(void* value) { return *static_cast<int*>(value); }
    static void* getGame(uintptr_t) { return engine->game.data(); }
    static EngineString getPath(uintptr_t) { return text(engine->localPath); }
    static uintptr_t setIdentity(uintptr_t level, uintptr_t identity) {
        put(reinterpret_cast<void*>(level), abi::WorldIdentity_levelIdOffset,
            field<EngineString>(reinterpret_cast<void*>(identity), 0));
        return 7;
    }
    static uintptr_t bootstrap(uintptr_t id, uintptr_t, uintptr_t, uintptr_t, uintptr_t,
        uintptr_t, uintptr_t, uintptr_t, uintptr_t) {
        if (engine->reportPath) engine->world.path(id);
        if (engine->reportLevel) engine->world.identify(reinterpret_cast<uintptr_t>(engine->currentLevel), id);
        return engine->bootstrapSuccess ? 99 : 0;
    }

    IdentityFixture() {
        engine = this;
        clients.primaryTreeOffset = 128;
        clients.localPlayer = reinterpret_cast<uintptr_t>(getPlayer);
        clients.nativeLevel = reinterpret_cast<uintptr_t>(getLevel);
        put(game.data(), clients.primaryTreeOffset, node.data());
        put(node.data(), abi::WorldRemote_nodeOwnerOffset, client.data());
        put(client.data(), abi::WorldRemote_ownerClientOffset, &live);
        put(id.data(), 0, text("save"));
        id[24] = 1;
        put(controller.data(), abi::WorldRemote_kindOffset, 0);
        world.clients = &clients;
        world.actorLevel = reinterpret_cast<uintptr_t>(getLevel);
        world.actorDimension = reinterpret_cast<uintptr_t>(getDimension);
        world.dimensionId = reinterpret_cast<uintptr_t>(getDimensionId);
        world.controller = reinterpret_cast<uintptr_t>(controller.data());
        world.controllerGuard = reinterpret_cast<uintptr_t>(&initialized);
        world.gameContext = reinterpret_cast<uintptr_t>(getGame);
        world.openOriginal = reinterpret_cast<void*>(bootstrap);
        world.pathOriginal = reinterpret_cast<void*>(getPath);
        world.identityOriginal = reinterpret_cast<void*>(setIdentity);
        world.identityInstalled = true;
    }
    void launch() {
        world.open(reinterpret_cast<uintptr_t>(id.data()), 0, 0, 0, 0, 0, 0,
            reinterpret_cast<uintptr_t>(options.data()), 0);
    }
    void start() { world.received("\x0b", client.data()); }
    std::optional<WorldSession::Snapshot> snapshot() { return world.snapshot(game.data()); }
};

void identityLifecycle() {
    {
        IdentityFixture f;
        f.launch();
        check(!f.snapshot(), "Bootstrap alone cannot identify the current world");
        f.start();
        auto value = f.snapshot();
        const std::string preimage = "infinitecz-native-single-path-v1|4:save|" +
            std::to_string(f.localPath.size()) + ":" + f.localPath;
        check(value && value->worldId == "stable:v1:" + crypto::hex(crypto::sha256(preimage)) + "|0",
            "Local world preserves the legacy stable ID preimage");
        check(value->generation == f.world.revision() && value->player == f.player,
            "Snapshot uses the current revision and borrowed local player");
        const uint64_t generation = value->generation;
        const std::optional<uint64_t> connection = f.world.connectionGeneration(generation);
        check(connection.has_value() && *connection != 0, "StartGame publishes a connection identity");
        check(f.world.matchesConnection(generation, f.client.data()) &&
            !f.world.matchesConnection(generation, f.otherActor.data()), "Only the active connection owns inventory events");
        f.dimension = 1;
        f.world.received("\x3d", f.client.data());
        check(!f.world.matchesConnection(generation, f.client.data()), "A dimension transition expires the previous generation");
        value = f.snapshot();
        check(value && value->dimension == 1 && value->worldId.ends_with("|1"),
            "Confirmed identity carries across its own connection dimension transition");
        check(!f.world.connectionGeneration(generation) && f.world.connectionGeneration(value->generation) == connection,
            "A dimension transition changes the world generation and preserves the live connection identity");
        f.world.received("\x3d", f.otherActor.data());
        check(!f.snapshot(), "A different connection retires the active identity");
        check(!f.world.connectionGeneration(f.world.revision()), "Foreign connection revokes active connection identity");
        f.dimension = 0;
        f.launch();
        f.start();
        const std::optional<WorldSession::Snapshot> reopened = f.snapshot();
        check(reopened && f.world.connectionGeneration(reopened->generation) != connection,
            "Reopening with the same connection address produces a fresh connection identity");
    }
    {
        IdentityFixture f;
        f.reportPath = false;
        f.launch(); f.start();
        check(!f.snapshot(), "Local identity requires the actual path callback");
    }
    {
        IdentityFixture f;
        f.reportLevel = false;
        f.launch(); f.start();
        check(!f.snapshot(), "Local identity requires the engine Level setter");
    }
    {
        IdentityFixture f;
        f.bootstrapSuccess = false;
        f.launch(); f.start();
        check(!f.snapshot(), "Unsuccessful bootstrap cannot bind a world");
    }
    {
        IdentityFixture f;
        f.localPath = "/data/minecraftWorlds/../save";
        f.launch(); f.start();
        check(!f.snapshot(), "Noncanonical save path cannot establish a stable identity");
    }
    {
        IdentityFixture f;
        f.launch(); f.world.received("\x8b\x00", f.client.data());
        check(!f.snapshot(), "A noncanonical packet header invalidates proof without binding a connection");
    }
    {
        IdentityFixture f;
        f.launch(); f.start();
        f.world.launching->created -= std::chrono::minutes(4);
        check(!f.snapshot(), "Pending bootstrap expires before publication");
    }
    {
        IdentityFixture f;
        check(!f.world.needsPublish(), "Idle session needs no publication");
        f.launch();
        check(!f.world.needsPublish(), "Unstarted bootstrap is not ready for publication");
        f.start();
        check(f.world.needsPublish(), "Finished and started bootstrap signals eager publication");
        f.world.publish(f.game.data());
        check(!f.world.needsPublish(), "Eager publication consumes the pending launch");
        check(f.snapshot().has_value(), "Published world remains queryable without an early feature read");
    }
    {
        IdentityFixture f;
        f.launch(); f.start();
        check(f.snapshot().has_value(), "Current local world binds");
        put(f.level.data(), abi::WorldIdentity_levelIdOffset, text("different"));
        check(!f.snapshot(), "Changed live Level identity retires a reused object");
    }
    {
        IdentityFixture f;
        f.launch(); f.start();
        check(f.snapshot().has_value(), "World binds before disconnect");
        f.world.received("\x05", f.client.data());
        check(!f.snapshot(), "Disconnect discards active and pending identity");
    }
    {
        IdentityFixture f;
        f.reportPath = f.reportLevel = false;
        f.options[abi::WorldRemote_optionsPresentOffset] = 1;
        put(f.options.data(), abi::WorldRemote_optionsKindOffset, 10);
        put(f.options.data(), abi::WorldRemote_optionsIdOffset, text("server"));
        put(f.controller.data(), abi::WorldRemote_kindOffset, 10);
        put(f.controller.data(), abi::WorldRemote_gameIdOffset, text("server"));
        f.launch(); f.start();
        check(!f.snapshot(), "Remote world cannot bind the preceding actor and Level");
        f.player = f.otherActor.data();
        check(!f.snapshot(), "Remote world also requires replacement of the preceding Level");
        f.currentLevel = f.otherLevel.data();
        auto value = f.snapshot();
        check(value && value->worldId == "stable:v1:" +
            crypto::hex(crypto::sha256("infinitecz-native-platform-world-v1|10|6:server")) + "|0",
            "Remote world matches the actual controller and legacy preimage");
        put(f.controller.data(), abi::WorldRemote_gameIdOffset, text("replacement"));
        check(!f.snapshot(), "Controller replacement retires the remote world identity");
    }
    {
        IdentityFixture f;
        f.live = 0;
        check(!f.snapshot(), "A retired primary client has no world sample");
        f.live = 1;
        put(f.node.data(), abi::WorldRemote_nodeKeyOffset, uint8_t{1});
        check(f.clients.primary(f.game.data()) == nullptr, "Primary-client selection preserves the native sentinel route");
    }
}
}

int main() {
    WorldSession world;
    current = &world;
    unsigned maps = 0;
    size_t slotHeaderSize = 0;
    world.receivedBody = [&](uint64_t session, uint32_t id, std::string_view body, const void* connection, size_t headerSize) {
        if (id == 0x32 && body == "slot") slotHeaderSize = headerSize;
        if (id != 0x43) return;
        check(session == world.revision() && body == "map" && connection == current && headerSize == 1,
            "Packet retains world, connection, header size and payload");
        ++maps;
    };
    world.received("\x43map", current);
    world.received("\xc3\x08map", current);
    world.received(std::string_view("\xb2\x00slot", 6), current);
    check(slotHeaderSize == 2, "Inventory observer can distinguish multibyte headers");
    check(maps == 1, "Only the primary map packet reaches the journal");
    check(!world.ready() && world.revision() == 1, "World observer starts uninstalled with a revision");
    for (const auto id : {5, 11, 61}) {
        const auto revision = world.revision();
        const char packet = static_cast<char>(id);
        world.received({&packet, 1}, current);
        check(world.revision() == revision + 1, "Genuine lifecycle packet changes the revision");
    }
    const auto revision = world.revision();
    world.received("\x85\x08", current);
    check(world.revision() == revision + 1, "Packet subclient bits preserve the lifecycle packet ID");
    for (const auto packet : {std::string_view{}, std::string_view{"\x80"}, std::string_view{"\x01"},
        std::string_view{"\x85\x80\x80\x80\x10"}, std::string_view{"\x85\x80\x80\x80\x80"}}) {
        const auto previous = world.revision();
        world.received(packet, current);
        check(world.revision() == previous, "Other packets and incomplete headers keep the world revision");
    }
    world.requireRevision(world.revision());
    try { world.requireRevision(0); throw std::runtime_error("stale revision accepted"); }
    catch (const Error& error) { check(error.code == "game_world_changed", "Stale query has an explicit error"); }
    world.openOriginal = reinterpret_cast<void*>(&open);
    before = world.revision();
    check(world.open(1, 2, 3, 4, 5, 6, 7, 8, 9) == 99, "Bootstrap preserves the native return value");
    world.identityOriginal = reinterpret_cast<void*>(&identify);
    before = world.revision();
    check(world.identify(10, 20) == 30 && world.revision() == before + 1, "Identity setter publishes the new revision");
    world.receiveOriginal = reinterpret_cast<void*>(&receive);
    EngineString packet;
    before = world.revision();
    receiveResult = 1;
    check(world.receive(current, packet, &before, 42) == 1 && world.revision() == before,
        "Unsuccessful native receive leaves packet output unobserved");
    receiveResult = 0;
    check(world.receive(current, packet, &before, 42) == 0 && world.revision() == before + 1,
        "Successful native receive observes its resulting packet");
    identityLifecycle();
    std::cout << "PASS " << checks << " world session lifecycle checks\n";
}
