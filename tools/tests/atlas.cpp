#include "services/Atlas.h"
#include <iostream>

using namespace infinite;
using namespace infinite::atlas;
namespace fs = std::filesystem;

namespace {
int checks = 0;

void check(bool ok, const char* label) {
    if (!ok) throw std::runtime_error(label);
    ++checks;
}

void storage(const fs::path& root) {
    const History old = readHistory(root / "v1.gz");
    const Layer& first = old.at(surface);
    check(first.ticks == 108 && first.tiles.at({-1, 2}).seen == 102, "Layer ticks and cell freshness");
    check(first.steps.at({-3, 8}) == 81 && first.details.empty(), "Legacy footprints");
    const History current = readHistory(root / "v2.gz");
    const Layer& layer = current.at(surface);
    check(layer.details.at({-1, 2})[3].material == Terrain::Grass, "Version 2 detail");
    writeHistory(root / "standard.gz", current);
    for (int index = 0; index < 9; ++index) {
        bool rejected = false;
        try { readHistory(root / ("bad" + std::to_string(index) + ".gz")); }
        catch (const Error& error) { rejected = error.code == "atlas_history_invalid"; }
        check(rejected, "Malformed terrain must be rejected");
    }
    const Notes markers = readNotes(root / "notes.mat", 0);
    check(markers.revision == 17 && markers.markers.front().name == "林间小屋", "Read MATM revision and Chinese name");
    writeNotes(root / "standard.mat", markers);
    for (const char* file : {"wrong-crc.mat", "short.mat"}) {
        bool rejected = false;
        try { readNotes(root / file, 0); }
        catch (const Error& error) { rejected = error.code == "atlas_marker_invalid"; }
        check(rejected, "Reject corrupt or truncated notes");
    }
}

Survey surfaceVisit(uint64_t session) {
    Survey visit;
    visit.world = std::string(64, 'a');
    visit.session = session;
    visit.x = -0.5;
    visit.y = 75;
    visit.z = 12;
    visit.cursor = 7;
    visit.footprint = 74;
    visit.night = false;
    visit.cells.push_back({{-1, 3}, {74, noObject, Tree, Terrain::Grass, 0}, std::nullopt});
    return visit;
}

void pageChecks(const fs::path& root) {
    Journal book(root / "details");
    book.enable(true);
    Survey visit = surfaceVisit(1);
    visit.tick = 41;
    visit.footprint.reset();
    const Quarters quarters = {{{72, Terrain::Grass}, {73, Terrain::Sand}, {74, Terrain::Grass}, {77, Terrain::Rock}}};
    visit.cells.front().detail = quarters;
    visit.viewing = true;
    visit.mount = "horse";
    visit.sampledAt = std::chrono::steady_clock::now();
    book.observe(visit);
    const Json view = parse(R"({"reach":20})");
    Json page = book.page(*view, 1);
    check(stringField(page.get(), "mount") == "horse", "Active page includes the sampled mount");
    check(!cJSON_HasObjectItem(book.status(2).get(), "mount"), "Another session cannot display this mount");
    visit.sampledAt -= std::chrono::milliseconds(500);
    book.observe(visit);
    check(stringField(book.status(1).get(), "mount") == "unknown", "Mount expires after 500 ms without a new survey");
    const cJSON* parts = cJSON_GetObjectItemCaseSensitive(page.get(), "details");
    check(cJSON_GetArraySize(parts) == 11 && cJSON_GetArrayItem(parts, 9)->valueint == 77, "Near details include precise altitude");
    visit.tick += 100;
    visit.x = 69;
    visit.viewing = false;
    book.observe(visit);
    page = book.page(*view, 1);
    check(!cJSON_HasObjectItem(page.get(), "mount"), "Closed journal omits the mount");
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(page.get(), "details")) == 0, "Distant cells omit quarter geometry");
    const cJSON* cells = cJSON_GetObjectItemCaseSensitive(page.get(), "cells");
    check(cJSON_GetArrayItem(cells, 5)->valueint == 100, "A distant scan cannot refresh old terrain");
    visit.x = -1;
    visit.layer = -1;
    visit.footprint = -5;
    visit.tick += 4;
    book.observe(visit);
    const Json oldLayer = parse(R"({"reach":12,"worldSession":1,"layer":10000,"centerX":-1,"centerZ":12})");
    page = book.page(*oldLayer, 1);
    check(integerField(page.get(), "walked") == 0 && integerField(page.get(), "pageLayer") == surface,
        "Browsing surface keeps cave footprints separate");
    book.flush();
    const fs::path file = root / "details" / visit.world / "terrain-0.mat.gz";
    check(readHistory(file).at(-1).steps.at({-1, 12}) == -5, "Cave footprint records the supporting block height");
    History legacy;
    Layer& end = legacy[endIslands];
    const Point cap = {-1, 3};
    end.tiles.emplace(cap, Tile{255, noObject, 0, Terrain::Rock, 0});
    end.order.push_back(cap);
    writeHistory(file.parent_path() / "terrain-2.mat.gz", legacy);
    visit.session = 2;
    visit.dimension = 2;
    visit.layer = endIslands;
    visit.maxY = 255;
    visit.footprint.reset();
    visit.cells.clear();
    book.observe(visit);
    page = book.page(*view, 2);
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(page.get(), "cells")) == 0, "Hide unconfirmed End cap");
    visit.cells.push_back({cap, end.tiles.at(cap), std::nullopt});
    book.observe(visit);
    page = book.page(*view, 2);
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(page.get(), "cells")) == 6, "Confirm End cap by resurvey");
}

