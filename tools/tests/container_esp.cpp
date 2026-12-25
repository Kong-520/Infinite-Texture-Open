#include "services/ContainerEsp.h"
#include "render/GlowWireframe.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>
#include <vector>

using namespace infinite;
using namespace infinite::render;

namespace {
int checks = 0;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

bool near(double a, double b) {
    return std::abs(a - b) < 1e-6;
}

std::tuple<int, int, int, int, int, int> quantizeEdge(const Primitive& p) {
    auto q = [](double v) { return static_cast<int>(std::llround(v * 16.0)); };
    std::tuple<int, int, int> a{q(p.points[0]), q(p.points[1]), q(p.points[2])};
    std::tuple<int, int, int> b{q(p.points[3]), q(p.points[4]), q(p.points[5])};
    if (b < a) std::swap(a, b);
    return {std::get<0>(a), std::get<1>(a), std::get<2>(a), std::get<0>(b), std::get<1>(b), std::get<2>(b)};
}

void checkUniqueEdges(const std::vector<Primitive>& primitives, const char* label) {
    std::set<std::tuple<int, int, int, int, int, int>> seen;
    for (const Primitive& p : primitives) {
        const auto key = quantizeEdge(p);
        check(seen.insert(key).second, label);
    }
}

void classificationAndConfig() {
    check(ContainerEsp::classify("minecraft:chest") == ContainerEsp::Kind::Chest, "Chest classified");
    check(ContainerEsp::classify("minecraft:trapped_chest") == ContainerEsp::Kind::Chest, "Trapped chest classified");
    check(ContainerEsp::classify("minecraft:ender_chest") == ContainerEsp::Kind::EnderChest, "Ender chest classified");
    check(ContainerEsp::classify("minecraft:hopper") == ContainerEsp::Kind::Hopper, "Hopper classified");
    check(ContainerEsp::classify("minecraft:brewing_stand") == ContainerEsp::Kind::BrewingStand, "Brewing stand classified");
    check(ContainerEsp::classify("minecraft:decorated_pot") == ContainerEsp::Kind::DecoratedPot, "Decorated pot classified");
    for (const char* full : {"minecraft:barrel", "minecraft:furnace", "minecraft:lit_furnace",
                             "minecraft:blast_furnace", "minecraft:smoker", "minecraft:dispenser",
                             "minecraft:dropper", "minecraft:shulker_box", "minecraft:undyed_shulker_box",
                             "minecraft:cyan_shulker_box", "minecraft:crafter", "minecraft:chiseled_bookshelf"}) {
        check(ContainerEsp::classify(full) == ContainerEsp::Kind::FullBlock, full);
    }
    check(ContainerEsp::classify("minecraft:stone") == ContainerEsp::Kind::None, "Stone ignored");

    ContainerEsp esp;
    const Json schema = ContainerEsp::schema();
    check(cJSON_IsArray(schema.get()) && cJSON_GetArraySize(schema.get()) == 5, "Schema exposes 5 settings");
    const Json initStatus = esp.status(true);
    check(stringField(initStatus.get(), "color") == "#FFFFFF", "Default color is pure white");
    check(stringField(initStatus.get(), "wireMode") == "3d", "Default wireMode is 3d");

    for (const char* bad : {R"({"wireMode":"4d"})", R"({"color":"red"})", R"({"color":"#12345"})",
                            R"({"radius":4})", R"({"radius":40})", R"({"lineWidth":0})", R"({"lineWidth":6})",
                            R"({"throughWalls":1})"}) {
        Json raw = parse(bad);
        bool rejected = false;
        try { esp.configure(*raw, true); }
        catch (const Error& err) { rejected = err.code == "invalid_argument"; }
        check(rejected, "Invalid ContainerEsp config rejected");
    }

    Json good = parse(R"({"wireMode":"2.5d","color":"#00ffcc","radius":20,"lineWidth":3,"throughWalls":false})");
    const Json updated = esp.configure(*good, true);
    check(stringField(updated.get(), "wireMode") == "2.5d", "wireMode updated");
    check(stringField(updated.get(), "color") == "#00FFCC", "color normalized to uppercase hex");
    check(integerField(updated.get(), "radius") == 20, "radius updated");
    check(integerField(updated.get(), "lineWidth") == 3, "lineWidth updated");
}

void chestsAndDoubleChests() {
    ContainerEsp esp;
    esp.setEnabled(true, true);
    const ContainerEsp::Clock::time_point t0{};

    // Single chest exact Bedrock bounds: [0.0625, 0, 0.0625]..[0.9375, 0.875, 0.9375].
    check(esp.prepareSweep(1, 0, 0, 0, -64, 320, t0), "Single chest sweep");
    esp.advanceSweep(1, 0, 0, {{2, 4, 6, ContainerEsp::Kind::Chest}}, true, t0);
    std::vector<Primitive> edges;
    bool depthTest = true;
    esp.append(1, {10.0f, 10.0f, 10.0f}, t0, edges, depthTest);
    check(!depthTest && edges.size() == 12, "Single chest 3D emits 12 edges");
    checkUniqueEdges(edges, "Single chest 3D edges unique");
    double minX = 1e9, minY = 1e9, minZ = 1e9, maxX = -1e9, maxY = -1e9, maxZ = -1e9;
    for (const Primitive& e : edges) {
        check(e.color == 0xffffffffU, "Default chest glow color is pure white");
        minX = std::min({minX, e.points[0], e.points[3]});
        minY = std::min({minY, e.points[1], e.points[4]});
        minZ = std::min({minZ, e.points[2], e.points[5]});
        maxX = std::max({maxX, e.points[0], e.points[3]});
        maxY = std::max({maxY, e.points[1], e.points[4]});
        maxZ = std::max({maxZ, e.points[2], e.points[5]});
    }
    check(near(minX, 2.0625) && near(minY, 4.0) && near(minZ, 6.0625) &&
          near(maxX, 2.9375) && near(maxY, 4.875) && near(maxZ, 6.9375),
          "Single chest exact 0.875x0.875x0.875 bounds");

    // Double chest along X (both halves reported -> deduplicated into ONE seamless 1.875x0.875x0.875 box).
    check(esp.prepareSweep(2, 0, 0, 0, -64, 320, t0), "Double chest X sweep");
    esp.advanceSweep(2, 0, 0, {
        {10, 5, 20, ContainerEsp::Kind::Chest, true, 11, 5, 20},
        {11, 5, 20, ContainerEsp::Kind::Chest, true, 10, 5, 20}
    }, true, t0);
    edges.clear();
    esp.append(2, {20.0f, 20.0f, 30.0f}, t0, edges, depthTest);
    check(edges.size() == 12, "Double chest X emits exactly 12 edges (zero center seam)");
    checkUniqueEdges(edges, "Double chest X edges unique");
    minX = minY = minZ = 1e9; maxX = maxY = maxZ = -1e9;
    for (const Primitive& e : edges) {
        minX = std::min({minX, e.points[0], e.points[3]});
        minY = std::min({minY, e.points[1], e.points[4]});
        minZ = std::min({minZ, e.points[2], e.points[5]});
        maxX = std::max({maxX, e.points[0], e.points[3]});
        maxY = std::max({maxY, e.points[1], e.points[4]});
        maxZ = std::max({maxZ, e.points[2], e.points[5]});
    }
    check(near(minX, 10.0625) && near(minY, 5.0) && near(minZ, 20.0625) &&
          near(maxX, 11.9375) && near(maxY, 5.875) && near(maxZ, 20.9375),
          "Double chest X exact 1.875x0.875x0.875 bounds");

    // Double chest along Z in 2.5D mode (3 visible faces -> 9 unique edges, zero center seam).
    Json mode25 = parse(R"({"wireMode":"2.5d"})");
    esp.configure(*mode25, true);
    check(esp.prepareSweep(3, 0, 0, 0, -64, 320, t0), "Double chest Z sweep");
    esp.advanceSweep(3, 0, 0, {
        {0, 0, 0, ContainerEsp::Kind::Chest, true, 0, 0, 1},
        {0, 0, 1, ContainerEsp::Kind::Chest, true, 0, 0, 0}
    }, true, t0);
    edges.clear();
    esp.append(3, {5.0f, 5.0f, 5.0f}, t0, edges, depthTest);
    check(edges.size() == 9, "Double chest Z 2.5D (3 faces) emits 9 unique edges");
    checkUniqueEdges(edges, "Double chest Z 2.5D edges unique");
    minX = minY = minZ = 1e9; maxX = maxY = maxZ = -1e9;
    for (const Primitive& e : edges) {
        minX = std::min({minX, e.points[0], e.points[3]});
        minY = std::min({minY, e.points[1], e.points[4]});
        minZ = std::min({minZ, e.points[2], e.points[5]});
        maxX = std::max({maxX, e.points[0], e.points[3]});
        maxY = std::max({maxY, e.points[1], e.points[4]});
        maxZ = std::max({maxZ, e.points[2], e.points[5]});
    }
    check(near(minX, 0.0625) && near(minY, 0.0) && near(minZ, 0.0625) &&
          near(maxX, 0.9375) && near(maxY, 0.875) && near(maxZ, 1.9375),
          "Double chest Z exact 0.875x0.875x1.875 bounds");
}

void connectedFullBlockClusters() {
    // 1) Row of 3 barrels (3x1x1): merged into 1 cluster, 12 long collinear edges (no interior seams!).
    const std::vector<VoxelCluster> row = buildVoxelClusters({{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});
    check(row.size() == 1, "3 adjacent barrels form 1 cluster");
    check(row[0].wire3d.size() == 12, "3x1x1 cluster merges into exactly 12 edges");
    std::vector<Primitive> edges;
    appendCluster(row[0], WireMode::Wire3D, {0, 0, 0}, 0xffffffffU, 2.0f, edges);
    checkUniqueEdges(edges, "3x1x1 3D edges unique");
    int length3Edges = 0;
    for (const Primitive& e : edges) {
        const double len = std::abs(e.points[3] - e.points[0]) + std::abs(e.points[4] - e.points[1]) +
            std::abs(e.points[5] - e.points[2]);
        if (near(len, 3.0)) ++length3Edges;
    }
    check(length3Edges == 4, "All 4 X-edges merged into continuous length-3 segments");

    // 2.5D on 3x1x1 from (+5, +5, +5): 9 unique long edges (no interior seams!).
    edges.clear();
    appendCluster(row[0], WireMode::Wire25D, {5.0f, 5.0f, 5.0f}, 0xffffffffU, 2.0f, edges);
    check(edges.size() == 9, "3x1x1 2.5D (3 faces) emits 9 merged edges");
    checkUniqueEdges(edges, "3x1x1 2.5D edges unique");

    // 2) 2x2x1 flat wall of furnaces: still a rectangular prism -> 12 merged edges in 3D, 4 edges when viewed head-on!
    const std::vector<VoxelCluster> wall = buildVoxelClusters({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}});
    check(wall.size() == 1 && wall[0].wire3d.size() == 12, "2x2x1 wall merges into 12 outer prism edges");
    edges.clear();
    appendCluster(wall[0], WireMode::Wire25D, {1.0f, 1.0f, 10.0f}, 0xffffffffU, 2.0f, edges);
    check(edges.size() == 4, "2x2x1 wall viewed head-on in 2.5D emits 4 outer border edges (zero grid lines!)");
    checkUniqueEdges(edges, "2x2x1 head-on 2.5D unique");

    // 3) L-shaped cluster: (0,0,0), (1,0,0), (0,0,1) -> 6-sided L prism has 18 outer edges in 3D!
    const std::vector<VoxelCluster> lShape = buildVoxelClusters({{0, 0, 0}, {1, 0, 0}, {0, 0, 1}});
    check(lShape.size() == 1, "L-shape forms 1 cluster");
    check(lShape[0].wire3d.size() == 18, "L-shape prism has 18 crease edges (6 top + 6 bottom + 6 vertical)");
    // Looking straight down from above (+Y only): top L-polygon has 6 merged outer edges, zero internal seams!
    edges.clear();
    appendCluster(lShape[0], WireMode::Wire25D, {0.5f, 10.0f, 0.5f}, 0xffffffffU, 2.0f, edges);
    check(edges.size() == 6, "L-shape viewed from directly above in 2.5D has 6 outer polygon edges");
    checkUniqueEdges(edges, "L-shape top 2.5D unique");

    // 4) Non-full standalone container (hopper) next to barrel does NOT merge with barrel!
    ContainerEsp esp;
    esp.setEnabled(true, true);
    const ContainerEsp::Clock::time_point t0{};
    check(esp.prepareSweep(5, 0, 0, 0, -64, 320, t0), "Mixed container sweep");
    esp.advanceSweep(5, 0, 0, {
        {0, 0, 0, ContainerEsp::Kind::FullBlock},
        {1, 0, 0, ContainerEsp::Kind::Hopper}
    }, true, t0);
    edges.clear();
    bool depthTest = true;
    esp.append(5, {5.0f, 5.0f, 5.0f}, t0, edges, depthTest);
    check(edges.size() == 24, "Hopper stays standalone (12) and barrel stays standalone (12)");
}

} // namespace

int main() {
    classificationAndConfig();
    chestsAndDoubleChests();
    connectedFullBlockClusters();
    std::cout << "PASS " << checks << " Container ESP & GlowWireframe checks\n";
}
