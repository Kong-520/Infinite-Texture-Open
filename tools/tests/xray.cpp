#include "game/Xray.h"
#include "game/EngineTypes.h"
#include "game/generated/Layout.h"
#include <array>
#include <iostream>
#include <vector>

using namespace infinite;
using namespace infinite::game;

namespace {
int checks = 0, installations = 0, originals = 0;
bool authorized = true;
int (*replacement)(void*, void*, void*, void*) = nullptr;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

int stockLayer(void*, void*, void*, void*) { ++originals; return 7; }

int callLayer(void* block) {
    return replacement(block, nullptr, nullptr, nullptr);
}

void policies() {
    for (const auto name : {"gold_ore", "tile.minecraft:water", "minecraft:lava", "portal", "ancient_debris",
        "command_block", "structure_block", "bedrock", "border_block", "amethyst_block", "allow", "deny"})
        check(Xray::preserve(name), "Legacy visible block rule");
    for (const auto name : {"stone", "minecraft:dirt", "allow_extra", "deny_extra", "stone_bricks"})
        check(!Xray::preserve(name), "Legacy transparent block rule");
    check(!Xray::preserve("minecraft:coal_ore", false) && !Xray::preserve("minecraft:copper_ore", false),
          "Common ores hidden when showCommonOres=false");
    check(Xray::preserve("minecraft:diamond_ore", false), "Rare ores preserved when showCommonOres=false");
}

void lifecycle() {
    auth::Session session{"", "", "", 0};
    Xray xray(session);
    try { xray.setEnabled(true); throw std::runtime_error("Unavailable hook accepted enable"); }
    catch (const Error& error) { check(error.code == "feature_unavailable", "Hook availability boundary"); }
    Signatures signatures({});
    HookManager hooks;
    xray.install(signatures, hooks);
    xray.install(signatures, hooks);
    check(installations == 1, "One render layer hook");
    std::array<unsigned char, abi::BlockLegacy_nameOffset + sizeof(EngineString)> block{};
    EngineString shortName;
    shortName.bytes[0] = 10;
    std::memcpy(shortName.bytes.data() + 1, "stone", 5);
    std::memcpy(block.data() + abi::BlockLegacy_nameOffset, &shortName, sizeof(shortName));
    check(callLayer(block.data()) == 7, "Disabled hook invokes original");
    check(!xray.consumeRebuildRequest(), "No rebuild before toggle");
    xray.setEnabled(true);
    check(xray.consumeRebuildRequest(), "Enabling transparent mode requests chunk rebuild");
    check(!xray.consumeRebuildRequest(), "Rebuild request consumed once");
    const auto prior = originals;
    check(callLayer(block.data()) == 16 && originals == prior, "Enabled ordinary block is transparent");
    std::string ore = "tile.minecraft:deepslate_diamond_ore";
    EngineString longName;
    longName.bytes[0] = 1;
    const auto length = ore.size();
    const auto data = ore.data();
    std::memcpy(longName.bytes.data() + 8, &length, sizeof(length));
    std::memcpy(longName.bytes.data() + 16, &data, sizeof(data));
    std::memcpy(block.data() + abi::BlockLegacy_nameOffset, &longName, sizeof(longName));
    check(callLayer(block.data()) == 7, "Long engine string keeps ore native layer");
    authorized = false;
    std::memcpy(block.data() + abi::BlockLegacy_nameOffset, &shortName, sizeof(shortName));
    check(callLayer(block.data()) == 7, "Expired authorization invokes original");
    check(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(xray.status().get(), "enabled")), "Status reflects authorization");
    authorized = true;
    xray.setEnabled(false);
    check(xray.consumeRebuildRequest(), "Disabling transparent mode requests chunk rebuild");
    check(callLayer(block.data()) == 7, "Disable restores stock behavior");

