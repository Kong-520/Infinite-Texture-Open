#include "services/Breeding.h"
#include "tp/automation/AutoBreedLogic.h"
#include "tp/automation/AutoBreedVisibility.h"
#include <cassert>
#include <cstdio>
#include <tuple>

using namespace infinite;
using namespace std::chrono_literals;
namespace breed = infinite::breeding;
namespace {
uint32_t state = 0x31415926;
uint32_t next() { state = state * 1664525U + 1013904223U; return state; }
constexpr const char* foods[]{"wheat", "carrot", "potato", "beetroot", "wheat_seeds", "beetroot_seeds", "melon_seeds",
    "pumpkin_seeds", "torchflower_seeds", "pitcher_pod", "dandelion", "golden_carrot", "golden_apple",
    "enchanted_golden_apple", "appleEnchanted", "hay_block", "beef", "cooked_beef", "chicken", "cooked_chicken",
    "porkchop", "cooked_porkchop", "mutton", "cooked_mutton", "muttonRaw", "muttonCooked", "rabbit", "cooked_rabbit",
    "rotten_flesh", "cod", "fish", "salmon", "sweet_berries", "glow_berries", "bamboo", "poppy", "blue_orchid",
    "allium", "azure_bluet", "red_tulip", "orange_tulip", "white_tulip", "pink_tulip", "oxeye_daisy", "cornflower",
    "lily_of_the_valley", "wither_rose", "sunflower", "lilac", "rose_bush", "peony", "flowering_azalea",
    "azalea_leaves_flowered", "mangrove_propagule", "pitcher_plant", "torchflower", "cherry_leaves", "pink_petals",
    "wildflowers", "cactus_flower", "seagrass", "tropical_fish_bucket", "crimson_fungus", "warped_fungus", "slime_ball",
    "cactus", "spider_eye", "end_rod", "stone"};
}
int main() {
    for (unsigned kind = 1; kind <= 26; ++kind) {
        const breed::Species value = static_cast<breed::Species>(kind);
        const auto_breed::Species old = static_cast<auto_breed::Species>(kind);
        assert(breed::identifier(value) == auto_breed::SpeciesId(old));
        assert(breed::species(breed::identifier(value)) == value);
        assert(breed::requiresTame(value) == auto_breed::NeedsTame(old));
        assert(breed::prankTarget(value) == auto_breed::PrankTarget(old));
        for (const char* food : foods) {
            const std::string name = std::string("minecraft:") + food;
            assert(breed::food(value, name) == auto_breed::Food(old, name));
            assert(!breed::food(value, food));
        }
    }
    assert(breed::species("minecraft:villager_v2") == breed::Species::Villager);
    assert(breed::species("minecraft:zombie") == breed::Species::None);
    breed::Eligibility eligibility{false, false, false, 16, 20, {}};
    assert(breed::feedable(breed::Species::Cow, eligibility));
    assert(!breed::feedable(breed::Species::Wolf, eligibility));
    eligibility.tamed = true;
    assert(!breed::feedable(breed::Species::Wolf, eligibility));
    eligibility.health = 20;
    assert(breed::feedable(breed::Species::Wolf, eligibility));
    for (int32_t timer : {-2, -1, 0, 1, 200}) {
        eligibility.cooldown = timer;
        assert(breed::feedable(breed::Species::Cow, eligibility) == (timer == -1 || timer == 0));
    }
    eligibility.cooldown.reset();
    eligibility.baby = true;
    assert(!breed::feedable(breed::Species::Cow, eligibility));
    eligibility.baby = false;
    eligibility.inLove = true;
    assert(!breed::feedable(breed::Species::Cow, eligibility));
    for (unsigned attempt = 0; attempt < 4000; ++attempt) {
        farming::Inventory inventory{static_cast<uint8_t>(next() % 9)};
        inventory::NativeFarmingInventory legacy;
        legacy.selected = inventory.selected;
        for (size_t index = 0; index < inventory.slots.size(); ++index) {
            farming::Item& item = inventory.slots[index];
            item.identifier = std::string("minecraft:") + foods[next() % std::size(foods)];
            item.networkId = static_cast<int32_t>(next() % 5) - 1;
            item.count = static_cast<uint16_t>(next() % 65);
            legacy.slots[index] = {true, item.networkId, item.count, 0, 0, 0, item.identifier};
        }
        const unsigned kind = 1 + next() % 26;
        const std::optional<uint16_t> food = breed::foodSlot(inventory, static_cast<breed::Species>(kind));
        const int oldFood = auto_breed::FoodSlot(legacy, static_cast<auto_breed::Species>(kind));
        assert(food.has_value() == (oldFood >= 0));
        if (food) assert(*food == oldFood);
        const std::optional<uint16_t> rod = breed::rodSlot(inventory);
        const int oldRod = auto_breed::RodSlot(legacy);
        assert(rod.has_value() == (oldRod >= 0));
        if (rod) assert(*rod == oldRod);
    }
    for (unsigned index = 0; index < 1000; ++index) {
        const auto coordinate = [] { return (static_cast<int32_t>(next() % 400) - 200) / 100.0f; };
        const breed::Position from{coordinate(), coordinate(), coordinate()};
        const breed::Position to{coordinate(), coordinate(), coordinate()};
        std::vector<std::tuple<int32_t, int32_t, int32_t>> actual, expected;
        const auto oldClear = [&](int32_t x, int32_t y, int32_t z) {
            expected.emplace_back(x, y, z);
            return (x + y + z) % 5 != 0;
        };
        const auto clear = [&](int32_t x, int32_t y, int32_t z) {
            actual.emplace_back(x, y, z);
            return (x + y + z) % 5 != 0;
        };
        const bool old = auto_breed::ClearPath({from[0], from[1], from[2]}, {to[0], to[1], to[2]}, oldClear);
        assert(breed::clearLine(from, to, clear) == old && actual == expected);
    }
    const breed::Time now{};
    breed::Attempts attempts;
    breed::Animal cow{1, breed::Species::Cow, {}, true, false, false};
    assert(attempts.reserve(cow, now));
    assert(attempts.blocked(1, now + 64s) && !attempts.blocked(1, now + 65s));
    cow.inLove = true;
    attempts.observe(cow, now + 1s);
    cow.inLove = false;
    attempts.observe(cow, now + 2s);
    assert(attempts.blocked(1, now + 301s) && !attempts.blocked(1, now + 302s));
    attempts.notSent(1, now + 3s);
    assert(attempts.blocked(1, now + 4s) && !attempts.blocked(1, now + 5s));
    attempts.reset();
    for (uint64_t key = 1; key <= 64; ++key) { cow.key = key; assert(attempts.reserve(cow, now)); }
    cow.key = 65;
    assert(!attempts.reserve(cow, now));
    assert(attempts.reserve(cow, now + 65s));
    std::puts("breeding 26 species, 4000 inventory and 1000 visibility legacy comparisons, cooldown and send ledger checks passed");
}
