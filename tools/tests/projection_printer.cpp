#include "services/ProjectionPrinter.h"
#include "building/Projection.h"
#include <cassert>
#include <cstdio>

namespace infinite::building {
static std::vector<Document::Block> gTestBlocks;
void Document::visit(const std::function<void(const Block&)>& consumer) const {
    for (const Block& b : gTestBlocks) consumer(b);
}
BlockMapper::Spec BlockMapper::map(const Document::Block& b) const {
    BlockMapper::Spec spec{};
    spec.identifier = b.identifier;
    spec.aux = b.aux;
    return spec;
}
}

using namespace infinite;
using namespace infinite::building;

int main() {
    assert(ProjectionPrinter::isPlaceable("oak_planks"));
    assert(ProjectionPrinter::isPlaceable("poppy"));
    assert(!ProjectionPrinter::isPlaceable("air"));
    assert(!ProjectionPrinter::isPlaceable("water"));
    assert(!ProjectionPrinter::isPlaceable("bedrock"));
    assert(!ProjectionPrinter::isPlaceable("command_block"));

    assert(ProjectionPrinter::isUnsafeSupport("chest"));
    assert(ProjectionPrinter::isUnsafeSupport("furnace"));
    assert(ProjectionPrinter::isUnsafeSupport("oak_door"));
    assert(ProjectionPrinter::isUnsafeSupport("short_grass"));
    assert(!ProjectionPrinter::isUnsafeSupport("stone"));
    assert(!ProjectionPrinter::isUnsafeSupport("oak_planks"));

    assert(ProjectionPrinter::intersectsPlayerAabb({0, 64, 0}, {0.5, 64.0, 0.5}));
    assert(ProjectionPrinter::intersectsPlayerAabb({0, 65, 0}, {0.5, 64.0, 0.5}));
    assert(!ProjectionPrinter::intersectsPlayerAabb({0, 63, 0}, {0.5, 64.0, 0.5}));
    assert(!ProjectionPrinter::intersectsPlayerAabb({2, 64, 0}, {0.5, 64.0, 0.5}));

    const auto bottom = ProjectionPrinter::chooseSupport({1, 65, 0}, {0.5, 65.62, 0.5},
        [](const std::array<int32_t, 3>& p) { return p == std::array<int32_t, 3>{1, 64, 0}; });
    assert(bottom && bottom->supportPos == (std::array<int32_t, 3>{1, 64, 0}) && bottom->face == 1);

    const auto tooFar = ProjectionPrinter::chooseSupport({20, 65, 0}, {0.5, 65.62, 0.5},
        [](const std::array<int32_t, 3>&) { return true; });
    assert(!tooFar);

    assert(ProjectionPrinter::stepInterval(4).count() == 250);
    assert(ProjectionPrinter::stepInterval(20).count() == 50);
    assert(ProjectionPrinter::stepInterval(1).count() == 1000);

    // Verify 2 adjacent stone cubes cull shared interior face, while Cross poppy / Hash wheat / FlatFloor rail
    // emit native-like non-cube cutout quads with zero box outlines.
    gTestBlocks = {
        {{0, 0, 0}, "minecraft:stone", {}, 0, true},
        {{1, 0, 0}, "minecraft:stone", {}, 0, true},
        {{2, 0, 0}, "minecraft:poppy", {}, 0, true},
        {{3, 0, 0}, "minecraft:wheat", {}, 0, true},
        {{4, 0, 0}, "minecraft:rail", {}, 0, true},
    };
    Document doc{};
    const Projection proj(doc);
    assert(proj.count() == 5);
    assert(proj.chunks3d().size() == 1);
    render::ProjectionChunkMesh mesh;
    ProjectionSettings style;
    proj.buildChunkMesh(0, {0, 64, 0}, style, {}, nullptr, mesh);
    assert(mesh.solidQuads.size() == 10);            // 2 adjacent stone cubes: 12 - 2 shared faces = 10
    assert(mesh.cutoutQuads.size() == 2 + 4 + 1);    // poppy (2 cross) + wheat (4 hash) + rail (1 flat)
    assert(mesh.outlineVertices.size() == 48);       // 2 stone cubes * 12 edges * 2 verts (0 for plants/rails)

    std::puts("PASS projection printer legality, support selection, AABB and cross/hash/rail chunk mesh checks");
}