    // Outline mode keeps blocks solid (render layer unchanged) while enabling 3D/2.5D ore outlines.
    Json outlineCfg = parse(R"({"mode":"outline","wireMode":"2.5d","radius":16,"lineWidth":3,"throughWalls":true,"showCommonOres":false})");
    xray.configure(*outlineCfg, true);
    xray.setEnabled(true, true);
    check(!xray.consumeRebuildRequest(), "Outline-only mode does not force chunk rebuild");
    check(callLayer(block.data()) == 7, "Outline mode keeps stock render layer");
    check(xray.renders(), "Outline mode enables ore outline rendering");
    const Json outlineStatus = xray.status(true);
    check(stringField(outlineStatus.get(), "mode") == "outline", "Status reports outline mode");
    check(stringField(outlineStatus.get(), "wireMode") == "2.5d", "Status reports wireMode");
    check(integerField(outlineStatus.get(), "radius") == 16, "Status reports configured radius");
    check(integerField(outlineStatus.get(), "lineWidth") == 3, "Status reports configured lineWidth");
    check(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(outlineStatus.get(), "showCommonOres")),
          "Status reports showCommonOres");

    // Hybrid mode activates both transparent render layer and ore outlines, triggering rebuild.
    Json hybridCfg = parse(R"({"mode":"hybrid","throughWalls":false})");
    xray.configure(*hybridCfg, true);
    check(xray.consumeRebuildRequest(), "Switching outline->hybrid requests chunk rebuild");
    check(callLayer(block.data()) == 16, "Hybrid mode hides ordinary blocks");
    check(xray.renders(), "Hybrid mode keeps ore outline rendering active");
    Json commonOn = parse(R"({"showCommonOres":true})");
    xray.configure(*commonOn, true);
    check(xray.consumeRebuildRequest(), "Changing showCommonOres in transparent mode requests chunk rebuild");

    // Reject invalid settings explicitly (never clamp silently).
    for (const char* bad : {
             R"({"mode":"unknown"})",
             R"({"wireMode":"2d"})",
             R"({"radius":4})",
             R"({"radius":64})",
             R"({"lineWidth":0})",
             R"({"lineWidth":6})",
             R"({"throughWalls":"yes"})",
             R"({"showCommonOres":1})"}) {
        Json badJson = parse(bad);
        bool rejected = false;
        try { xray.configure(*badJson, true); }
        catch (const Error& error) { rejected = (error.code == "invalid_argument"); }
        check(rejected, std::string("Invalid xray config rejected: ").append(bad).c_str());
    }

    // Verify schema exposes all 6 fields cleanly.
    const Json schema = Xray::schema();
    check(cJSON_IsArray(schema.get()) && cJSON_GetArraySize(schema.get()) == 6, "Xray schema exposes 6 settings");

    xray.reset(true);
    check(xray.consumeRebuildRequest(), "Session reset while transparent requests chunk rebuild");
    check(!xray.renders() && callLayer(block.data()) == 7, "Session reset disables xray");
}

