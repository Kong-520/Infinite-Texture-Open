#include "formats/Schematic.h"
#include "core/Json.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {

using namespace infinite::formats;

void checkLegacy(const Schematic& document) {
    assert((document.dimensions == std::array<int32_t, 3>{3, 1, 1}));
    assert((document.offset == std::array<int32_t, 3>{-3, 12, 5}));
    const MCEdit& blocks = std::get<MCEdit>(document.blocks);
    assert(blocks.materials == "Alpha");
    assert((blocks.voxels == std::vector<LegacyVoxel>{{0x119, 15}, {0x254, 5}, {0x30a, 201}}));
}

void checkSponge(const Schematic& document) {
    assert((document.dimensions == std::array<int32_t, 3>{2, 2, 2}));
    assert((document.offset == std::array<int32_t, 3>{-20, 2, 11}));
    const SpongeV2& blocks = std::get<SpongeV2>(document.blocks);
    assert(blocks.dataVersion && *blocks.dataVersion == 3953);
    assert(blocks.palette.size() == 65536);
    assert(blocks.palette[0] == "minecraft:air");
    assert(blocks.palette[128] == "minecraft:oak_log[axis=z]");
    assert(blocks.palette[65535] == "minecraft:stone");
    assert((blocks.voxels == std::vector<uint16_t>{0, 127, 128, 16383, 16384, 65535, 128, 0}));
    assert(document.extraTags.size() == 4);
}

void checkSpongeV3(const Schematic& document, bool wrapped) {
    assert((document.dimensions == std::array<int32_t, 3>{2, 1, 2}));
    assert((document.offset == std::array<int32_t, 3>{-4, 9, -7}));
    const SpongeV2& blocks = std::get<SpongeV2>(document.blocks);
    assert(blocks.dataVersion == 3953 && blocks.layoutVersion == 3);
    assert(blocks.worldEditOffsets[0] == 17 && !blocks.worldEditOffsets[1] && !blocks.worldEditOffsets[2]);
    assert(blocks.layout == (wrapped ? SpongeV2::Layout::V3Envelope : SpongeV2::Layout::V3));
    assert(blocks.palette.size() == 256 && blocks.palette[255] == "minecraft:barrel[facing=east]");
    assert((blocks.voxels == std::vector<uint16_t>{0, 255, 0, 255}));
    assert(blocks.blockTags.size() == 2);
    assert(document.extraTags.size() == 3);
    assert(document.envelopeTags.size() == static_cast<size_t>(wrapped));
}

void checkHybrid(const Schematic& document) {
    assert((document.dimensions == std::array<int32_t, 3>{3, 1, 1}));
    assert((document.offset == std::array<int32_t, 3>{-3, 12, 5}));
    const SpongeV2& blocks = std::get<SpongeV2>(document.blocks);
    assert(!blocks.dataVersion && !blocks.layoutVersion);
    assert(blocks.layout == SpongeV2::Layout::IndexedBlocks && blocks.indexedMaterials == "Alpha");
    assert((blocks.indexedSpongeOffset == std::array<int32_t, 3>{77, 88, 99}));
    assert((blocks.voxels == std::vector<uint16_t>{255, 128, 0}));
    assert((blocks.indexedBlockData == std::vector<uint8_t>{255, 64, 1}));
    assert(document.extraTags.size() == 1);
}

}

int main(int argc, char** argv) {
    assert(argc >= 3);
    const std::string_view mode = argv[1];
    std::ifstream input(argv[2], std::ios::binary);
    assert(input);
    const std::vector<uint8_t> source((std::istreambuf_iterator<char>(input)), {});
    const bool rejected = mode == "reject" || mode == "limited";
    try {
        SchematicLimits limits;
        if (mode == "limited") limits.voxels = 1;
        const Schematic document = readSchematic(source, limits);
        assert(!rejected);
        if (mode == "sponge") checkSponge(document);
        else if (mode == "flat" || mode == "wrapped") checkSpongeV3(document, mode == "wrapped");
        else if (mode == "hybrid") checkHybrid(document);
        else checkLegacy(document);
        const std::vector<uint8_t> written = writeSchematic(document);
        assert(readSchematic(written) == document);
        assert(argc == 4);
        std::ofstream destination(argv[3], std::ios::binary);
        destination.write(reinterpret_cast<const char*>(written.data()), written.size());
        assert(destination);
    } catch (const infinite::Error& error) {
        if (!rejected || error.code != "schematic_file") {
            std::cerr << error.code << " " << error.what() << '\n';
            return 1;
        }
    }
}
