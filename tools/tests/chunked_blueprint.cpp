#include "building/BlockMapper.h"
#include "building/BlockTransform.h"
#include "building/ChunkedBlueprint.h"
#include "building/ChunkedProjection.h"
#include "building/StreamingImport.h"
#include "core/Json.h"
#include "formats/StreamingParsers.h"
#include "formats/StreamingWriters.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace infinite;
using Clock = std::chrono::steady_clock;

std::string readFileText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw Error("test_io", "无法读取文件: " + path.string());
    return std::string(std::istreambuf_iterator<char>(in), {});
}

double elapsedMs(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

uint64_t peakRssKiB() {
    std::ifstream in("/proc/self/status");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("VmHWM:", 0) == 0) {
            uint64_t kb = 0;
            std::sscanf(line.c_str() + 6, "%llu", reinterpret_cast<unsigned long long*>(&kb));
            return kb;
        }
    }
    return 0;
}

formats::Bdx::RuntimeLookup loadRuntimeLookup(const std::filesystem::path& assetsDir) {
    static std::vector<formats::Bdx::RuntimeBlock> entries;
    if (entries.empty()) {
        const Json data = parse(readFileText(assetsDir / "data/bdx-runtime-117.json"));
        const cJSON* rows = cJSON_GetObjectItemCaseSensitive(data.get(), "entries");
        assert(cJSON_IsArray(rows));
        for (const cJSON* row = rows->child; row; row = row->next) {
            entries.push_back({cJSON_GetArrayItem(row, 0)->valuestring,
                static_cast<uint16_t>(cJSON_GetArrayItem(row, 1)->valueint)});
        }
    }
    return [](uint8_t pool, uint32_t id) -> formats::Bdx::RuntimeBlock {
        if (pool != 117 || id >= entries.size()) throw Error("bdx_runtime", "invalid runtime block");
        return entries[id];
    };
}

void testSpillMergeAndAirOverwrite(const std::filesystem::path& workDir, const building::BlockMapper& mapper) {
    const std::filesystem::path spool = workDir / "spill-test.cbs";
    building::ChunkedBlueprintBuilder builder(spool, "schem", "SpillTest", mapper);
    const uint32_t stone = builder.internPalette("minecraft:stone", {}, 0, false);
    const uint32_t planks = builder.internPalette("minecraft:oak_planks", {}, 0, false);
    const uint32_t glass = builder.internPalette("minecraft:glass", {}, 0, false);
    assert(stone > 0 && planks > 0 && glass > 0);

    // Touch 4500 distinct subchunks (> maxActiveSubchunks = 4096) to force spill bucket disk merge.
    constexpr int32_t kTotalChunks = 4500;
    for (int32_t i = 0; i < kTotalChunks; ++i) {
        const int32_t x = (i % 90) * 16 + 1;
        const int32_t z = (i / 90) * 16 + 2;
        builder.setBlock(x, 3, z, (i & 1) ? stone : planks);
    }
    // Overwrite earlier (already spilled!) blocks: erase chunk 0 to air, replace chunk 1 with glass.
    builder.setBlock(1, 3, 2, 0u);
    builder.setBlock(17, 3, 2, glass);

    auto bp = builder.finish();
    assert(bp->count() == static_cast<uint64_t>(kTotalChunks - 1));
    assert(!bp->findChunk(0, 0, 0).has_value());
    const auto c1 = bp->findChunk(1, 0, 0);
    assert(c1.has_value());
    std::array<uint32_t, 4096> grid{};
    bp->readSubchunkDense(*c1, grid);
    assert(grid[building::ChunkedBlueprint::coordsToLocal(1, 3, 2)] == glass);
    std::cout << "[PASS] Spill-merge across " << kTotalChunks << " subchunks + air overwrite verified\n";
}