void sceneChecks() {
    using namespace std::chrono_literals;
    Scenery scenery;
    Survey visit = surfaceVisit(12);
    visit.cells.clear();
    for (int x = -4; x < 4; ++x)
        visit.cells.push_back({{x, 3}, {74, noObject, 0, Terrain::Grass, 0}, std::nullopt});
    const Scenery::Time start{};
    scenery.observe(visit, start);
    check(std::string_view(scenery.line(start)).empty(), "One sample cannot confirm scenery");
    scenery.observe(visit, start + 600ms);
    check(std::string_view(scenery.line(start + 6s)) == "草地向远处平展。", "Open plains line remains visible");
    check(std::string_view(scenery.line(start + 6100ms)).empty(), "Scene expires after 5.5 seconds");
    visit.sky = Sky::Dusk;
    scenery.observe(visit, start + 7s);
    scenery.observe(visit, start + 8s);
    check(std::string_view(scenery.line(start + 8s)).empty(), "Cooling down between scenes");
    scenery.observe(visit, start + 19s);
    check(std::string_view(scenery.line(start + 19s)) == "日头低到天际了。", "Dusk takes priority over terrain");
    visit.sky = Sky::Clear;
    scenery.observe(visit, start + 38s);
    scenery.observe(visit, start + 39s);
    check(std::string_view(scenery.line(start + 39s)) == "前面的原野开阔许多。", "Revisiting rotates the line");
    visit.cells.clear();
    visit.sky = Sky::Rain;
    scenery.observe(visit, start + 61s);
    scenery.observe(visit, start + 62s);
    check(std::string_view(scenery.line(start + 62s)).empty(), "Stale cells cannot trigger weather text");
}

void mountChecks() {
    const Json riding = parse(R"({"state":"mounted","mount":{"identifier":null}})");
    check(std::string_view(mountName(*riding)) == "unknown", "Unresolved vehicle");
    cJSON* vehicle = cJSON_GetObjectItemCaseSensitive(riding.get(), "mount");
    const std::pair<const char*, const char*> examples[] = {
        {"minecraft:boat", "boat"}, {"minecraft:chest_boat", "chest_boat"},
        {"minecraft:bamboo_raft", "raft"}, {"minecraft:bamboo_chest_raft", "chest_raft"},
        {"minecraft:camel", "camel"}, {"minecraft:donkey", "horse"}, {"minecraft:trader_llama", "horse"},
        {"minecraft:minecart", "minecart"}, {"minecraft:chest_minecart", "minecart"},
        {"minecraft:_minecart", "other"}, {"other:minecart", "other"}, {"minecraft:pig", "other"}
    };
    for (const std::pair<const char*, const char*>& example : examples) {
        cJSON_ReplaceItemInObjectCaseSensitive(vehicle, "identifier", cJSON_CreateString(example.first));
        check(std::string_view(mountName(*riding)) == example.second, example.first);
    }
    check(std::string_view(mountName(*parse(R"({"state":"notRiding"})"))) == "none", "Dismount");
}

