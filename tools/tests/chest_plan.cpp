#include "services/ChestPlan.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <map>
#include <random>
#include <tuple>

using namespace infinite::chest;

namespace {
Stock item(unsigned kind, uint16_t count) {
    const std::string name = "minecraft:item_" + std::to_string(kind);
    return {name, name, static_cast<int32_t>(kind + 1), static_cast<int32_t>(kind + 100), 0, count, 64, true};
}
using Contents = std::map<std::string, uint32_t>;
Contents totals(const std::vector<Page>& pages, const Slots& backpack) {
    Contents result;
    for (const Page& page : pages) for (const Stock& stock : page.slots) result[stock.id] += stock.count;
    for (const Stock& stock : backpack) result[stock.id] += stock.count;
    result.erase("");
    return result;
}
void apply(const Plan& plan, std::vector<Page>& pages, Slots& backpack) {
    for (const Move& move : plan.moves) {
        const auto at = [&](Address address) -> Stock& {
            if (address.page == -1) return backpack.at(address.slot);
            const std::vector<Page>::iterator page = std::find_if(pages.begin(), pages.end(), [&](const Page& value) {
                return value.index == address.page;
            });
            assert(page != pages.end());
            return page->slots.at(address.slot);
        };
        Stock& source = at(move.source);
        Stock& destination = at(move.destination);
        assert(source.count >= move.count && move.count > 0);
        if (move.swap) { assert(destination.count > 0); std::swap(source, destination); continue; }
        if (destination.count) assert(sameItem(source, destination));
        else { destination = source; destination.count = 0; }
        assert(destination.count + move.count <= destination.limit);
        destination.count += move.count;
        source.count -= move.count;
        if (!source.count) source = {};
    }
}
bool sorted(const Slots& slots) {
    return std::is_sorted(slots.begin(), slots.end(), [](const Stock& a, const Stock& b) {
        if (!a.count || !b.count) return a.count > b.count;
        const std::tuple left{a.id, a.numericId, a.aux, a.identity};
        const std::tuple right{b.id, b.numericId, b.aux, b.identity};
        if (left == right) return a.count > b.count;
        return left < right;
    });
}
void randomSorts() {
    std::mt19937 generator(42);
    for (unsigned trial = 0; trial < 2000; ++trial) {
        const bool cross = trial % 2 == 0;
        std::vector<Page> pages{{0, Slots(27)}, {1, Slots(54)}};
        Slots backpack(36);
        backpack[0] = item(8, 11);
        backpack[4] = item(9, 37);
        const Slots original = backpack;
        for (Page& page : pages) {
            for (Stock& stock : page.slots) {
                if (generator() % 3 == 0) continue;
                stock = item(generator() % 8, static_cast<uint16_t>(generator() % 64 + 1));
            }
        }
        const Contents before = totals(pages, backpack);
        const Plan plan = sort(pages, backpack, cross);
        assert(plan.error.empty());
        apply(plan, pages, backpack);
        assert(totals(pages, backpack) == before && backpack == original);
        if (cross) {
            Slots all = pages[0].slots;
            all.insert(all.end(), pages[1].slots.begin(), pages[1].slots.end());
            assert(sorted(all));
        } else {
            for (const Page& page : pages) assert(sorted(page.slots));
        }
        assert(sort(pages, backpack, cross).moves.empty());
    }
}
void fetching() {
    std::vector<Page> pages{{2, Slots(27)}, {4, Slots(54)}};
    pages[0].slots[0] = item(1, 21);
    pages[1].slots[53] = item(1, 40);
    Slots backpack(36);
    backpack[0] = item(1, 60);
    const Stock selected = item(1, 1);
    const Contents before = totals(pages, backpack);
    const Plan plan = fetch(pages, backpack, selected, 50);
    assert(plan.error.empty() && plan.quantity == 50);
    apply(plan, pages, backpack);
    assert(totals(pages, backpack) == before && backpack[0].count == 64 && backpack[1].count == 46);
    const Plan restricted = fetch(pages, backpack, selected, 12, Address{2, 0});
    assert(!restricted.error.empty() && restricted.quantity == 0);
    for (Stock& stock : backpack) stock = item(9, 64);
    assert(!fetch(pages, backpack, selected, 1).error.empty());
    assert(!sort(pages, backpack, true).error.empty());
}
}

int main() {
    randomSorts();
    fetching();
    std::puts("chest sorting 2000 plans, transit preservation, conservation and fetch fixtures passed");
}