void oreClassificationAndSweeps() {
    check(OreOutline::classify("minecraft:ancient_debris") == OreOutline::Kind::AncientDebris, "Ancient debris");
    check(OreOutline::classify("tile.minecraft:deepslate_diamond_ore") == OreOutline::Kind::Diamond, "Deepslate diamond");
    check(OreOutline::classify("minecraft:emerald_ore") == OreOutline::Kind::Emerald, "Emerald");
    check(OreOutline::classify("minecraft:nether_gold_ore") == OreOutline::Kind::Gold, "Nether gold");
    check(OreOutline::classify("minecraft:budding_amethyst") == OreOutline::Kind::Amethyst, "Amethyst");
    check(OreOutline::classify("minecraft:lit_deepslate_redstone_ore") == OreOutline::Kind::Redstone, "Lit redstone");
    check(OreOutline::classify("minecraft:lapis_ore") == OreOutline::Kind::Lapis, "Lapis");
    check(OreOutline::classify("minecraft:iron_ore") == OreOutline::Kind::Iron, "Iron");
    check(OreOutline::classify("minecraft:quartz_ore") == OreOutline::Kind::Quartz, "Quartz");
    check(OreOutline::classify("minecraft:copper_ore") == OreOutline::Kind::Copper, "Copper");
    check(OreOutline::classify("minecraft:coal_ore") == OreOutline::Kind::Coal, "Coal");
    check(OreOutline::classify("minecraft:stone") == OreOutline::Kind::None, "Stone excluded");
    check(OreOutline::common(OreOutline::Kind::Coal) && OreOutline::common(OreOutline::Kind::Copper), "Common ores");
    check(!OreOutline::common(OreOutline::Kind::Diamond) && !OreOutline::common(OreOutline::Kind::Iron), "Non-common ores");

    // Distinct colors across key minerals.
    check(OreOutline::color(OreOutline::Kind::Diamond) != OreOutline::color(OreOutline::Kind::Gold), "Distinct diamond/gold colors");
    check(OreOutline::color(OreOutline::Kind::Emerald) != OreOutline::color(OreOutline::Kind::Redstone), "Distinct emerald/redstone colors");

    // Incremental sweep, double-buffering, priority cap, and depthTest propagation.
    OreOutline outline;
    Json cfg = parse(R"({"mode":"outline","radius":12,"lineWidth":3,"throughWalls":true,"showCommonOres":true})");
    outline.configure(*cfg);
    const OreOutline::Clock::time_point t0{};
    check(outline.prepareSweep(7, 0, 10, 0, -64, 320, t0), "First sweep starts");
    std::vector<OreOutline::Block> batch;
    for (int i = 0; i < 400; ++i) batch.push_back({i, 10, 0, OreOutline::Kind::Coal});
    batch.push_back({10, 10, 10, OreOutline::Kind::Diamond});
    batch.push_back({11, 10, 10, OreOutline::Kind::AncientDebris});
    outline.advanceSweep(7, 0, 0, std::move(batch), true, t0);

    std::vector<render::Primitive> primitives;
    bool depthTest = true;
    const std::array<float, 3> cameraEye{20.0f, 20.0f, 20.0f};
    outline.append(7, cameraEye, t0, primitives, depthTest);
    check(!depthTest, "throughWalls disables depthTest");
    // 382 contiguous coal blocks merge into 1 prism (12 edges) + 1 diamond (12) + 1 ancient debris (12) = 36 edges.
    check(primitives.size() == 36, "Contiguous coal vein merges cleanly alongside rare ores");
    const Json statusOut = object();
    outline.appendStatus(*statusOut);
    check(integerField(statusOut.get(), "outlinedBlocks") == static_cast<int>(OreOutline::maxBlocks),
          "Committed ore count capped at maxBlocks");
    bool hasDiamond = false, hasDebris = false;
    for (const render::Primitive& edge : primitives) {
        if (edge.color == OreOutline::color(OreOutline::Kind::Diamond)) hasDiamond = true;
        if (edge.color == OreOutline::color(OreOutline::Kind::AncientDebris)) hasDebris = true;
        check(edge.width == 3.0f && !edge.triangle, "Edge width and primitive kind");
    }
    check(hasDiamond && hasDebris, "Rare ores prioritized over excess coal");

    // World change and expiry clear rendered geometry.
    primitives.clear();
    outline.append(8, cameraEye, t0, primitives, depthTest);
    check(primitives.empty(), "Foreign world emits no ore outlines");
    outline.append(7, cameraEye, t0 + std::chrono::milliseconds(3000), primitives, depthTest);
    check(primitives.empty(), "Expired sweep emits no ore outlines");

    // Ongoing incremental sweep refreshes heartbeat so committed ores stay visible across long scans.
    const OreOutline::Clock::time_point tMid = t0 + std::chrono::milliseconds(2000);
    check(outline.prepareSweep(7, 10, 64, 10, -64, 320, tMid), "Follow-up sweep starts after refresh interval");
    check(outline.currentSweep().radius == 12, "SweepPlan exposes configured radius");
    outline.advanceSweep(7, 0, 0, {}, false, t0 + std::chrono::milliseconds(2800));
    primitives.clear();
    outline.append(7, cameraEye, t0 + std::chrono::milliseconds(3000), primitives, depthTest);
    check(!primitives.empty(), "Active sweep heartbeat keeps committed ores visible");

    // Switching throughWalls to false enables depthTest.
    Json depthCfg = parse(R"({"throughWalls":false})");
    outline.configure(*depthCfg);
    primitives.clear();
    outline.append(7, cameraEye, t0 + std::chrono::milliseconds(3000), primitives, depthTest);
    check(depthTest && !primitives.empty(), "throughWalls=false enables depthTest while preserving committed ores");

    // 2.5D mode on a single diamond ore emits 4 (1 face), 7 (2 faces), and 9 (3 faces) unique edges.
    OreOutline single;
    Json mode25 = parse(R"({"mode":"outline","wireMode":"2.5d","radius":12,"lineWidth":2})");
    single.configure(*mode25);
    check(single.prepareSweep(9, 0, 0, 0, -64, 320, t0), "Single ore sweep starts");
    single.advanceSweep(9, 0, 0, {{0, 0, 0, OreOutline::Kind::Diamond}}, true, t0);
    primitives.clear();
    single.append(9, {0.5f, 0.5f, 5.0f}, t0, primitives, depthTest);
    check(primitives.size() == 4, "2.5D 1 visible face emits 4 edges");
    primitives.clear();
    single.append(9, {5.0f, 0.5f, 5.0f}, t0, primitives, depthTest);
    check(primitives.size() == 7, "2.5D 2 visible faces emit 7 deduplicated edges");
    primitives.clear();
    single.append(9, {5.0f, 5.0f, 5.0f}, t0, primitives, depthTest);
    check(primitives.size() == 9, "2.5D 3 visible faces emit 9 deduplicated edges");

    // 2x2x2 iron ore vein merges into a single prism (9 outer edges in 2.5D, 12 in 3D); adjacent different kind stays separate.
    OreOutline vein;
    vein.configure(*mode25);
    check(vein.prepareSweep(10, 0, 0, 0, -64, 320, t0), "Vein sweep starts");
    std::vector<OreOutline::Block> veinBlocks;
    for (int x = 0; x < 2; ++x)
        for (int y = 0; y < 2; ++y)
            for (int z = 0; z < 2; ++z)
                veinBlocks.push_back({x, y, z, OreOutline::Kind::Iron});
    veinBlocks.push_back({2, 0, 0, OreOutline::Kind::Diamond});
    vein.advanceSweep(10, 0, 0, std::move(veinBlocks), true, t0);
    primitives.clear();
    vein.append(10, {10.0f, 10.0f, 10.0f}, t0, primitives, depthTest);
    check(primitives.size() == 18, "2x2x2 iron vein (9 edges) + adjacent diamond (9 edges) in 2.5D");
    Json mode3d = parse(R"({"wireMode":"3d"})");
    vein.configure(*mode3d);
    primitives.clear();
    vein.append(10, {10.0f, 10.0f, 10.0f}, t0, primitives, depthTest);
    check(primitives.size() == 24, "2x2x2 iron vein (12 edges) + adjacent diamond (12 edges) in 3D");
}
}

namespace infinite::auth {
Session::Session(std::string, std::string, std::string, int) {}
Session::~Session() = default;
bool Session::authorized() const { return ::authorized; }
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    if (name != "BlockLegacy_getRenderLayer") throw std::runtime_error("Unexpected dependency");
    return 4096;
}
}

extern "C" int DobbyHook(void*, void* callback, void** original) {
    ++installations;
    *original = reinterpret_cast<void*>(stockLayer);
    replacement = reinterpret_cast<int(*)(void*, void*, void*, void*)>(callback);
    return 0;
}
extern "C" int DobbyInstrument(void*, void(*)(void*, void*)) { return 0; }

int main() {
    policies();
    lifecycle();
    oreClassificationAndSweeps();
    std::cout << "PASS " << checks << " Xray policy and hook checks\n";
}
