#include "building/Materials.h"
#include "building/CommandFormatter.h"
#include "build_import/BlockMapper.h"
#include "build_import/BlockCommandFormatter.h"
#include <cassert>
#include <fstream>
#include <iterator>
#include <iostream>

using namespace infinite;
using namespace infinite::building;

void checkBlockMapper(const char* path) {
    std::ifstream stream(path);
    assert(stream);
    const std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const Json data = parse(bytes);
    const BlockMapper mapper(*data);
    const build_import::BlockMapper reference;
    const cJSON* legacy = cJSON_GetObjectItemCaseSensitive(data.get(), "legacy");
    size_t compared = 0;
    for (const cJSON* entry = legacy->child; entry; entry = entry->next) {
        const uint16_t id = static_cast<uint16_t>(std::stoi(entry->string));
        for (uint16_t auxiliary = 0; auxiliary < 16; ++auxiliary) {
            if (id == 207 && auxiliary > 3) continue;
            const build_import::BlockMappingResult expected = reference.mapLegacy(id, static_cast<uint8_t>(auxiliary));
            assert(expected.isMapped());
            const BlockMapper::Spec actual = mapper.map({{}, entry->string, "", auxiliary, false});
            if (actual.identifier != expected.spec.command_name || actual.aux != expected.spec.aux ||
                static_cast<unsigned>(actual.phase) != static_cast<unsigned>(expected.spec.phase))
                std::cerr << "Mapping mismatch for " << id << ':' << auxiliary << " actual " << actual.identifier << ':' << actual.aux
                    << " phase " << static_cast<unsigned>(actual.phase) << " expected " << expected.spec.command_name << ':' << expected.spec.aux
                    << " phase " << static_cast<unsigned>(expected.spec.phase) << '\n';
            assert(actual.identifier == expected.spec.command_name && actual.aux == expected.spec.aux);
            assert(static_cast<unsigned>(actual.phase) == static_cast<unsigned>(expected.spec.phase));
            ++compared;
        }
    }
    assert(compared == 4004);
    const auto check = [&](std::string id, std::string states, bool native, uint16_t aux,
        std::string target, uint16_t expected, BlockMapper::Phase phase = BlockMapper::Phase::Structure) {
        const BlockMapper::Spec result = mapper.map({{}, std::move(id), std::move(states), aux, native});
        if (result.identifier != target || result.aux != expected || result.phase != phase)
            std::cerr << "Unexpected mapping " << result.identifier << ':' << result.aux << " phase " << static_cast<unsigned>(result.phase)
                << " expected " << target << ':' << expected << " phase " << static_cast<unsigned>(phase) << '\n';
        assert(result.identifier == target && result.aux == expected && result.phase == phase);
    };
    check("35", "", false, 14, "minecraft:wool", 14);
    check("207", "", false, 2, "minecraft:beetroot", 4);
    check("64", "", false, 8, "minecraft:wooden_door", 8, BlockMapper::Phase::DependentAttachment);
    check("36", "", false, 0, "", 0, BlockMapper::Phase::Clear);
    check("minecraft:stone", "", false, 0, "minecraft:stone", 0);
    check("minecraft:polished_granite", "", false, 0, "minecraft:stone", 2);
    check("minecraft:red_concrete_powder", "", false, 0, "minecraft:concrete_powder", 14, BlockMapper::Phase::Gravity);
    check("minecraft:oak_log", "[axis=z]", false, 0, "minecraft:log", 8);
    check("minecraft:acacia_log", "[axis=x]", false, 0, "minecraft:log2", 4);
    check("minecraft:dark_oak_wood", "[axis=z]", false, 0, "minecraft:log2", 13);
    check("minecraft:birch_planks", "", false, 0, "minecraft:planks", 2);
    check("minecraft:oak_leaves", "[distance=3,persistent=true,waterlogged=false]", false, 0, "minecraft:leaves", 4);
    check("minecraft:oak_stairs", "[facing=north,half=top,shape=straight,waterlogged=false]", false, 0, "minecraft:oak_stairs", 7);
    check("minecraft:stone_slab", "[type=top,waterlogged=false]", false, 0, "minecraft:stone_block_slab4", 10);
    check("minecraft:oak_slab", "[type=double]", false, 0, "minecraft:double_wooden_slab", 0);
    check("minecraft:cobblestone_slab", "[half=top]", false, 0, "minecraft:stone_slab", 11);
    check("minecraft:cherry_slab", "[type=top]", false, 0, "minecraft:cherry_slab", 1);
    check("minecraft:water", "[level=9]", false, 0, "minecraft:water", 9, BlockMapper::Phase::Fluid);
    check("minecraft:beetroots", "[age=3]", false, 0, "minecraft:beetroot", 7, BlockMapper::Phase::Attachment);
    check("minecraft:quartz_pillar", "[axis=z]", false, 0, "minecraft:quartz_block", 10);
    check("stone", "", true, 3, "minecraft:stone", 3);
    check("minecraft:oak_log", "[\"pillar_axis\"=\"z\"]", true, 0, "minecraft:log", 8);
    check("minecraft:oak_stairs", R"({"name":"minecraft:oak_stairs","states":{"weirdo_direction":2,"upside_down_bit":1},"version":123})",
        true, 0, "minecraft:oak_stairs", 6);
    check("minecraft:wheat", R"({"growth":7})", true, 0, "minecraft:wheat", 7, BlockMapper::Phase::Attachment);
    const std::array<const char*, 4> directions{"south", "west", "north", "east"};
    for (uint16_t direction = 0; direction < directions.size(); ++direction) {
        for (uint16_t flags = 0; flags < 4; ++flags) {
            const bool attached = (flags & 1U) != 0, powered = (flags & 2U) != 0;
            std::string states = "[facing=" + std::string(directions[direction]);
            states += attached ? ",attached=true" : ",attached=false";
            states += powered ? ",powered=true]" : ",powered=false]";
            check("minecraft:tripwire_hook", states, false, 0, "minecraft:tripwire_hook", direction + flags * 4, BlockMapper::Phase::Attachment);
        }
    }
    size_t stateComparisons = 0;
    const auto compare = [&](const std::string& leaf, const std::string& states, bool native = false) {
        const std::string identifier = "minecraft:" + leaf;
        const build_import::BlockMappingResult expected = native ? reference.mapBedrockState(identifier, states) : reference.mapSpongeState(identifier + states);
        if (!expected.isMapped()) std::cerr << "Reference rejected " << identifier << states << ' ' << expected.reason << '\n';
        assert(expected.isMapped());
        const BlockMapper::Spec actual = mapper.map({{}, identifier, states, 0, native});
        if (actual.identifier != expected.spec.command_name || actual.aux != expected.spec.aux ||
            static_cast<unsigned>(actual.phase) != static_cast<unsigned>(expected.spec.phase))
            std::cerr << "State mapping mismatch " << identifier << states << " actual " << actual.identifier << ':' << actual.aux
                << " phase " << static_cast<unsigned>(actual.phase) << " expected " << expected.spec.command_name << ':' << expected.spec.aux
                << " phase " << static_cast<unsigned>(expected.spec.phase) << '\n';
        assert(actual.identifier == expected.spec.command_name && actual.aux == expected.spec.aux);
        assert(static_cast<unsigned>(actual.phase) == static_cast<unsigned>(expected.spec.phase));
        assert(actual.stateful == expected.spec.stateful);
        ++stateComparisons;
    };
    for (const char* facing : directions) {
        const std::string face = std::string("[facing=") + facing;
        for (unsigned flags = 0; flags < 16; ++flags) {
            std::string states = face;
            states += (flags & 1U) != 0 ? ",half=upper" : ",half=lower";
            states += (flags & 2U) != 0 ? ",hinge=right" : ",hinge=left";
            states += (flags & 4U) != 0 ? ",open=true" : ",open=false";
            states += (flags & 8U) != 0 ? ",powered=true]" : ",powered=false]";
            compare("oak_door", states);
        }
        for (const char* half : {"bottom", "top"}) {
            for (const char* open : {"false", "true"})
                compare("oak_trapdoor", face + ",half=" + half + ",open=" + open + ",powered=false,waterlogged=false]");
        }
        for (const char* part : {"head", "foot"}) compare("red_bed", face + ",part=" + part + ",occupied=false]");
        for (const char* placement : {"wall", "floor", "ceiling"}) {
            for (const char* powered : {"false", "true"}) {
                compare("oak_button", face + ",face=" + placement + ",powered=" + powered + ']');
                compare("lever", face + ",face=" + placement + ",powered=" + powered + ']');
            }
        }
        compare("oak_wall_sign", face + ",waterlogged=false]");
        compare("dark_oak_wall_sign", face + ",waterlogged=false]");
        compare("oak_fence_gate", face + ",in_wall=true,open=true,powered=false]");
    }
    for (const char* shape : {"north_south", "east_west", "ascending_east", "ascending_west", "ascending_north", "ascending_south", "south_east", "south_west", "north_west", "north_east"})
        compare("rail", std::string("[shape=") + shape + ",powered=false,waterlogged=false]");
    for (uint16_t rotation = 0; rotation < 16; ++rotation) {
        compare("dark_oak_sign", "[rotation=" + std::to_string(rotation) + ",waterlogged=false]");
        check("minecraft:standing_sign", "[ground_sign_direction=" + std::to_string(rotation) + ']', true,
            0, "minecraft:standing_sign", rotation, BlockMapper::Phase::Attachment);
    }
    const cJSON* stateful = cJSON_GetObjectItemCaseSensitive(data.get(), "stateful");
    for (const cJSON* entry = stateful->child; entry; entry = entry->next) {
        const std::string name = entry->valuestring;
        if (name == "redstone_wire" || name == "torch" || name == "soul_torch") continue;
        compare(name, "");
    }
    for (const char* rail : {"rail", "golden_rail", "detector_rail", "activator_rail"}) {
        const unsigned maximum = std::string_view(rail) == "rail" ? 9 : 5;
        for (unsigned direction = 0; direction <= maximum; ++direction) {
            for (unsigned powered = 0; powered < 2; ++powered) {
                const std::string states = "[rail_direction=" + std::to_string(direction) + ",rail_data_bit=" + std::to_string(powered) + ']';
                const uint16_t aux = static_cast<uint16_t>(direction + (std::string_view(rail) == "rail" ? 0 : powered * 8));
                check("minecraft:" + std::string(rail), states, true, 0, "minecraft:" + std::string(rail), aux, BlockMapper::Phase::Attachment);
            }
        }
    }
    for (unsigned direction = 0; direction < 4; ++direction) {
        for (unsigned flags = 0; flags < 8; ++flags) {
            const bool upper = (flags & 1U) != 0, hinge = (flags & 2U) != 0, open = (flags & 4U) != 0;
            std::string states = "[direction=" + std::to_string(direction);
            states += upper ? ",upper_block_bit=true" : ",upper_block_bit=false";
            states += hinge ? ",door_hinge_bit=true" : ",door_hinge_bit=false";
            states += open ? ",open_bit=true]" : ",open_bit=false]";
            compare("wooden_door", states, true);
        }
    }
    for (const char* facing : {"down", "up", "north", "south", "west", "east"}) {
        const std::string direction = std::string("[facing=") + facing;
        for (const char* flag : {"false", "true"}) {
            compare("observer", direction + ",powered=" + flag + ']');
            compare("dispenser", direction + ",triggered=" + flag + ']');
            compare("dropper", direction + ",triggered=" + flag + ']');
            compare("piston", direction + ",extended=" + flag + ']');
            compare("sticky_piston", direction + ",extended=" + flag + ']');
            if (std::string_view(facing) != "up") compare("hopper", direction + ",enabled=" + flag + ']');
        }
    }
    for (const char* facing : directions) {
        const std::string direction = std::string("[facing=") + facing;
        for (const char* flag : {"false", "true"}) {
            for (const char* furnace : {"furnace", "blast_furnace", "smoker"}) compare(furnace, direction + ",lit=" + flag + ']');
            compare("ender_chest", direction + ",waterlogged=" + flag + ']');
            for (const char* type : {"single", "left", "right"}) {
                for (const char* chest : {"chest", "trapped_chest"}) compare(chest, direction + ",type=" + type + ",waterlogged=" + flag + ']');
            }
            for (unsigned delay = 1; delay <= 4; ++delay)
                compare("repeater", direction + ",delay=" + std::to_string(delay) + ",locked=false,powered=" + flag + ']');
            for (const char* mode : {"compare", "subtract"}) compare("comparator", direction + ",mode=" + mode + ",powered=" + flag + ']');
        }
        for (const char* block : {"carved_pumpkin", "jack_o_lantern", "light_gray_glazed_terracotta", "red_glazed_terracotta"})
            compare(block, direction + ']');
    }
    for (unsigned power = 0; power <= 15; ++power) {
        const std::string state = "[power=" + std::to_string(power);
        compare("redstone_wire", state + ",north=none,south=side,east=up,west=none]");
        for (const char* block : {"light_weighted_pressure_plate", "heavy_weighted_pressure_plate"}) compare(block, state + ']');
        for (const char* inverted : {"true", "false"}) compare("daylight_detector", state + ",inverted=" + inverted + ']');
    }
    for (const char* powered : {"false", "true"}) {
        compare("redstone_lamp", std::string("[lit=") + powered + ']');
        for (const char* plate : {"oak_pressure_plate", "stone_pressure_plate", "spruce_pressure_plate"})
            compare(plate, std::string("[powered=") + powered + ']');
    }
    for (unsigned direction = 0; direction <= 5; ++direction) {
        const std::string state = "[facing_direction=" + std::to_string(direction);
        for (const char* powered : {"false", "true"}) {
            compare("observer", state + ",powered_bit=" + powered + ']', true);
            if (direction != 1) compare("hopper", state + ",toggle_bit=" + powered + ']', true);
            for (const char* furnace : {"furnace", "blast_furnace", "smoker"}) compare(furnace, state + ",lit_bit=" + powered + ']', true);
        }
        if (direction >= 2) {
            for (const char* chest : {"chest", "trapped_chest", "ender_chest"}) compare(chest, state + ']', true);
        }
    }
    std::cout << "PASS " << compared << " numeric and " << stateComparisons << " state mappings against read-only legacy implementation\n";
    for (const Document::Block& invalid : std::vector<Document::Block>{
        {{}, "999", "", 0, false}, {{}, "minecraft:stone", "[bad=x]", 0, false},
        {{}, "minecraft:oak_log", "[axis=q]", 0, false}, {{}, "minecraft:stone", "[a=b,]", 0, false},
        {{}, "minecraft:oak_log", "[axis=x,axis=y]", 0, false}, {{}, "minecraft:oak_log", "[axis=x", 0, false},
        {{}, "minecraft:oak_stairs", "[weirdo_direction=4]", 0, true},
        {{}, "minecraft:oak_log", R"({"name":"minecraft:stone","states":{}})", 0, true},
        {{}, "minecraft:stone", R"({"states":[],"name":"minecraft:stone"})", 0, true},
        {{}, "minecraft:oak_slab", "[type=top,half=bottom]", 0, false},
        {{}, "other:block", "", 0, false}, {{}, "stone;kill", "", 0, true}}) {
        bool rejected = false;
        try { mapper.map(invalid); }
        catch (const Error& error) { assert(error.code == "building_mapping"); rejected = true; }
        assert(rejected);
    }
    const formats::IBuild source{{3, 1, 1}, {}, "Materials", {"minecraft:air", "minecraft:stone", "minecraft:oak_log[axis=z]", "other:missing"}, {}, {}, {1, 2, 3}};
    const Document document = Document::read("ibuild", formats::writeIBuild(source));
    const Json report = materials(document, mapper);
    assert(integerField(report.get(), "mappedBlocks") == 2 && integerField(report.get(), "unsupportedBlocks") == 1);
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(report.get(), "materials")) == 3);
    for (const std::pair<std::string_view, uint16_t>& block : {
        std::pair<std::string_view, uint16_t>{"minecraft:stone", 0}, {"minecraft:stone", 4},
        {"minecraft:standing_sign", 15}, {"minecraft:wall_sign", 3}, {"minecraft:pale_oak_hanging_sign", 0x01da},
        {"minecraft:bamboo_fence_gate", 15}, {"minecraft:pale_oak_stairs", 7},
        {"minecraft:oak_door", 20}, {"minecraft:oak_door", 9}, {"minecraft:bamboo_trapdoor", 15}})
        assert(placementBlockArgument(block.first, block.second) ==
            build_import::formatPlacementBlockArgument(block.first, block.second));
}
