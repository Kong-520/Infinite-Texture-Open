#include "services/Farming.h"
#include "services/EventHistory.h"
#include "tp/automation/AutoFarmerLogic.h"
#include "tp/automation/AutoFarmerScanLogic.h"
#include <cassert>
#include <cstdio>
#include <set>
#include <tuple>

using namespace infinite;
namespace farm = infinite::farming;
namespace {
uint32_t randomState = 0x9182acdb;
uint32_t next() { randomState = randomState * 1664525U + 1013904223U; return randomState; }
constexpr const char* items[]{"", "minecraft:diamond_hoe", "minecraft:iron_pickaxe", "minecraft:shears",
    "minecraft:wheat_seeds", "minecraft:carrot", "minecraft:potato", "minecraft:beetroot_seeds", "minecraft:stick"};
}
int main() {
    for (unsigned attempt = 0; attempt < 4000; ++attempt) {
        farm::Inventory inventory{static_cast<uint8_t>(next() % 9)};
        inventory::NativeFarmingInventory legacy;
        legacy.selected = inventory.selected;
        for (size_t index = 0; index < inventory.slots.size(); ++index) {
            const std::string identifier = items[next() % std::size(items)];
            farm::Item& item = inventory.slots[index];
            item.identifier = identifier;
            item.networkId = static_cast<int32_t>(index + 1);
            item.count = static_cast<uint16_t>(next() % 65);
            item.fortune = static_cast<int32_t>(next() % 5);
            item.silkTouch = static_cast<int32_t>(next() % 3 == 0);
            item.remaining = static_cast<int32_t>(next() % 10) - 2;
            if (identifier.empty()) item.count = 0;
            legacy.slots[index] = {!identifier.empty(), item.networkId, item.count, item.fortune,
                item.silkTouch, item.remaining, item.identifier};
        }
        const int oldTool = auto_farmer::BestFortune(legacy);
        const std::optional<uint16_t> tool = farm::fortuneTool(inventory);
        assert(tool.has_value() == (oldTool >= 0));
        if (tool) assert(*tool == oldTool);
        for (unsigned crop = 1; crop <= 4; ++crop) {
            const farm::Crop value = static_cast<farm::Crop>(crop);
            const auto_farmer::Crop old = static_cast<auto_farmer::Crop>(crop);
            const std::optional<uint16_t> seed = farm::seedSlot(inventory, value);
            const int oldSeed = auto_farmer::SeedSlot(legacy, old);
            assert(seed.has_value() == (oldSeed >= 0));
            if (seed) assert(*seed == oldSeed);
            assert(farm::seed(value) == auto_farmer::Seed(old));
            assert(farm::identifier(value) == auto_farmer::CropId(old));
            assert(farm::crop(farm::identifier(value)) == value);
            for (uint16_t growth : {0, 3, 7, 15, 65535})
                assert(farm::mature(value, growth) == auto_farmer::Mature(old, growth));
        }
        const uint8_t original = static_cast<uint8_t>(next() % 9);
        assert(farm::workingSlot(inventory, original) == auto_farmer::WorkingHotbarSlot(legacy, original));
    }
    farm::Scan scan;
    const farm::Position anchor{12, 64, -5};
    std::set<std::tuple<int32_t, int32_t, int32_t>> unique;
    for (size_t index = 0; index < farm::Scan::positionCount; ++index) {
        const farm::Position value = scan.next(anchor);
        const auto_farmer::Position old = auto_farmer::scan::kOffsets[index];
        assert(value.x == anchor.x + old.x && value.y == anchor.y + old.y && value.z == anchor.z + old.z);
        assert(unique.emplace(value.x, value.y, value.z).second);
    }
    assert(scan.next(anchor) == (farm::Position{12, 63, -5}));
    for (int32_t index = 0; index < 35; ++index) scan.remember({index, 63, -5});
    scan.remember({12, 63, -5});
    assert(scan.watched(anchor).has_value());
    scan.reset();
    assert(!scan.watched(anchor));

    EventHistory events;
    for (unsigned index = 0; index < 35; ++index) {
        Json row = object();
        cJSON_AddNumberToObject(row.get(), "x", index);
        events.record(3, std::move(row));
    }
    const Json batch = events.read(3, "3", "0");
    assert(integerField(batch.get(), "dropped") == 3);
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(batch.get(), "events")) == 32);
    assert(stringField(batch.get(), "sequence") == "35");
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(events.read(3, "3", "").get(), "events")) == 0);
    assert(!cJSON_GetObjectItemCaseSensitive(events.read(4, "3", "35").get(), "events"));
    assert(stringField(events.read(4, "4", "").get(), "sequence") == "0");
    bool rejected = false;
    try { events.read(4, "4", "1"); }
    catch (const Error& failure) { rejected = failure.code == "script_argument"; }
    assert(rejected);
    std::puts("farming policy 4000 legacy comparisons, 145 scan offsets and event cursor checks passed");
}