void testAllFormatRoundTrips(const std::filesystem::path& workDir, const building::BlockMapper& mapper,
    const formats::Bdx::RuntimeLookup& runtime) {
    const std::filesystem::path spool = workDir / "rt-src.cbs";
    building::ChunkedBlueprintBuilder builder(spool, "schem", "RoundTrip", mapper);
    const uint32_t stone = builder.internPalette("minecraft:stone", {}, 0, false);
    const uint32_t oak = builder.internPalette("minecraft:oak_planks", {}, 0, false);
    const uint32_t glass = builder.internPalette("minecraft:glass", {}, 0, false);
    builder.setMonotoneY(true);
    for (int32_t y = 0; y < 24; ++y) {
        for (int32_t z = 0; z < 40; ++z) {
            for (int32_t x = 0; x < 40; ++x) {
                if (y == 0 || x == 0 || x == 39 || z == 0 || z == 39)
                    builder.setBlock(x, y, z, (y == 0) ? stone : ((x + z) % 5 == 0 ? glass : oak));
            }
        }
        if ((y & 15) == 15) builder.flushCompletedYSlice(y >> 4);
    }
    auto src = builder.finish();
    const uint64_t expectedBlocks = src->count();
    assert(expectedBlocks > 4000);

    for (const char* fmt : {"ibuild", "infinity", "schem", "litematic", "bdx"}) {
        const std::filesystem::path outFile = workDir / (std::string("rt.") + fmt);
        const uint64_t written = formats::streamWriteBlueprintFile(*src, fmt, outFile);
        assert(written > 0);
        auto parsed = formats::streamReadBuildingFile(outFile, fmt, "RT",
            workDir / (std::string("rt-read-") + fmt + ".cbs"), mapper, runtime);
        assert(parsed->count() == expectedBlocks);
        assert(parsed->dimensions() == src->dimensions());
        std::cout << "[PASS] Streaming write+read round-trip ." << fmt
                  << " (" << written << " bytes, " << parsed->count() << " blocks)\n";
    }

    // Verify StreamingImport serpentine regions, feedback mute/restore, auto-TP hops, and cuboid merging.
    building::StreamingImport imp(src, {100, 64, -200}, building::Document::Position{-100, 64, -200});
    assert(imp.totalBlocks() == expectedBlocks);
    assert(imp.regionCount() >= 1);
    const std::vector<std::string> cmds = imp.compileRegion(0);
    assert(cmds.size() >= 6);
    assert(cmds[0] == "/gamerule sendcommandfeedback false");
    assert(cmds[1].rfind("/tickingarea remove", 0) == 0);
    assert(cmds[2].rfind("/tickingarea add", 0) == 0);
    assert(cmds[3].rfind("/tp @s ", 0) == 0);
    assert(cmds[4].rfind("/tp @s ", 0) == 0); // 200+ block start distance triggers intermediate hop + final TP
    const std::vector<std::string> lastCmds = imp.compileRegion(imp.regionCount() - 1);
    assert(lastCmds.size() >= 2);
    assert(lastCmds[lastCmds.size() - 2] == "/tickingarea remove infinitecz_build");
    assert(lastCmds.back() == "/gamerule sendcommandfeedback true");
    assert(imp.collectAllPlacements().size() == expectedBlocks);
    std::cout << "[PASS] StreamingImport: " << imp.regionCount() << " regions, "
              << cmds.size() << " cmds in region 0 (gamerule + tickingarea + multi-hop tp)\n";

    // Verify ChunkedProjection async loading, meshing, match updates, counters, and targets().
    building::ChunkedProjection proj(src);
    std::vector<uint32_t> dirs;
    for (uint32_t i = 0; i < src->chunks().size(); ++i) dirs.push_back(i);
    std::vector<uint32_t> versions, missing;
    proj.queryVisibleVersions(dirs, versions, missing);
    assert(missing.size() == dirs.size());
    proj.requestChunks(missing);
    for (int wait = 0; wait < 200; ++wait) {
        proj.queryVisibleVersions(dirs, versions, missing);
        if (missing.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(missing.empty());
    render::ProjectionChunkMesh mesh;
    uint32_t mVer = 0;
    building::ProjectionSettings settings;
    assert(proj.buildChunkMesh(0, {100, 64, -200}, settings, nullptr, mesh, mVer));
    assert(mVer >= 1 && !mesh.solidQuads.empty());

    const auto c0 = proj.getResident(0);
    assert(c0 != nullptr && !c0->nonAirIndices.empty());
    const uint16_t sampleIdx = c0->nonAirIndices[0];
    std::array<building::ChunkedProjection::MatchUpdate, 1> upd{{{0u, sampleIdx, building::MatchState::Exact}}};
    proj.applyMatchUpdates(upd);
    uint64_t matched = 0, wrong = 0;
    proj.matchStats(matched, wrong);
    assert(matched == 1 && wrong == 0);
    const ProjectionPrinter::Counters pc = proj.printerCounters({100, 64, -200}, settings);
    assert(pc.placed == 1 && pc.total + pc.skipped == expectedBlocks);

    const Json tgts = proj.targets({100, 64, -200}, {100, 64, -200}, {105, 66, -195}, 0, 16);
    const cJSON* rows = cJSON_GetObjectItemCaseSensitive(tgts.get(), "targets");
    assert(cJSON_IsArray(rows) && cJSON_GetArraySize(rows) > 0);
    std::cout << "[PASS] ChunkedProjection: " << dirs.size() << " chunks meshed, "
              << mesh.solidQuads.size() << " quads in chunk 0, counters & targets OK\n";
}

void testShapesAndConnections(const std::filesystem::path& workDir, const building::BlockMapper& mapper) {
    const std::filesystem::path spool = workDir / "shapes-conn.cbs";
    building::ChunkedBlueprintBuilder builder(spool, "schem", "ShapesConn", mapper);
    const uint32_t stone = builder.internPalette("minecraft:stone", {}, 0, false);
    const uint32_t pane = builder.internPalette("minecraft:glass_pane", {}, 0, false);
    const uint32_t stainedPane = builder.internPalette("minecraft:blue_stained_glass_pane", {}, 0, false);
    const uint32_t fence = builder.internPalette("minecraft:oak_fence", {}, 0, false);
    const uint32_t wall = builder.internPalette("minecraft:cobblestone_wall", {}, 0, false);
    const uint32_t wire = builder.internPalette("minecraft:tripwire", {}, 0, false);
    const uint32_t hook = builder.internPalette("minecraft:tripwire_hook", "[facing=south]", 0, false);
    const uint32_t slabTop = builder.internPalette("minecraft:blackstone_slab", "[type=top]", 0, false);
    const uint32_t doubleSlab = builder.internPalette("minecraft:blackstone_slab", "[type=double]", 0, false);
    const uint32_t roseLower = builder.internPalette("minecraft:rose_bush", "[half=lower]", 0, false);
    const uint32_t roseUpper = builder.internPalette("minecraft:rose_bush", "[half=upper]", 0, false);
    const uint32_t legacyUpper = builder.internPalette("minecraft:double_plant", {}, 8, true);

    // Connected panes across chunk boundary: x=14 (pane), x=15 (pane), x=16 (stone in chunk 1,0,0), plus stacked pane at (15,1,0).
    builder.setBlock(14, 0, 0, pane);
    builder.setBlock(15, 0, 0, pane);
    builder.setBlock(16, 0, 0, stone);
    builder.setBlock(15, 1, 0, pane);
    // Isolated stained pane at (2,0,2).
    builder.setBlock(2, 0, 2, stainedPane);
    // Connected fence pair + wall pair.
    builder.setBlock(4, 0, 4, fence);
    builder.setBlock(5, 0, 4, fence);
    builder.setBlock(4, 0, 7, wall);
    builder.setBlock(5, 0, 7, wall);
    // Tripwire hook + connected wire at (8,0,8..9).
    builder.setBlock(8, 0, 8, hook);
    builder.setBlock(8, 0, 9, wire);
    // Slabs + double plant (modern + legacy upper inheriting from lower).
    builder.setBlock(10, 0, 2, slabTop);
    builder.setBlock(11, 0, 2, doubleSlab);
    builder.setBlock(10, 0, 6, roseLower);
    builder.setBlock(10, 1, 6, roseUpper);
    builder.setBlock(11, 0, 6, roseLower);
    builder.setBlock(11, 1, 6, legacyUpper);

    auto bp = builder.finish();
    const auto& pal = bp->palette();
    assert(pal[pane - 1].shape.connect == building::ConnectKind::Pane);
    assert(pal[stainedPane - 1].shape.connect == building::ConnectKind::Pane);
    assert(pal[fence - 1].shape.connect == building::ConnectKind::Fence);
    assert(pal[wall - 1].shape.connect == building::ConnectKind::Wall);
    assert(pal[wire - 1].shape.kind == building::ShapeKind::Tripwire);
    assert(pal[hook - 1].shape.kind == building::ShapeKind::TripwireHook);
    assert(!pal[slabTop - 1].shape.opaqueCube && pal[slabTop - 1].shape.boxes[0].min[1] == 0.5f);
    assert(pal[doubleSlab - 1].shape.opaqueCube);
    assert(pal[roseUpper - 1].bedrockAux == (4u | 8u));
    assert(pal[legacyUpper - 1].shape.doublePlantUpperLegacy);

    // Build mock texture pack so legacy double_plant:8 inheritance from lower block's slot 1 can be asserted.
    render::ProjectionTexturePack texPack;
    texPack.tileSize = 16;
    texPack.layerCount = 32;
    texPack.materialFaceLayers.assign(pal.size() * 6u, 1u);
    texPack.materialFaceLayers[(roseLower - 1) * 6u + 0] = 10u; // bottom
    texPack.materialFaceLayers[(roseLower - 1) * 6u + 1] = 11u; // top
    texPack.materialFaceLayers[(roseLower - 1) * 6u + 2] = 11u; // no extra overlay
    texPack.materialFaceLayers[(legacyUpper - 1) * 6u + 0] = 20u; // default sunflower top if uninherited

    building::ChunkedProjection proj(bp);
    const auto c0 = bp->findChunk(0, 0, 0);
    const auto c1 = bp->findChunk(1, 0, 0);
    assert(c0 && c1);
    proj.ensureResidentSync(*c0);
    proj.ensureResidentSync(*c1);
    render::ProjectionChunkMesh mesh;
    uint32_t ver = 0;
    building::ProjectionSettings settings;
    assert(proj.buildChunkMesh(*c0, {0, 0, 0}, settings, &texPack, mesh, ver));

    // Verify pane at (15,0,0) merged into full-width [0..1] bar along X (connected to x=14 pane & cross-chunk x=16 stone).
    bool sawFullWidthPaneAt15 = false;
    bool sawInheritedRoseTop = false;
    bool sawThinTripwire = false;
    for (const render::ProjectionQuad& q : mesh.cutoutQuads) {
        if (q.origin[0] >= 15.0f && q.origin[0] <= 16.0f && q.origin[1] == 0.0f &&
            q.origin[2] >= 0.4f && q.origin[2] <= 0.6f &&
            (q.axisU[0] == 1.0f || q.axisU[0] == -1.0f)) {
            sawFullWidthPaneAt15 = true;
        }
        if (q.origin[0] > 11.0f && q.origin[0] < 12.0f && q.origin[1] == 1.0f &&
            q.origin[2] > 6.0f && q.origin[2] < 7.0f && q.layer == 11u) {
            sawInheritedRoseTop = true;
        }
        if (q.origin[0] >= 8.0f && q.origin[0] < 9.0f && q.origin[1] > 0.05f && q.origin[1] < 0.15f &&
            q.origin[2] >= 9.0f && q.origin[2] <= 10.0f) {
            sawThinTripwire = true;
        }
    }
    assert(sawFullWidthPaneAt15);
    assert(sawInheritedRoseTop);
    assert(sawThinTripwire);
    std::cout << "[PASS] Projection shapes, cross-chunk pane connection, tripwire/hook & legacy double_plant verified\n";
}

void testBlockTransform() {
    const std::array<int32_t, 3> bmin{0, 0, 0};
    const std::array<int32_t, 3> bmax{5, 3, 7};
    for (int rx : {0, 90, 180, 270}) {
        for (int ry : {0, 90, 180, 270}) {
            const auto xf = building::makeBlockTransform(rx, ry, bmin, bmax);
            const auto bounds = building::transformedBounds(xf, bmin, bmax);
            assert(bounds.min == bmin);
            for (int f = 0; f < 6; ++f) {
                assert(xf.invFaceMap[xf.faceMap[f]] == f);
            }
            for (int32_t x = bmin[0]; x <= bmax[0]; ++x) {
                for (int32_t y = bmin[1]; y <= bmax[1]; ++y) {
                    for (int32_t z = bmin[2]; z <= bmax[2]; ++z) {
                        const auto t = xf.applyPoint(x, y, z);
                        assert(t[0] >= bounds.min[0] && t[0] <= bounds.max[0]);
                        assert(t[1] >= bounds.min[1] && t[1] <= bounds.max[1]);
                        assert(t[2] >= bounds.min[2] && t[2] <= bounds.max[2]);
                        const auto inv = xf.inversePoint(t[0], t[1], t[2]);
                        assert(inv[0] == x && inv[1] == y && inv[2] == z);
                    }
                }
            }
            const auto box = building::rotateBox(xf, {{0.0f, 0.0f, 0.0f}, {0.5f, 1.0f, 0.25f}});
            assert(box.min[0] >= 0.0f && box.max[0] <= 1.0f && box.min[0] < box.max[0]);
            assert(box.min[1] >= 0.0f && box.max[1] <= 1.0f && box.min[1] < box.max[1]);
            assert(box.min[2] >= 0.0f && box.max[2] <= 1.0f && box.min[2] < box.max[2]);
        }
    }
    assert(building::rotateAux("minecraft:oak_stairs", 0, 0, 90) == 2);
    assert(building::rotateAux("minecraft:oak_log", 0, 90, 0) == 8);
    std::cout << "[PASS] BlockTransform 16 angle combinations bijection, bounds, faceMap, rotateBox & rotateAux verified\n";
}

void testRealUserFiles(const std::filesystem::path& workDir, const building::BlockMapper& mapper,
    const formats::Bdx::RuntimeLookup& runtime, const std::vector<std::string>& files) {
    for (size_t i = 0; i < files.size(); ++i) {
        const std::filesystem::path p(files[i]);
        std::string ext = p.extension().string();
        if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
        for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        const auto t0 = Clock::now();
        auto bp = formats::streamReadBuildingFile(p, ext, p.filename().string(),
            workDir / ("real-" + std::to_string(i) + ".cbs"), mapper, runtime);
        const double ms = elapsedMs(t0);
        const auto dims = bp->dimensions();
        building::StreamingImport imp(bp, {0, 64, 0});
        const auto reg0 = imp.compileRegion(0);
        std::cout << "[PASS] Real file " << p.filename().string() << ": "
                  << dims[0] << "x" << dims[1] << "x" << dims[2] << ", "
                  << bp->count() << " blocks, " << bp->chunks().size() << " subchunks, "
                  << imp.regionCount() << " regions (" << reg0.size() << " cmds in r0) in "
                  << ms << " ms\n";
    }
}

void runBenchmark100M(const std::filesystem::path& workDir, const building::BlockMapper& mapper,
    const formats::Bdx::RuntimeLookup& runtime) {
    // 500 x 200 x 1000 = 100,000,000 voxels!
    constexpr int32_t kW = 500, kH = 200, kL = 1000;
    constexpr uint64_t kTotalVoxels = uint64_t{kW} * uint64_t{kH} * uint64_t{kL};
    const std::filesystem::path schemPath = workDir / "bench-100m.schem";

    // Step 1: Stream-generate a real 100,000,000-voxel gzipped Sponge v2 .schem on disk.
    const auto tGen = Clock::now();
    {
        formats::FileByteWriter rawFile(schemPath, "bench_io");
        formats::GzipByteWriter gz(rawFile, "bench_io", 1); // fast gzip level 1
        auto writeBe16 = [&](uint16_t v) { uint8_t b[2]{uint8_t(v >> 8), uint8_t(v)}; gz.write(b, 2); };
        auto writeBe32 = [&](uint32_t v) { uint8_t b[4]{uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}; gz.write(b, 4); };
        auto writeStr = [&](std::string_view s) {
            writeBe16(static_cast<uint16_t>(s.size()));
            gz.write(reinterpret_cast<const uint8_t*>(s.data()), s.size());
        };
        auto writeTag = [&](uint8_t id, std::string_view name) { gz.writeU8(id); writeStr(name); };

        writeTag(10, "Schematic");
        writeTag(3, "Version"); writeBe32(2);
        writeTag(3, "DataVersion"); writeBe32(3465);
        writeTag(2, "Width"); writeBe16(kW);
        writeTag(2, "Height"); writeBe16(kH);
        writeTag(2, "Length"); writeBe16(kL);
        writeTag(3, "PaletteMax"); writeBe32(5);
        writeTag(10, "Palette");
        writeTag(3, "minecraft:air"); writeBe32(0);
        writeTag(3, "minecraft:stone"); writeBe32(1);
        writeTag(3, "minecraft:oak_planks"); writeBe32(2);
        writeTag(3, "minecraft:bricks"); writeBe32(3);
        writeTag(3, "minecraft:glass"); writeBe32(4);
        gz.writeU8(0); // end Palette

        writeTag(7, "BlockData");
        writeBe32(static_cast<uint32_t>(kTotalVoxels)); // all 5 palette IDs fit in 1 byte varint!
        std::vector<uint8_t> row(static_cast<size_t>(kW) * 16u);
        // 100% solid structured city blocks (alternating material every 16x16x16 + glass strips) = 100,000,000 real non-air blocks!
        for (int32_t y = 0; y < kH; ++y) {
            for (int32_t z0 = 0; z0 < kL; z0 += 16) {
                const int32_t zSpan = std::min(16, kL - z0);
                for (int32_t dz = 0; dz < zSpan; ++dz) {
                    const uint8_t baseMat = static_cast<uint8_t>(1 + (((y >> 4) + ((z0 + dz) >> 4)) & 3));
                    std::memset(row.data() + static_cast<size_t>(dz) * kW, baseMat, kW);
                }
                gz.write(row.data(), static_cast<size_t>(zSpan) * kW);
            }
        }
        gz.writeU8(0); // end root
        gz.finish();
        rawFile.finish();
    }
    const double genMs = elapsedMs(tGen);
    const uint64_t schemSize = std::filesystem::file_size(schemPath);
    std::cout << "[BENCH] Generated 100M-block .schem (" << kW << "x" << kH << "x" << kL
              << ", " << schemSize << " bytes gzip) in " << genMs << " ms\n";

    // Step 2: Stream-parse 100,000,000 blocks into .cbs spool!
    const auto tParse = Clock::now();
    auto bp = formats::streamReadBuildingFile(schemPath, "schem", "Bench100M",
        workDir / "bench-100m.cbs", mapper, runtime);
    const double parseMs = elapsedMs(tParse);
    const uint64_t rssAfterParse = peakRssKiB();
    assert(bp->count() == kTotalVoxels);
    const uint64_t spoolSize = std::filesystem::file_size(bp->spoolPath());
    std::cout << "[BENCH] Parsed 100,000,000 blocks in " << parseMs << " ms ("
              << (100000.0 / parseMs) << " M blocks/s), "
              << bp->chunks().size() << " subchunks, spool=" << (spoolSize / (1024.0 * 1024.0))
              << " MiB, PeakRSS=" << (rssAfterParse / 1024.0) << " MiB\n";

    // Step 3: Material report in O(palette).
    const auto tMat = Clock::now();
    const Json report = bp->materialReport();
    const double matMs = elapsedMs(tMat);
    assert(report != nullptr);
    std::cout << "[BENCH] Material report: " << matMs << " ms\n";

    // Step 4: StreamingImport init + compile first region.
    const auto tImp = Clock::now();
    building::StreamingImport imp(bp, {0, 64, 0});
    const double impInitMs = elapsedMs(tImp);
    const auto tReg = Clock::now();
    const std::vector<std::string> reg0 = imp.compileRegion(0);
    const double reg0Ms = elapsedMs(tReg);
    assert(imp.totalBlocks() == kTotalVoxels && imp.regionCount() > 100 && !reg0.empty());
    std::cout << "[BENCH] StreamingImport init=" << impInitMs << " ms (" << imp.regionCount()
              << " regions), compileRegion(0)=" << reg0Ms << " ms (" << reg0.size() << " cmds)\n";

    // Step 5: Windowed ChunkedProjection around camera (128 visible subchunks).
    const auto tProj = Clock::now();
    building::ChunkedProjection proj(bp);
    const double projInitMs = elapsedMs(tProj);
    std::vector<uint32_t> window;
    for (int32_t cy = 0; cy < 8; ++cy) {
        for (int32_t cz = 0; cz < 4; ++cz) {
            for (int32_t cx = 0; cx < 4; ++cx) {
                if (auto d = bp->findChunk(cx, cy, cz)) window.push_back(*d);
            }
        }
    }
    const auto tLoad = Clock::now();
    proj.requestChunks(window);
    std::vector<uint32_t> vers, miss;
    for (int i = 0; i < 400; ++i) {
        proj.queryVisibleVersions(window, vers, miss);
        if (miss.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assert(miss.empty());
    render::ProjectionChunkMesh mesh;
    building::ProjectionSettings settings;
    size_t totalQuads = 0;
    for (uint32_t dir : window) {
        uint32_t ver = 0;
        assert(proj.buildChunkMesh(dir, {0, 64, 0}, settings, nullptr, mesh, ver));
        totalQuads += mesh.solidQuads.size() + mesh.cutoutQuads.size();
    }
    const double windowMs = elapsedMs(tLoad);
    const auto tCnt = Clock::now();
    const ProjectionPrinter::Counters cnt = proj.printerCounters({0, 64, 0}, settings);
    const double cntMs = elapsedMs(tCnt);
    assert(cnt.total + cnt.skipped == kTotalVoxels);
    std::cout << "[BENCH] ChunkedProjection init=" << projInitMs << " ms, 128-chunk load+mesh="
              << windowMs << " ms (" << totalQuads << " quads), printerCounters=" << cntMs << " ms\n";

    // Step 6: Streaming export 100,000,000 blocks -> .ibuild directly from .cbs spool.
    const std::filesystem::path outIbuild = workDir / "bench-100m.IBuild";
    const auto tExp = Clock::now();
    const uint64_t ibuildBytes = formats::streamWriteBlueprintFile(*bp, "ibuild", outIbuild);
    const double expMs = elapsedMs(tExp);
    const uint64_t finalPeakRss = peakRssKiB();
    assert(ibuildBytes > 200000000ULL);
    std::cout << "[BENCH] Stream-exported 100M blocks -> .IBuild (" << (ibuildBytes / (1024.0 * 1024.0))
              << " MiB) in " << expMs << " ms, Final PeakRSS=" << (finalPeakRss / 1024.0) << " MiB\n";

    // Strictly verify memory ceiling (< 96 MiB for 100,000,000 blocks!).
    assert(finalPeakRss < 96ULL * 1024ULL);
    std::filesystem::remove(schemPath);
    std::filesystem::remove(outIbuild);
    std::cout << "[PASS] 100,000,000-block end-to-end streaming benchmark PASSED under 96 MiB RSS!\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: chunked_blueprint <correctness|benchmark100m> <assetsDir> <workDir> [realFiles...]\n";
        return 2;
    }
    const std::string mode = argv[1];
    const std::filesystem::path assetsDir = argv[2];
    const std::filesystem::path workDir = argv[3];
    std::filesystem::create_directories(workDir);

    const Json mappingJson = parse(readFileText(assetsDir / "data/block-mapping.json"));
    const building::BlockMapper mapper(*mappingJson);
    const formats::Bdx::RuntimeLookup runtime = loadRuntimeLookup(assetsDir);

    if (mode == "correctness") {
        testBlockTransform();
        testSpillMergeAndAirOverwrite(workDir, mapper);
        testAllFormatRoundTrips(workDir, mapper, runtime);
        testShapesAndConnections(workDir, mapper);
        std::vector<std::string> realFiles;
        for (int i = 4; i < argc; ++i) realFiles.emplace_back(argv[i]);
        if (!realFiles.empty()) testRealUserFiles(workDir, mapper, runtime, realFiles);
        return 0;
    }
    if (mode == "benchmark100m") {
        runBenchmark100M(workDir, mapper, runtime);
        return 0;
    }
    std::cerr << "unknown mode: " << mode << "\n";
    return 2;
}