void clueChecks(const fs::path& root) {
    const std::vector<Clue> old = readClues(root / "clues.mat");
    check(old.size() == 2 && old[1].dimension == 1 && old[1].z == -28, "Multi-dimension MACL");
    writeClues(root / "standard-clues.mat", old);
    bool rejected = false;
    try { readClues(root / "bad-clues.mat"); }
    catch (const Error& error) { rejected = error.code == "atlas_clue_invalid"; }
    check(rejected, "Reject incorrect MACL checksum");
    MapTracker maps;
    maps.listen(5);
    const char bytes[] = {42, 4, 0, 0, 5, 0, 16, 1, 0, 2, 14, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0};
    const std::string_view body(bytes, sizeof(bytes));
    maps.receive(4, body);
    check(!maps.pending(), "Prior session map ignored");
    maps.receive(5, body.substr(0, body.size() - 1));
    check(!maps.collect(5).problem.empty(), "Truncated decorations report an error");
    maps.receive(5, body);
    for (int i = 0; i < 14; ++i) maps.observe(5, HeldMap{21, 2, 5, -7});
    const HeldMap map{21, 4, 5, -7};
    maps.observe(5, map);
    check(maps.pending() && maps.collect(5).clues.empty(), "Slot change interrupts an unfinished hold");
    for (int i = 0; i < 13; ++i) maps.observe(5, map);
    maps.observe(5, HeldMap{21, 4, 5, -8});
    check(maps.collect(5).clues.empty(), "Stack replacement restarts hold even with the same UUID");
    for (int i = 0; i < 13; ++i) maps.observe(5, HeldMap{21, 4, 5, -8});
    maps.observe(5, HeldMap{21, 4, 6, -8});
    check(maps.collect(5).clues.empty(), "Item change interrupts hold");
    maps.interrupted(5, "slot format");
    check(maps.collect(5).problem == "slot format", "Invalid native map packet reports a distinct error");
    maps.observe(5, map);
    maps.receive(5, body);
    for (int i = 0; i < 14; ++i) maps.observe(5, map);
    Findings found = maps.collect(5);
    check(found.clues.size() == 1 && found.clues.front() == old.front(), "Map ID, scale, signed origin and decoration");
    check(!maps.pending() && maps.collect(5).clues.empty(), "Confirmed clue consumed once");
    maps.receive(5, body);
    maps.listen(6);
    check(!maps.pending(), "World revision invalidates map metadata");
    Journal book(root / "discovery");
    book.enable(true);
    Survey visit = surfaceVisit(6);
    visit.findings.clues = old;
    book.observe(visit);
    book.observe(visit);
    const Json state = book.status(6);
    const cJSON* clues = cJSON_GetObjectItemCaseSensitive(state.get(), "clues");
    check(cJSON_GetArraySize(clues) == 1 && stringField(cJSON_GetArrayItem(clues, 0), "name") == "林地府邸", "Scope and deduplicate");
    book.leave();
    check(readClues(root / "discovery" / visit.world / "map-clues.mat") == old, "Clue persistence");
    visit.dimension = 1;
    visit.session = 7;
    visit.layer = 5;
    visit.findings = {};
    book.observe(visit);
    const Json nether = book.status(7);
    const cJSON* list = cJSON_GetObjectItemCaseSensitive(nether.get(), "clues");
    check(cJSON_GetArraySize(list) == 1 && stringField(cJSON_GetArrayItem(list, 0), "name") == "试炼密室", "Dimension filter after reload");
}

