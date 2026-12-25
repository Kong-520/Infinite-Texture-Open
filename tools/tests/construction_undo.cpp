#include "building/ConstructionPlan.h"
#include "building/CommandFormatter.h"
#include "core/Json.h"
#include <cassert>
#include <iostream>
#include <sstream>
#include <vector>

using namespace infinite;
using namespace infinite::building;

int main() {
    const Json states = parse(R"({"axis":"x","powered":true,"stage":3,"ignored":null})");
    assert(observedBlockArgument("minecraft:oak_log", states.get()) ==
        R"(minecraft:oak_log ["axis"="x","powered"=true,"stage"=3])");
    const Json emptyStates = parse(R"({"axis":null,"powered":null})");
    assert(observedBlockArgument("minecraft:unknown_block", emptyStates.get()) == "minecraft:unknown_block");

    const std::vector<Placement> placements{
        {{1, 2, 3}, "minecraft:stone", BlockMapper::Phase::Structure},
        {{4, 5, 6}, "minecraft:dirt", BlockMapper::Phase::Structure}};
    const std::vector<std::string> originals{"minecraft:air", "minecraft:oak_log [\"axis\"=\"y\"]"};
    const std::vector<std::string> undo = undoCommands(placements, originals);
    assert(undo.size() == 2 && undo[0] == "/setblock 4 5 6 minecraft:oak_log [\"axis\"=\"y\"]" &&
        undo[1] == "/setblock 1 2 3 minecraft:air");

    // 3x2x2 cuboid compresses to a single /fill command.
    std::vector<Placement> cuboid;
    for (int32_t y = 64; y <= 65; ++y) {
        for (int32_t z = 20; z <= 21; ++z) {
            for (int32_t x = 10; x <= 12; ++x) {
                cuboid.push_back({{x, y, z}, "minecraft:stone", BlockMapper::Phase::Structure});
            }
        }
    }
    const std::vector<std::string> compressed = compilePlacementCommands(cuboid);
    assert(compressed.size() == 1);
    assert(compressed[0] == "/fill 10 64 20 12 65 21 minecraft:stone");

    // Reverse undo of contiguous identical original blocks compresses to /fill.
    const std::vector<std::string> cuboidOriginals(cuboid.size(), "minecraft:air");
    const std::vector<std::string> compressedUndo = undoCommands(cuboid, cuboidOriginals);
    assert(compressedUndo.size() == 1);

    // Adjacent identical blocks in different phases must never merge.
    const std::vector<Placement> crossPhase{
        {{0, 64, 0}, "minecraft:sand", BlockMapper::Phase::Structure},
        {{1, 64, 0}, "minecraft:sand", BlockMapper::Phase::Gravity}};
    const std::vector<std::string> phaseCommands = compilePlacementCommands(crossPhase);
    assert(phaseCommands.size() == 2);
    assert(phaseCommands[0] == "/setblock 0 64 0 minecraft:sand");
    assert(phaseCommands[1] == "/setblock 1 64 0 minecraft:sand");

    // Volume exceeding Bedrock's 32,768 /fill limit splits cleanly with full coverage and zero overlap.
    std::vector<Placement> large;
    large.reserve(40 * 40 * 30);
    for (int32_t y = 0; y < 30; ++y) {
        for (int32_t z = 0; z < 40; ++z) {
            for (int32_t x = 0; x < 40; ++x) {
                large.push_back({{x, y, z}, "minecraft:stone", BlockMapper::Phase::Structure});
            }
        }
    }
    const std::vector<std::string> split = compilePlacementCommands(large);
    assert(split.size() == 2);
    int64_t covered = 0;
    for (const std::string& command : split) {
        std::istringstream parser(command);
        std::string op;
        int32_t x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
        parser >> op >> x0 >> y0 >> z0 >> x1 >> y1 >> z1;
        assert(op == "/fill");
        const int64_t volume = int64_t{x1 - x0 + 1} * int64_t{y1 - y0 + 1} * int64_t{z1 - z0 + 1};
        assert(volume > 0 && volume <= 32768);
        covered += volume;
    }
    assert(covered == 40 * 40 * 30);

    // Multi-region compilation splits across 64x64 regions and emits tickingarea management.
    const std::vector<Placement> multiRegion{
        {{0, 64, 0}, "minecraft:stone", BlockMapper::Phase::Structure},
        {{1, 64, 0}, "minecraft:stone", BlockMapper::Phase::Structure},
        {{140, 64, 0}, "minecraft:dirt", BlockMapper::Phase::Structure}};
    const std::vector<std::string> regional = compileRegionCommands(multiRegion);
    assert(regional.size() == 7);
    assert(regional[0] == "/tickingarea remove infinitecz_build");
    assert(regional[1] == "/tickingarea add 0 64 0 1 64 0 infinitecz_build true");
    assert(regional[2] == "/fill 0 64 0 1 64 0 minecraft:stone");
    assert(regional[3] == "/tickingarea remove infinitecz_build");
    assert(regional[4] == "/tickingarea add 140 64 0 140 64 0 infinitecz_build true");
    assert(regional[5] == "/setblock 140 64 0 minecraft:dirt");
    assert(regional[6] == "/tickingarea remove infinitecz_build");

    bool rejected = false;
    try { (void)undoCommands(placements, std::span<const std::string>(originals.data(), 1)); }
    catch (const Error& error) { rejected = error.code == "building_undo"; }
    assert(rejected);
    std::cout << "PASS observed block state formatting, /fill cuboid compression, and reverse undo command checks\n";
}
