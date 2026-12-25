#include "game/Signatures.h"
#include "game/ActorComponents.h"
#include "game/generated/Layout.h"
#include "core/Json.h"
#include "platform/net/BuildingRpc.h"
#include "services/InventoryTransactions.h"
#include <array>
#include <cassert>
#include <iostream>
#include <cstring>
#define private public
#include "game/NativeInventoryRequest.h"
#include "game/NativeBuildingRpc.h"
#undef private

using namespace infinite;
using namespace infinite::game;
namespace {
template<class T> void put(void* object, size_t offset, const T& value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}

struct Player {
    std::array<unsigned char, 64> actor{};
    std::array<unsigned char, 96> registry{};
    std::array<unsigned char, 96> storage{};
    std::array<unsigned char, 32> record{};
    std::array<size_t, 1> buckets{0};
    std::array<uint32_t, 2048> sparse{};
    std::array<const uint32_t*, 1> sparsePages{sparse.data()};
    int64_t uid = -9007199254740993LL;
    std::array<const unsigned char*, 1> densePages{reinterpret_cast<const unsigned char*>(&uid)};

    Player() {
        sparse.fill(UINT32_MAX);
        sparse[7] = 0;
        put(actor.data(), abi::Actor_registryOffset, registry.data());
        put(actor.data(), abi::Actor_entityOffset, uint32_t{7});
        put(registry.data(), abi::ActorRegistry_bucketsOffset, buckets.data());
        put(registry.data(), abi::ActorRegistry_bucketsEndOffset, buckets.data() + 1);
        put(registry.data(), abi::ActorRegistry_recordsOffset, record.data());
        put(record.data(), 0, SIZE_MAX);
        put(record.data(), abi::ActorRegistry_recordHashOffset, abi::PlayerFacts_uidHash);
        put(record.data(), abi::ActorRegistry_recordStorageOffset, storage.data());
        put(storage.data(), abi::ActorStorage_sparseOffset, sparsePages.data());
        put(storage.data(), abi::ActorStorage_sparseEndOffset, sparsePages.data() + 1);
        put(storage.data(), abi::ActorStorage_denseOffset, densePages.data());
    }
};

int connection, alternate;
constexpr uintptr_t table = 0x1000;
unsigned constructed = 0;
unsigned destroyed = 0;
unsigned sent = 0;
bool copyFailure = false;
bool sendFailure = false;
std::vector<std::string> expectedPayloads;
size_t payloadIndex = 0;

void base(void*) { ++constructed; }

void payload(void* destination, const char* bytes, size_t size) {
    if (copyFailure) throw Error("test_copy", "copy failed");
    assert(payloadIndex < expectedPayloads.size());
    assert(std::string_view(bytes, size) == expectedPayloads[payloadIndex]);
    ++payloadIndex;
    assert(destination);
}

void destroy(void* packet) {
    assert(field<uintptr_t>(packet, 0) == table);
    ++destroyed;
}

void sendPacket(void* sender, const void* packet) {
    if (packet == &connection) return;
    assert(sender == &connection && field<uintptr_t>(packet, 0) == table);
    assert(field<uint32_t>(packet, abi::BuildingRpc_typeOffset) == abi::BuildingRpc_requestType);
    ++sent;
    if (sendFailure) throw Error("test_send", "uncertain send");
}

std::vector<std::string> payloads(const Player& player, std::span<const std::string> commands,
    std::string_view uuid) {
    std::vector<std::string> result;
    for (size_t index = 0; index < commands.size(); ++index) {
        const std::string_view packetUuid = index + 1 == commands.size() ? uuid : net::buildingSilentUuid;
        result.push_back(net::buildingCommand(player.uid, commands[index], packetUuid));
    }
    return result;
}
}

int main() {
    Player player;
    NativeInventoryRequest sender;
    sender.installed = true;
    sender.original = reinterpret_cast<void*>(sendPacket);
    NativeBuildingRpc rpc(sender);
    rpc.targets = {reinterpret_cast<uintptr_t>(base), reinterpret_cast<uintptr_t>(payload),
        reinterpret_cast<uintptr_t>(destroy), table};
    rpc.installed = true;
    const std::array<std::string, 3> commands{"setblock 1 2 3 stone", "setblock 2 2 3 stone",
        "setblock 3 2 3 stone"};
    constexpr std::string_view uuid = "infinitecz_build_1_0";
    expectedPayloads = payloads(player, commands, uuid);
    const auto submit = [](size_t count, const std::function<void()>& transmit) {
        assert(count == 3);
        transmit();
        return true;
    };
    assert(!rpc.send(player.actor.data(), commands, uuid, submit));
    assert(constructed == 0 && sent == 0);
    sender.beginFrame();
    sender.capture(&connection, &connection);
    player.uid = -1;
    assert(!rpc.send(player.actor.data(), commands, uuid, submit));
    assert(player.uid == -1 && constructed == 0);
    player.uid = -9007199254740993LL;
    player.sparse[7] = UINT32_MAX;
    assert(!rpc.send(player.actor.data(), commands, uuid, submit));
    assert(constructed == 0);
    player.sparse[7] = 0;

    assert(rpc.send(player.actor.data(), commands, uuid, submit));
    assert(payloadIndex == 3 && sent == 3 && constructed == 3 && destroyed == 3);
    expectedPayloads = payloads(player, commands, uuid);
    payloadIndex = 0;
    const auto notSubmitted = [](size_t count, const std::function<void()>&) {
        assert(count == 3);
        return false;
    };
    assert(!rpc.send(player.actor.data(), commands, uuid, notSubmitted));
    assert(payloadIndex == 3 && sent == 3 && constructed == 6 && destroyed == 6);

    expectedPayloads = payloads(player, commands, uuid);
    payloadIndex = 0;
    copyFailure = true;
    try {
        rpc.send(player.actor.data(), commands, uuid, submit);
        assert(false);
    } catch (const Error& error) {
        assert(error.code == "test_copy");
    }
    copyFailure = false;
    assert(sent == 3 && constructed == 7 && destroyed == 7);

    expectedPayloads = payloads(player, commands, uuid);
    payloadIndex = 0;
    sendFailure = true;
    try {
        rpc.send(player.actor.data(), commands, uuid, submit);
        assert(false);
    } catch (const Error& error) {
        assert(error.code == "test_send");
    }
    sendFailure = false;
    assert(payloadIndex == 3 && sent == 4 && constructed == 10 && destroyed == 10);

    sender.capture(&alternate, &connection);
    expectedPayloads = payloads(player, commands, uuid);
    payloadIndex = 0;
    assert(!rpc.send(player.actor.data(), commands, uuid, submit));
    assert(constructed == 10);
    sender.endFrame();
    assert(!rpc.send(player.actor.data(), commands, uuid, submit));
    assert(constructed == 10);
    std::cout << "PASS native building RPC batch UUIDs, packet lifetime and frame ownership\n";
}
