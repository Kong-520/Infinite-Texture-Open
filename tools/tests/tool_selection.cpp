#include "services/ToolSelection.h"
#include "tp/automation/AutoToolLogic.h"
#include <cassert>
#include <cstdio>
#include <random>

using infinite::ToolInventory;
using infinite::ToolCandidate;
namespace {
void legacyRankComparison() {
    std::mt19937 generator(7310);
    constexpr std::array names{"", "minecraft:wooden_pickaxe", "minecraft:iron_pickaxe", "minecraft:diamond_shovel",
        "minecraft:iron_axe", "minecraft:stone", "minecraft:shears"};
    constexpr std::array durability{-3, 0, 1, 4, 5, 30, 250};
    constexpr std::array blocks{"minecraft:dirt", "minecraft:stone", "minecraft:red_concrete_powder", "custom:gravel"};
    for (unsigned sample = 0; sample < 2000; ++sample) {
        ToolInventory inventory{static_cast<uint8_t>(generator() % 9)};
        std::array<auto_tool::logic::Candidate, 36> legacy{};
        for (size_t slot = 0; slot < inventory.slots.size(); ++slot) {
            ToolCandidate& item = inventory.slots[slot];
            item.identifier = names[generator() % names.size()];
            item.progress = static_cast<float>(generator() % 8) / 10;
            item.remainingDurability = durability[generator() % durability.size()];
            item.stackId = static_cast<int32_t>(generator() % 4);
            item.count = static_cast<uint16_t>(generator() % 3);
            bool occupied = !item.identifier.empty();
            if (slot >= 9 && (item.stackId <= 0 || item.count == 0)) occupied = false;
            legacy[slot] = {occupied, item.progress, item.remainingDurability, item.identifier};
        }
        const std::string_view block = blocks[sample % blocks.size()];
        for (bool backpack : {false, true}) {
            const size_t limit = backpack ? 36 : 9;
            const int32_t expected = auto_tool::logic::BestSlot(block, legacy, limit);
            const std::optional<uint16_t> actual = infinite::bestTool(block, inventory, backpack);
            if (expected < 0) assert(!actual);
            else assert(actual && *actual == expected);
        }
    }
}
void tiesDurabilityAndDestinations() {
    ToolInventory inventory{2};
    inventory.slots[0] = {"minecraft:iron_pickaxe", 0.5f, 4, 10, 1};
    inventory.slots[1] = {"minecraft:stone_pickaxe", 0.2f, 5, 11, 1};
    inventory.slots[8] = {"minecraft:diamond_pickaxe", 0.2f, 200, 12, 1};
    assert(infinite::bestTool("minecraft:stone", inventory, false) == 1);
    inventory.slots[0].remainingDurability = 0;
    assert(infinite::bestTool("minecraft:stone", inventory, false) == 0);
    inventory.slots[0].progress = 0;
    inventory.slots[1].progress = 0;
    assert(infinite::bestTool("minecraft:stone", inventory, false) == 8);
    assert(!infinite::bestTool("minecraft:dirt", inventory, true));
    inventory.slots[12] = {"minecraft:diamond_shovel", 0.1f, 100, 22, 1};
    assert(infinite::bestTool("minecraft:dirt", inventory, true) == 12);
    assert(!infinite::bestTool("minecraft:dirt", inventory, false));
    inventory.slots[12].stackId = 0;
    assert(!infinite::bestTool("minecraft:dirt", inventory, true));
    assert(infinite::toolDestination(inventory, 0) == 7);
    for (size_t slot = 0; slot < 9; ++slot) inventory.slots[slot].identifier = "minecraft:stone";
    assert(infinite::toolDestination(inventory, 8) == 7);
    assert(infinite::toolDestination(inventory, 0) == 8);
}
}
int main() {
    legacyRankComparison();
    tiesDurabilityAndDestinations();
    std::puts("tool selection passed 4000 legacy rank comparisons and destination contracts");
}
