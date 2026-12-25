#include "building/PixelArt.h"
#include "formats/IBuild.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iterator>

namespace {

using infinite::formats::IBuild;
using infinite::formats::readIBuild;

std::span<const uint8_t> bytes(std::string_view text) {
    return {reinterpret_cast<const uint8_t*>(text.data()), text.size()};
}

void checkPixel(const IBuild& building, std::span<const uint8_t> indices, int32_t width, int32_t height) {
    assert((building.dimensions == std::array<int32_t, 3>{width, 1, height}));
    assert((building.sourceOrigin == std::array<int32_t, 3>{0, 0, 0}));
    assert(building.name == "Pixel Art" && building.palette.size() == 61);
    assert(building.palette[0] == "minecraft:air" && building.commandBlocks.empty());
    assert(std::equal(building.indices.begin(), building.indices.end(), indices.begin(), indices.end()));
    size_t position = 0;
    for (const IBuild::RawBlock& block : building.rawBlocks) {
        while (position < indices.size() && indices[position] == 0) ++position;
        assert(position < indices.size());
        const size_t widthCells = static_cast<size_t>(width);
        assert((block.position == std::array<int32_t, 3>{static_cast<int32_t>(position % widthCells), 0,
            static_cast<int32_t>(position / widthCells)}));
        const uint8_t id = indices[position];
        assert(block.identifier == building.palette[id] && block.legacyId == 0);
        assert(block.stateJson.empty() && block.entityJson.empty());
        if (id <= 16) assert(block.identifier == "minecraft:wool" && block.aux == id - 1);
        if (id == 17) assert(block.identifier == "minecraft:stained_hardened_clay" && block.aux == 0);
        if (id == 60) assert(block.identifier == "minecraft:glow_lichen" && block.aux == 63);
        ++position;
    }
    assert(std::all_of(indices.begin() + position, indices.end(), [](uint8_t index) { return index == 0; }));
}

void checkLegacyLayout(const IBuild& building) {
    assert((building.dimensions == std::array<int32_t, 3>{2, 2, 2}));
    assert((building.sourceOrigin == std::array<int32_t, 3>{-11, 23, -37}));
    assert(building.name == "Workshop");
    assert((building.indices == std::vector<uint16_t>{0, 1, 0, 1, 2, 0, 0, 0}));
    assert(building.rawBlocks.size() == 2 && building.commandBlocks.size() == 1);
    const IBuild::RawBlock& native = building.rawBlocks[0];
    assert((native.position == std::array<int32_t, 3>{1, 1, 1}));
    assert(building.indices[7] == 0 && native.identifier == "minecraft:oak_hanging_sign" && native.aux == 128);
    assert(native.legacyId == -1 && native.stateJson == R"({"facing":2})" && native.entityJson == R"({"text":"hello"})");
    const IBuild::CommandBlock& command = building.commandBlocks.front();
    assert((command.position == std::array<int32_t, 3>{0, 1, 0}));
    assert(command.mode == 2 && command.flags == 13 && command.tickDelay == 42);
    assert(command.command == "say stored" && command.lastOutput == "last" && command.name == "name" &&
        command.filteredName == "filtered");
}

void checkPixelFixture(std::span<const uint8_t> indices, int32_t width, int32_t height, std::string_view prior) {
    const std::string encoded = infinite::building::encodePixelArtBuilding(indices, width, height);
    if (!prior.empty()) assert(encoded == prior);
    checkPixel(readIBuild(bytes(encoded)), indices, width, height);
    const IBuild parsed = readIBuild(bytes(encoded));
    const std::vector<uint8_t> rewritten = infinite::formats::writeIBuild(parsed);
    assert(std::equal(rewritten.begin(), rewritten.end(), encoded.begin(), encoded.end(),
        [](uint8_t a, char b) { return a == static_cast<uint8_t>(b); }));
    assert(readIBuild(rewritten) == parsed);
}

}

int main(int argc, char** argv) {
    assert(argc == 2 || argc == 3);
    const std::string_view mode = argv[1];
    if (argc == 2) {
        if (mode == "pixel-3") {
            const std::array<uint8_t, 6> indices{1, 0, 60, 16, 5, 17};
            checkPixelFixture(indices, 3, 2, {});
        } else {
            assert(mode == "pixel-512");
            const std::vector<uint8_t> indices(512 * 512, 60);
            checkPixelFixture(indices, 512, 512, {});
        }
        return 0;
    }
    std::ifstream file(argv[2], std::ios::binary);
    assert(file);
    const std::string source((std::istreambuf_iterator<char>(file)), {});
    if (mode == "invalid") {
        try {
            readIBuild(bytes(source));
        } catch (const infinite::Error& error) {
            assert(error.code == "ibuild_file");
            return 0;
        }
        return 1;
    }
    if (mode == "legacy-layout") {
        const IBuild parsed = readIBuild(bytes(source));
        checkLegacyLayout(parsed);
        const std::vector<uint8_t> encoded = infinite::formats::writeIBuild(parsed);
        assert(readIBuild(encoded) == parsed);
        assert(std::equal(encoded.begin(), encoded.end(), source.begin(), source.end(),
            [](uint8_t a, char b) { return a == static_cast<uint8_t>(b); }));
        return 0;
    }
    if (mode == "pixel-3") {
        const std::array<uint8_t, 6> indices{1, 0, 60, 16, 5, 17};
        checkPixelFixture(indices, 3, 2, source);
        return 0;
    }
    assert(mode == "pixel-512");
    const std::vector<uint8_t> indices(512 * 512, 60);
    checkPixelFixture(indices, 512, 512, source);
}
