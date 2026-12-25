#include "formats/Bdx.h"
#include "core/Json.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace infinite;
using formats::Bdx;
int main(int argc, char** argv) {
    assert(argc == 4);
    const std::string mode = argv[1];
    std::ifstream input(argv[2], std::ios::binary);
    assert(input);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    try {
        const Bdx document = formats::readBdx(bytes, [](uint8_t pool, uint32_t id) {
            assert(pool == 117 && (id == 1 || id == 70000));
            return Bdx::RuntimeBlock{"minecraft:stone", 128};
        });
        assert(mode != "invalid");
        const std::vector<uint8_t> encoded = formats::writeBdx(document);
        assert(formats::readBdx(encoded) == document);
        assert(formats::writeBdx(formats::readBdx(encoded)) == encoded);
        std::ofstream output(argv[3], std::ios::binary);
        output.write(reinterpret_cast<const char*>(encoded.data()), encoded.size());
        assert(output);
        Json result = object();
        setString(result.get(), "author", document.author);
        cJSON* blocks = cJSON_AddArrayToObject(result.get(), "blocks");
        for (const Bdx::Block& block : document.blocks) {
            cJSON* row = cJSON_CreateObject();
            cJSON_AddItemToArray(blocks, row);
            cJSON* position = cJSON_AddArrayToObject(row, "position");
            for (int32_t axis : block.position) cJSON_AddItemToArray(position, cJSON_CreateNumber(axis));
            setString(row, "id", block.identifier);
            setString(row, "states", block.states);
            cJSON_AddNumberToObject(row, "aux", block.aux);
            cJSON_AddNumberToObject(row, "items", block.items.size());
            cJSON_AddNumberToObject(row, "nbt", block.entityNbt.size());
            if (block.command) {
                setString(row, "command", block.command->text);
                cJSON_AddBoolToObject(row, "redstone", block.command->needRedstone);
                cJSON_AddNumberToObject(row, "delay", block.command->tickDelay);
            }
        }
        std::cout << encode(result.get());
    } catch (const Error& error) {
        assert(mode == "invalid" && error.code == "bdx_file");
    }
}