void journalChecks(const fs::path& root) {
    Journal book(root);
    Json gallery = book.icons();
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(gallery.get(), "builtins")) == 36, "Built-in icons");
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(gallery.get(), "custom")) == 1, "Read original MATI image");
    Json icon = object();
    cJSON* pixels = cJSON_AddArrayToObject(icon.get(), "pixels");
    for (int i = 0; i < 256; ++i) cJSON_AddItemToArray(pixels, cJSON_CreateNumber(0));
    bool blank = false;
    try { book.addIcon(*icon); }
    catch (const Error& error) { blank = error.code == "blank_icon"; }
    check(blank, "Empty artwork rejected");
    cJSON_ReplaceItemInArray(pixels, 0, cJSON_CreateNumber(-16777216));
    check(stringField(book.addIcon(*icon).get(), "key") == "custom-2", "Append custom artwork");
    check(integerField(book.addIcon(*icon).get(), "revision") == 2, "Duplicate icon retains revision");
    check(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(book.status(1).get(), "enabled")), "Disabled by default");
    book.enable(true);
    book.observe(surfaceVisit(1));
    check(book.plan().cursor == 7, "Retain survey cursor");
    const Json livePage = parse(R"({"reach":8})");
    check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(book.page(*livePage, 1).get(), "editable")), "Active surface is writable");
    const Json view = parse(R"({"reach":20})");
    Json page = book.page(*view, 1);
    check(integerField(page.get(), "layer") == surface && integerField(page.get(), "centerX") == -1, "Negative coordinates");
    check(integerField(page.get(), "walked") == 1 && integerField(page.get(), "explored") == 1, "Footprint and tile");
    check(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(book.status(2).get(), "ready")), "No stale world display");
    const Json mark = parse(R"({"worldSession":1,"version":0,"id":"11223344-0000-4111-8aaa-aabbccddeeff","x":-1,"y":75,"z":12,"layer":10000,"icon":"flag","name":"落脚处"})");
    book.edit("add", *mark, 1);
    bool conflict = false;
    try { book.edit("add", *mark, 1); }
    catch (const Error& error) { conflict = error.code == "marker_conflict"; }
    check(conflict, "Duplicate marker");
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "version", cJSON_CreateNumber(1));
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "name", cJSON_CreateString("旧营地"));
    book.edit("update", *mark, 1);
    bool stale = false;
    try { book.edit("delete", *mark, 2); }
    catch (const Error& error) { stale = error.code == "world_changed"; }
    check(stale, "Session-bound edit");
    Survey other = surfaceVisit(2);
    other.world = std::string(64, 'b');
    book.observe(std::move(other));
    page = book.page(*view, 2);
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(page.get(), "markers")) == 0, "Separate world notes");
    const fs::path terrain = root / std::string(64, 'a') / "terrain-0.mat.gz";
    check(readHistory(terrain).at(surface).ticks == 1, "Flush on world transition");
    book.observe(surfaceVisit(3));
    page = book.page(*view, 3);
    const cJSON* saved = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(page.get(), "markers"), 0);
    check(stringField(saved, "name") == "旧营地" && integerField(saved, "version") == 2, "Edit survives reload");
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "version", cJSON_CreateNumber(2));
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "worldSession", cJSON_CreateNumber(3));
    book.edit("delete", *mark, 3);
    book.enable(false);
    check(readNotes(root / ("markers_" + std::string(64, 'a') + "_0.mat"), 0).markers.empty(), "Persistent delete");
    check(readHistory(terrain).at(surface).ticks == 2, "Flush on disable");
    book.enable(true);
    Survey caves = surfaceVisit(4);
    caves.layer = -1;
    book.observe(std::move(caves));
    page = book.page(*view, 4);
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(page.get(), "layers")) == 2, "Cave layers isolated");
    check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(page.get(), "editable")), "Overworld caves are read-only");
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "worldSession", cJSON_CreateNumber(4));
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "version", cJSON_CreateNumber(0));
    bool readOnly = false;
    try { book.edit("add", *mark, 4); }
    catch (const Error& error) { readOnly = error.code == "atlas_read_only"; }
    check(readOnly, "Cave marker cannot be written to the surface");
    const Json previous = parse(R"({"reach":16,"worldSession":3,"centerX":40,"centerZ":0,"layer":10000})");
    page = book.page(*previous, 4);
    check(integerField(page.get(), "pageLayer") == -1 && integerField(page.get(), "centerX") == -1,
        "A previous world's scroll position cannot move this page");
    Survey nether = surfaceVisit(5);
    nether.dimension = 1;
    nether.layer = 3;
    book.observe(nether);
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "worldSession", cJSON_CreateNumber(5));
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "layer", cJSON_CreateNumber(3));
    book.edit("add", *mark, 5);
    nether.layer = 4;
    book.observe(nether);
    cJSON_ReplaceItemInObjectCaseSensitive(mark.get(), "version", cJSON_CreateNumber(1));
    readOnly = false;
    try { book.edit("delete", *mark, 5); }
    catch (const Error& error) { readOnly = error.code == "atlas_read_only"; }
    check(readOnly, "Height change invalidates an open marker editor");
    const Json preview = parse(R"({"reach":8,"worldSession":5,"layer":3,"centerX":0,"centerZ":0})");
    page = book.page(*preview, 5);
    check(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(page.get(), "editable")), "Nether preview is read-only");
    Survey broken = surfaceVisit(6);
    broken.world = std::string(64, 'c');
    fs::create_directories(root / broken.world);
    fs::copy_file(root / "bad-clues.mat", root / broken.world / "map-clues.mat");
    bool rejected = false;
    try { book.observe(broken); }
    catch (const Error& error) { rejected = error.code == "atlas_clue_invalid"; }
    check(rejected && book.plan().session == 0, "Failed scope load cannot publish old identity over new data");
    book.observe(nether);
    check(integerField(book.status(5).get(), "layer") == 4, "Explicit return to the previous world reloads it");
    book.leave();
    check(book.plan().cursor == 0, "Leave discards the current cursor");
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path root(argv[1]);
    storage(root);
    pageChecks(root);
    sceneChecks();
    mountChecks();
    clueChecks(root);
    journalChecks(root);
    std::cout << "PASS " << checks << " exploration journal checks\n";
}
