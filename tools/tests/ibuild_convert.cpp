#include "formats/IBuildConvert.h"
#include "core/Json.h"

#include <algorithm>
#include <cassert>
#include <iostream>

using namespace infinite;
using namespace infinite::formats;

namespace {
IBuild sample() {
    IBuild document;
    document.dimensions = {2, 1, 2};
    document.sourceOrigin = {10, 20, 30};
    document.palette = {"minecraft:air"};
    document.indices = {0, 0, 0, 0};
    IBuild::RawBlock stone{{0, 0, 0}, 0, 1, "minecraft:stone", R"({"axis":null})", ""};
    IBuild::RawBlock log{{1, 0, 1}, 0, 17, "minecraft:oak_log", R"({"axis":"z","powered":false})", ""};
    document.rawBlocks = {stone, log};
    return document;
}

void expectError(const char* code, auto&& operation) {
    bool rejected = false;
    try { operation(); }
    catch (const Error& error) { rejected = error.code == code; }
    assert(rejected);
}
}

int main() {
    const IBuild source = sample();
    const Schematic schematic = schematicFromIBuild(source);
    assert(schematic.dimensions == source.dimensions);
    assert((schematic.offset == std::array<int32_t, 3>{-10, -20, -30}));
    const auto& sponge = std::get<SpongeV2>(schematic.blocks);
    assert(sponge.layout == SpongeV2::Layout::V3);
    assert(sponge.voxels[0] != 0 && sponge.voxels[3] != 0 && sponge.voxels[1] == 0);
    assert(sponge.palette[sponge.voxels[0]].starts_with("minecraft:stone"));
    assert(sponge.palette[sponge.voxels[3]] == "minecraft:oak_log[axis=z,powered=false]");
    assert(readSchematic(writeSchematic(schematic)) == schematic);

    const Bdx bdx = bdxFromIBuild(source);
    assert(bdx.blocks.size() == 2);
    const auto logBlock = std::find_if(bdx.blocks.begin(), bdx.blocks.end(), [](const Bdx::Block& block) {
        return block.identifier == "minecraft:oak_log";
    });
    assert(logBlock != bdx.blocks.end());
    assert(logBlock->states == "[\"axis\"=z,\"powered\"=false]");
    assert(readBdx(writeBdx(bdx)) == bdx);

    const Litematic litematic = litematicFromIBuild(source);
    assert(litematic.regions.size() == 1);
    const auto& region = litematic.regions.front();
    assert(region.signedSize == source.dimensions && region.voxels.size() == 4);
    assert(region.voxels[0] != 0 && region.voxels[3] != 0);
    assert(region.palette[region.voxels[3]].name == "minecraft:oak_log");
    assert(readLitematic(writeLitematic(litematic)) == litematic);

    IBuild entity = source;
    entity.rawBlocks[0].entityJson = R"({"rawNbt":{"type":10,"value":[{"name":"VGV4dA==","tag":{"type":8,"value":"aGVsbG8="}}]}})";
    const Litematic storedLitematic = litematicFromIBuild(entity);
    assert(storedLitematic.regions.front().tags.size() == 1);
    assert(readLitematic(writeLitematic(storedLitematic)) == storedLitematic);
    const Schematic storedSchematic = schematicFromIBuild(entity);
    assert(std::get<SpongeV2>(storedSchematic.blocks).blockTags.size() == 1);
    assert(readSchematic(writeSchematic(storedSchematic)) == storedSchematic);
    const Bdx stored = bdxFromIBuild(entity);
    const auto stone = std::find_if(stored.blocks.begin(), stored.blocks.end(), [](const Bdx::Block& block) {
        return block.identifier == "minecraft:stone";
    });
    assert(stone != stored.blocks.end());
    const std::string expectedNbt{"\x0a\x00\x00\x08\x04\x00Text\x05\x00hello\x00", 18};
    assert(std::string(stone->entityNbt.begin(), stone->entityNbt.end()) == expectedNbt);
    IBuild summaryOnly = source;
    summaryOnly.rawBlocks[0].entityJson = R"({"id":"chest"})";
    expectError("world_export_entities", [&] { (void)bdxFromIBuild(summaryOnly); });
    expectError("world_export_entities", [&] { (void)schematicFromIBuild(summaryOnly); });
    expectError("world_export_entities", [&] { (void)litematicFromIBuild(summaryOnly); });
    IBuild outside = source;
    outside.rawBlocks[0].position = {2, 0, 0};
    expectError("ibuild_convert", [&] { (void)schematicFromIBuild(outside); });
    IBuild commands = source;
    commands.rawBlocks[0].identifier = "minecraft:chain_command_block";
    commands.rawBlocks[0].stateJson = "";
    commands.commandBlocks.push_back({{0, 0, 0}, 2, 13, 42, "say hi", "last", "name", "filtered"});
    const Bdx commandBdx = bdxFromIBuild(commands);
    const auto commandBlock = std::find_if(commandBdx.blocks.begin(), commandBdx.blocks.end(), [](const Bdx::Block& block) {
        return block.identifier == "minecraft:chain_command_block";
    });
    assert(commandBlock != commandBdx.blocks.end() && commandBlock->command);
    assert(commandBlock->command->mode == 2 && commandBlock->command->tickDelay == 42);
    assert(commandBlock->command->text == "say hi" && commandBlock->command->executeFirst);
    assert(!commandBlock->command->trackOutput && commandBlock->command->conditional && commandBlock->command->needRedstone);

    const Schematic commandSchematic = schematicFromIBuild(commands);
    const auto& commandSponge = std::get<SpongeV2>(commandSchematic.blocks);
    assert(commandSponge.blockTags.size() == 1);
    const std::string spongeTag(commandSponge.blockTags[0].begin(), commandSponge.blockTags[0].end());
    assert(spongeTag.find("Command") != std::string::npos && spongeTag.find("say hi") != std::string::npos);
    assert(spongeTag.find("FilteredName") != std::string::npos && spongeTag.find("filtered") != std::string::npos);
    assert(readSchematic(writeSchematic(commandSchematic)) == commandSchematic);

    const Litematic commandLitematic = litematicFromIBuild(commands);
    const auto& commandRegion = commandLitematic.regions.front();
    assert(commandRegion.tags.size() == 1);
    const std::string itemTag(commandRegion.tags[0].begin(), commandRegion.tags[0].end());
    assert(itemTag.find("minecraft:chain_command_block") != std::string::npos);
    assert(itemTag.find("LPCommandMode") != std::string::npos && itemTag.find("say hi") != std::string::npos);
    assert(readLitematic(writeLitematic(commandLitematic)) == commandLitematic);

    IBuild rawCommand = source;
    rawCommand.rawBlocks[0].identifier = "minecraft:repeating_command_block";
    rawCommand.rawBlocks[0].stateJson = "";
    rawCommand.rawBlocks[0].entityJson = R"({"rawNbt":{"type":10,"value":[
        {"name":"Q29tbWFuZA==","tag":{"type":8,"value":"c2F5IHJhdw=="}},
        {"name":"VGlja0RlbGF5","tag":{"type":3,"value":7}},
        {"name":"YXV0bw==","tag":{"type":1,"value":0}},
        {"name":"VHJhY2tPdXRwdXQ=","tag":{"type":1,"value":1}},
        {"name":"RXh0cmE=","tag":{"type":8,"value":"a2VlcA=="}}
    ]}})";
    const Bdx rawCommandBdx = bdxFromIBuild(rawCommand);
    const auto rawCommandBlock = std::find_if(rawCommandBdx.blocks.begin(), rawCommandBdx.blocks.end(),
        [](const Bdx::Block& block) { return block.identifier == "minecraft:repeating_command_block"; });
    assert(rawCommandBlock != rawCommandBdx.blocks.end() && rawCommandBlock->command);
    assert(rawCommandBlock->command->mode == 1 && rawCommandBlock->command->tickDelay == 7);
    assert(rawCommandBlock->command->text == "say raw" && rawCommandBlock->command->trackOutput);
    assert(!rawCommandBlock->command->executeFirst && rawCommandBlock->command->needRedstone);
    const Schematic rawCommandSchematic = schematicFromIBuild(rawCommand);
    const auto& rawCommandSponge = std::get<SpongeV2>(rawCommandSchematic.blocks);
    assert(rawCommandSponge.blockTags.size() == 1);
    const std::string rawCommandTag(rawCommandSponge.blockTags[0].begin(), rawCommandSponge.blockTags[0].end());
    assert(rawCommandTag.find("Extra") != std::string::npos && rawCommandTag.find("keep") != std::string::npos);
    assert(rawCommandTag.find("LPCommandMode") != std::string::npos);
    assert(readSchematic(writeSchematic(rawCommandSchematic)) == rawCommandSchematic);

    IBuild invalidFlags = commands;
    invalidFlags.commandBlocks[0].flags = 16;
    expectError("ibuild_convert", [&] { (void)schematicFromIBuild(invalidFlags); });
    IBuild mismatchedBlock = commands;
    mismatchedBlock.rawBlocks[0].identifier = "minecraft:stone";
    expectError("ibuild_convert", [&] { (void)litematicFromIBuild(mismatchedBlock); });
    std::cout << "PASS IBuild to Schematic/Litematic states, command block NBT, entity rejection and command/state consistency\n";
}
