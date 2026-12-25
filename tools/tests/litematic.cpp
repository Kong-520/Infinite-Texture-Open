#include "formats/Litematic.h"
#include "core/Json.h"
#include <cassert>
#include <fstream>
#include <iterator>

using infinite::formats::Litematic;
using infinite::formats::LitematicLimits;
using infinite::formats::readLitematic;
using infinite::formats::writeLitematic;

int main(int argc, char** argv) {
    assert(argc == 3 || argc == 4);
    std::ifstream input(argv[2], std::ios::binary);
    assert(input);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
    const std::string_view mode = argv[1];
    try {
        LitematicLimits limits;
        if (mode == "limited") limits.voxels = 23;
        const Litematic value = readLitematic(bytes, limits);
        assert(mode == "roundtrip" && argc == 4);
        assert(value.rootName == "Litematic" && value.tags.size() == 2 && value.regions.size() == 2);
        const Litematic::Region& first = value.regions.front();
        assert(first.name == "Overhang");
        assert((first.position == std::array<int32_t, 3>{10, 4, -7}));
        assert((first.signedSize == std::array<int32_t, 3>{-4, 2, 3}));
        assert(first.tags.size() == 2 && first.voxels.size() == 24 && first.palette.size() == 5);
        assert(first.palette[2].name == "minecraft:oak_log");
        assert((first.palette[2].properties == std::vector<std::pair<std::string, std::string>>{{"axis", "z"}}));
        for (size_t index = 0; index < first.voxels.size(); ++index) assert(first.voxels[index] == index % 5);
        assert(value.regions.back().name == "Cap");
        assert((value.regions.back().voxels == std::vector<uint16_t>{1, 0}));
        const std::vector<uint8_t> written = writeLitematic(value);
        assert(readLitematic(written) == value);
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char*>(written.data()), static_cast<std::streamsize>(written.size()));
        assert(output);
    } catch (const infinite::Error& error) {
        assert((mode == "reject" || mode == "limited") && error.code == "litematic_file");
    }
}
