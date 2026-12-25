#include "services/HotbarRefill.h"
#include <cassert>
#include <cstdio>

using infinite::HotbarRefill;
using namespace std::chrono_literals;
namespace {
constexpr HotbarRefill::Time now{};
HotbarRefill::Item item(int32_t networkId, uint16_t count, std::string identity = "stone") {
    return {5, 2, networkId, count, std::move(identity)};
}
HotbarRefill::Snapshot initial() {
    HotbarRefill::Snapshot snapshot{2};
    snapshot.slots[2] = item(11, 1);
    snapshot.slots[10] = item(12, 32);
    snapshot.slots[12] = item(13, 64);
    return snapshot;
}
void consumed() {
    HotbarRefill policy;
    HotbarRefill::Snapshot snapshot = initial();
    assert(!policy.observe(snapshot, now, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 150ms, {}));
    assert(!policy.observe(snapshot, now + 184ms, {}));
    const std::optional<infinite::InventoryTransactions::Transfer> refill = policy.observe(snapshot, now + 185ms, {});
    assert(refill && refill->source.position.slot == 12 && refill->source.stackId == 13 &&
        refill->destination.position.slot == 2 && refill->destination.count == 0 && refill->quantity == 64);
    assert(!policy.observe(snapshot, now + 400ms, {}));
    snapshot.slots[2] = item(14, 1);
    assert(!policy.observe(snapshot, now + 500ms, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 650ms, {}));
    assert(policy.observe(snapshot, now + 800ms, {}));
}
void manualChanges() {
    for (bool merge : {false, true}) {
        HotbarRefill policy;
        HotbarRefill::Snapshot snapshot = initial();
        assert(!policy.observe(snapshot, now, {}));
        snapshot.slots[2] = {};
        if (merge) ++snapshot.slots[10].count;
        else snapshot.slots[5] = item(11, 1);
        assert(!policy.observe(snapshot, now + 150ms, {}));
        assert(!policy.observe(snapshot, now + 300ms, {}));
        assert(!policy.observe(snapshot, now + 450ms, {}));
    }
    HotbarRefill policy;
    HotbarRefill::Snapshot snapshot = initial();
    assert(!policy.observe(snapshot, now, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 150ms, {}));
    snapshot.selected = 3;
    assert(!policy.observe(snapshot, now + 300ms, {}));
    snapshot.selected = 2;
    assert(!policy.observe(snapshot, now + 450ms, {}));
}
void fencedSource() {
    HotbarRefill policy;
    HotbarRefill::Snapshot snapshot = initial();
    const std::set<int32_t> fenced{13};
    assert(!policy.observe(snapshot, now, fenced));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 150ms, fenced));
    const std::optional<infinite::InventoryTransactions::Transfer> refill = policy.observe(snapshot, now + 300ms, fenced);
    assert(refill && refill->source.position.slot == 10 && refill->quantity == 32);
}
void identitiesAndLifetimes() {
    HotbarRefill policy;
    HotbarRefill::Snapshot snapshot = initial();
    snapshot.slots[10].identity = "different NBT";
    snapshot.slots[12].networkId = -13;
    assert(!policy.observe(snapshot, now, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 150ms, {}));
    assert(!policy.observe(snapshot, now + 300ms, {}));
    snapshot.slots[12].networkId = 13;
    assert(!policy.observe(snapshot, now + 450ms, {}));
    snapshot = initial();
    policy.reset();
    assert(!policy.observe(snapshot, now, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 150ms, {}));
    policy.reset();
    assert(!policy.observe(snapshot, now + 300ms, {}));
    snapshot = initial();
    assert(!policy.observe(snapshot, now + 450ms, {}));
    snapshot.slots[2] = {};
    assert(!policy.observe(snapshot, now + 3s, {}));
    assert(!policy.observe(snapshot, now + 3150ms, {}));
}
}
int main() {
    consumed();
    fencedSource();
    manualChanges();
    identitiesAndLifetimes();
    std::puts("hotbar refill depletion, identity and manual movement fixture passed");
}
