#include "services/ChunkGrid.h"
#include <iostream>
#include <set>
#include <thread>

using namespace infinite;
using namespace std::chrono_literals;

namespace {
unsigned checks = 0;
void check(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
    ++checks;
}
const cJSON* field(const Json& value, const char* key) {
    return cJSON_GetObjectItemCaseSensitive(value.get(), key);
}
}

int main() {
    ChunkGrid grid;
    check(!grid.enabled() && stringField(grid.status().get(), "mode") == "both", "Default disabled and both");
    Json query = parse(R"(["$chunkGrid",0,0,null])");
    check(stringField(grid.page(1, *query).get(), "reason") == "chunk_grid_disabled", "Disabled before sampling");
    grid.setEnabled(true);
    check(stringField(grid.page(1, *query).get(), "reason") == "chunk_grid_pending", "Waiting for player");
    grid.observe(1, {-0.01f, -16.0f, -16.01f});
    Json result = grid.page(1, *query);
    const std::string revision = stringField(result.get(), "revision");
    check(integerField(field(result, "section"), "x") == -1 && integerField(field(result, "section"), "y") == -1 &&
        integerField(field(result, "section"), "z") == -2, "Floor negative coordinates");
    check(integerField(field(result, "minimum"), "x") == -48 && integerField(field(result, "maximum"), "z") == 16,
        "Centered section extent");
    check(integerField(result.get(), "total") == 468 && cJSON_IsNull(field(result, "next")) &&
        cJSON_GetArraySize(field(result, "lines")) == 0, "Metadata page has no payload");
    std::set<std::array<int32_t, 6>> unique;
    std::array<size_t, 3> styles{};
    for (const ChunkGrid::Segment& line : ChunkGrid::segments()) {
        const ChunkGrid::Point from = line.from, to = line.to;
        unique.insert({from.x, from.y, from.z, to.x, to.y, to.z});
        ++styles[static_cast<size_t>(line.style)];
        check(to.x - from.x + to.y - from.y + to.z - from.z == 80, "Every segment spans five sections");
    }
    check(unique.size() == ChunkGrid::count && styles == std::array<size_t, 3>{360,104,4}, "Unique mesh, boundary and current edges");
    for (int offset = 0; offset < 468; offset += 96) {
        query = parse("[\"$chunkGrid\"," + std::to_string(offset) + ",96,\"" + revision + "\"]");
        result = grid.page(1, *query);
        const int rows = cJSON_GetArraySize(field(result, "lines"));
        check(rows == std::min(96, 468 - offset), "Page count");
        if (offset + rows == 468) check(cJSON_IsNull(field(result, "next")), "Last page");
        else check(integerField(result.get(), "next") == offset + rows, "Next offset");
    }
    grid.observe(1, {-16.01f, -16.0f, -16.01f});
    check(stringField(grid.page(1, *query).get(), "reason") == "chunk_grid_changed", "New section invalidates old page");
    check(!grid.frame(2), "World change");
    check(cJSON_IsFalse(field(grid.configure("WIRE"), "accepted")), "Case-sensitive mode");
    grid.configure("surface");
    query = parse(R"(["$chunkGrid",0,96,null])");
    result = grid.page(1, *query);
    check(integerField(result.get(), "total") == 0 && cJSON_GetArraySize(field(result, "lines")) == 0, "Surface has no wire list");
    const uint64_t generation = grid.frame(1)->generation;
    grid.configure("wire");
    grid.failed(generation, "old mode");
    check(grid.enabled() && grid.frame(1)->mode == ChunkGrid::Mode::Wire, "Expired failure does not affect new mode");
    grid.leave();
    check(!grid.frame(1), "Pause clears sample");
    grid.observe(1, {3.0f, 4.0f, 5.0f});
    std::this_thread::sleep_for(260ms);
    check(!grid.frame(1), "Stopped player sampling expires");
    grid.observe(1, {3.0f, 4.0f, 5.0f});
    grid.failed(grid.frame(1)->generation, "depth");
    check(!grid.enabled() && stringField(grid.status().get(), "error") == "depth", "Rendering error reaches status");
    std::cout << "PASS " << checks << " chunk grid checks\n";
}
