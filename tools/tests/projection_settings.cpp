#include "building/Projection.h"
#include "core/Json.h"

#include <cassert>
#include <iostream>

using namespace infinite;
using namespace infinite::building;

int main() {
    ProjectionSettings settings;
    assert(settings.blocksPerSecond == 20);
    const Json schema = ProjectionSettings::schema();
    bool found = false;
    for (const cJSON* row = schema->child; row; row = row->next) {
        if (stringField(row, "key") != "blocksPerSecond") continue;
        found = true;
        assert(integerField(row, "min") == 1 && integerField(row, "max") == 200000 && integerField(row, "default") == 20);
    }
    assert(found);
    const Json patch = parse(R"({"blocksPerSecond":250,"opacity":0.5})");
    settings.patch(*patch.get());
    assert(settings.blocksPerSecond == 250 && settings.opacity == 0.5);
    assert(integerField(settings.json().get(), "blocksPerSecond") == 250);
    for (const char* invalid : {R"({"blocksPerSecond":0})", R"({"blocksPerSecond":200001})"}) {
        const Json value = parse(invalid);
        bool rejected = false;
        try { settings.patch(*value.get()); }
        catch (const Error& error) { rejected = error.code == "invalid_argument"; }
        assert(rejected);
    }
    const BlockShape stair = projectionBlockShape("minecraft:oak_stairs", 0, "");
    assert(!stair.opaqueCube && stair.count == 2);
    const BlockShape slab = projectionBlockShape("minecraft:oak_slab", 8, "");
    assert(!slab.opaqueCube && slab.count == 1 && slab.boxes[0].min[1] == 0.5f);
    const BlockShape glass = projectionBlockShape("minecraft:glass", 0, "");
    assert(!glass.opaqueCube && glass.count == 1 && glass.cutout);
    const BlockShape poppy = projectionBlockShape("minecraft:poppy", 0, "");
    assert(poppy.kind == ShapeKind::Cross && !poppy.opaqueCube && poppy.cutout);
    const BlockShape grass = projectionBlockShape("minecraft:tallgrass", 1, "");
    assert(grass.kind == ShapeKind::Cross && !grass.opaqueCube && grass.cutout);
    const BlockShape wheat = projectionBlockShape("minecraft:wheat", 0, "");
    assert(wheat.kind == ShapeKind::Hash && !wheat.opaqueCube && wheat.cutout);
    const BlockShape rail = projectionBlockShape("minecraft:rail", 0, "");
    assert(rail.kind == ShapeKind::FlatFloor && !rail.opaqueCube && rail.cutout);
    const MaterialRequirement dblSlab = projectionMaterialKey("minecraft:double_wooden_slab", 2);
    assert(dblSlab.key == "birch_slab" && dblSlab.itemMultiplier == 2);
    const MaterialRequirement redstone = projectionMaterialKey("minecraft:redstone_wire", 0);
    assert(redstone.key == "redstone" && redstone.itemMultiplier == 1);
    const CanonicalBlock redWool = canonicalizeProjectionBlock("minecraft:wool", 14);
    assert(redWool.name == "red_wool");
    const CanonicalBlock grassBlock = canonicalizeProjectionBlock("minecraft:grass_block", 0);
    assert(grassBlock.name == "grass");
    assert(isProjectionAir("minecraft:air") && !isProjectionAir("minecraft:stone"));
    assert(settings.printerRate == 4 && settings.printerPullFromBackpack);
    std::cout << "PASS projection settings, shapes, material keys and bounds checks\n";
}
