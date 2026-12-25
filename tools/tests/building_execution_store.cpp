#include "services/BuildingExecutionStore.h"
#include "core/Json.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

using namespace infinite;
namespace fs = std::filesystem;

namespace {
class Directory {
public:
    Directory() : path(fs::temp_directory_path() / ("infinite-building-store-" + std::to_string(getpid()))) {
        fs::create_directories(path);
    }
    ~Directory() { std::error_code ignored; fs::remove_all(path, ignored); }
    fs::path path;
};

std::string bytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    assert(input);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write(const fs::path& path, std::string_view value) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(value.data(), value.size());
    assert(output);
}

void rejects(const BuildingExecutionStore& store, const char* code) {
    bool rejected = false;
    try {
        [[maybe_unused]] const auto loaded = store.load();
    } catch (const Error& error) {
        rejected = error.code == code;
    }
    assert(rejected);
}
}

int main() {
    Directory temporary;
    const fs::path file = temporary.path / "building-execution.bin";
    BuildingExecutionStore store(file);
    assert(!store.load());
    auto commands = std::make_shared<const std::vector<std::string>>(
        std::vector<std::string>{"setblock 1 2 3 stone", "fill 1 2 3 2 3 4 air"});
    store.save({1, 37, commands});
    auto loaded = store.load();
    assert(loaded && loaded->confirmed == 1 && loaded->blocksPerSecond == 37);
    assert(*loaded->commands == *commands);
    BuildingCommands recovered(100);
    recovered.restore(*loaded);
    assert(recovered.status().state == BuildingCommands::State::Cancelled &&
        recovered.status().confirmed == 1 && recovered.status().resumable);
    const BuildingCommands::Scope scope{7, 8, 9};
    const auto resumed = recovered.resume(scope, 200000, BuildingCommands::Clock::now());
    assert(resumed == 101);
    std::string batchUuid;
    recovered.advance(scope, true, BuildingCommands::Clock::now(),
        [&](std::span<const std::string> batch, std::string_view uuid,
            const std::function<bool(size_t)>& arm) {
            assert(batch.size() == 1 && batch.front() == "fill 1 2 3 2 3 4 air");
            batchUuid = uuid;
            return arm(batch.size());
        });
    assert(batchUuid == "infinitecz_build_101_1");
    recovered.receive(scope, {net::BuildingReply::Kind::Executed, batchUuid, true, ""});
    assert(recovered.status().state == BuildingCommands::State::Complete);
    assert(fs::file_size(file) > 64);
    size_t entries = 0;
    for (const auto& ignored : fs::directory_iterator(temporary.path)) {
        [[maybe_unused]] const auto& entry = ignored;
        ++entries;
    }
    assert(entries == 1);

    auto replacement = std::make_shared<const std::vector<std::string>>(
        std::vector<std::string>{"setblock 1 2 3 stone", "setblock 2 2 3 dirt"});
    store.save({0, 200000, replacement});
    loaded = store.load();
    assert(loaded && loaded->confirmed == 0 && loaded->blocksPerSecond == 200000 && *loaded->commands == *replacement);

    const std::string valid = bytes(file);
    write(file, std::string_view(valid).substr(0, valid.size() - 1));
    rejects(store, "building_checkpoint_invalid");
    std::string corrupted = valid;
    corrupted[10] = static_cast<char>(corrupted[10] ^ 1);
    write(file, corrupted);
    rejects(store, "building_checkpoint_invalid");
    write(file, valid + "x");
    rejects(store, "building_checkpoint_invalid");

    store.remove();
    assert(!store.load());
    store.remove();

    const fs::path undoFile = temporary.path / "building-undo.bin";
    BuildingUndoStore undoStore(undoFile);
    assert(!undoStore.load());
    undoStore.save({"stable:v1:test|0", {"setblock 2 2 3 dirt"}});
    const auto undo = undoStore.load();
    assert(undo && undo->worldId == "stable:v1:test|0" && undo->commands.size() == 1);
    const std::string undoBytes = bytes(undoFile);
    write(undoFile, std::string_view(undoBytes).substr(0, undoBytes.size() - 1));
    bool rejectedUndo = false;
    try { [[maybe_unused]] const auto ignored = undoStore.load(); }
    catch (const Error& error) { rejectedUndo = error.code == "building_checkpoint_invalid"; }
    assert(rejectedUndo);
    undoStore.remove();
    assert(!undoStore.load());

    // Region prepare barrier isolates /gamerule + /tickingarea + /tp batches and enforces settle delay before placement.
    BuildingCommands regional(200);
    const BuildingCommands::Time base{};
    regional.start(scope, {
        "/gamerule sendcommandfeedback false",
        "/tickingarea remove infinitecz_build",
        "/tickingarea add 64 0 0 127 0 63 infinitecz_build true",
        "/tp @s 96 68 32",
        "/fill 64 0 0 65 0 0 minecraft:stone",
        "/tickingarea remove infinitecz_build",
        "/gamerule sendcommandfeedback true"
    }, 200000, base);
    std::vector<std::vector<std::string>> batches;
    const BuildingCommands::Send captureSend = [&](std::span<const std::string> batch, std::string_view,
        const std::function<bool(size_t)>& arm) {
        batches.emplace_back(batch.begin(), batch.end());
        return arm(batch.size());
    };
    regional.advance(scope, true, base, captureSend);
    assert(batches.size() == 1 && batches.back().size() == 4);
    assert(batches.back()[0] == "/gamerule sendcommandfeedback false");
    assert(batches.back()[1] == "/tickingarea remove infinitecz_build");
    assert(batches.back()[2] == "/tickingarea add 64 0 0 127 0 63 infinitecz_build true");
    assert(batches.back()[3] == "/tp @s 96 68 32");
    // Must pause for regionSettleDelay before sending placement commands.
    regional.advance(scope, true, base + std::chrono::milliseconds(1500), captureSend);
    assert(batches.size() == 1);
    // After settle delay, sends placement batch separated from final cleanup.
    regional.advance(scope, true, base + std::chrono::milliseconds(2100), captureSend);
    assert(batches.size() == 2 && batches.back().size() == 1 &&
        batches.back()[0] == "/fill 64 0 0 65 0 0 minecraft:stone");
    regional.advance(scope, true, base + std::chrono::milliseconds(2150), captureSend);
    assert(batches.size() == 3 && batches.back().size() == 2 &&
        batches.back()[0] == "/tickingarea remove infinitecz_build" &&
        batches.back()[1] == "/gamerule sendcommandfeedback true");
    assert(regional.status().state == BuildingCommands::State::Complete);

    std::cout << "PASS building execution checkpoint, checksum, atomic replacement, corruption and removal checks\n";
}
