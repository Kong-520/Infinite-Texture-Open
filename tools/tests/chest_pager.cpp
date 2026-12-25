#include "game/FeatureRegistry.h"
#include "game/InventoryTransactionPort.h"
#include "services/ChestPlan.h"
#include "services/ChestDiscovery.h"
#include "services/PlayerActions.h"
#include "services/EventHistory.h"
#include "services/DisplayNames.h"
#include <deque>
#include <cassert>
#include <iostream>
#define private public
#include "game/ChestPagerFeature.h"
#undef private

using namespace infinite;
using namespace infinite::game;
namespace {
chest::Stock stock(std::string id, uint16_t count, int32_t network) {
    return {id, id, 1, network, 0, count, 64, true};
}
void rejects(const ChestPagerFeature& pager, const cJSON& request, std::string_view caller) {
    try { pager.query(true, "moveStatus", &request, caller); }
    catch (const Error& error) { assert(error.code == "chest_ticket"); return; }
    assert(false);
}
void commandContracts() {
    ChestPagerFeature pager;
    InventoryTransactions transactions;
    pager.enabled = true;
    pager.session = 7;
    pager.revision = 11;
    pager.active = 0;
    pager.pages.push_back({{{0, 64, 0}, {}}, chest::Slots(27), "ready"});
    pager.backpack.resize(36);
    pager.pages[0].slots[0] = stock("minecraft:stone", 32, 21);
    pager.backpack[0] = stock("minecraft:stone", 40, 22);
    pager.backpack[1] = stock("minecraft:dirt", 1, 23);
    pager.retain();
    const auto rejected = [&](std::string_view operation, const char* fields, std::string_view code) {
        const Json request = parse(std::string(R"({"session":"7","revision":"11","page":0,)") + fields + "}");
        try { pager.command(transactions, operation, *request, "script"); }
        catch (const Error& error) { assert(error.code == code); return; }
        assert(false);
    };
    rejected("take", R"("from":27,"to":0,"count":1)", "chest_slot");
    rejected("put", R"("from":0,"to":27,"count":1)", "chest_slot");
    rejected("move", R"("from":0,"to":0,"count":1,"area":"chest")", "chest_same_slot");
    rejected("take", R"("from":0,"to":2,"count":0)", "chest_argument");
    rejected("take", R"("from":0,"to":2,"count":256)", "chest_argument");
    rejected("take", R"("from":0,"to":2,"count":33)", "chest_source");
    rejected("take", R"("from":0,"to":1,"count":1)", "chest_destination");
    rejected("take", R"("from":0,"to":0,"count":25)", "chest_full");
    ++pager.pages[0].slots[0].networkId;
    rejected("take", R"("from":0,"to":2,"count":1)", "chest_revision");
    rejected("fetch", R"("slot":0,"count":1,"all":true,"cross":false)", "chest_revision");
    --pager.pages[0].slots[0].networkId;
    const Json put = parse(R"({"session":"7","revision":"11","page":0,"from":0,"to":0,"count":1})");
    const Json accepted = pager.command(transactions, "put", *put, "script");
    assert(stringField(accepted.get(), "state") == "queued");
    assert((pager.moves.front().source == chest::Address{-1, 0}));
    assert((pager.moves.front().destination == chest::Address{0, 0}));
}
void execute(ChestPagerFeature& pager, InventoryTransactions& transactions, bool cancel = false) {
    using Transactions = InventoryTransactions;
    assert(!pager.moves.empty());
    const chest::Move move = pager.moves.front();
    pager.active = move.source.page;
    if (pager.active < 0) pager.active = move.destination.page;
    assert(pager.active >= 0);
    pager.contents = pager.pages[pager.active].slots;
    for (chest::Stock& item : pager.contents) if (item.count) item.networkId += 1000;
    pager.container = InventoryTransactionPort::Container{++pager.sessionSequence, 8, 27, {pager.active, 64, 0}};
    pager.advance(transactions);
    assert(pager.pending && pager.outcome == "waiting");
    const Transactions::Receipt receipt{-static_cast<int32_t>(pager.pending->sequence)};
    transactions.tick(Transactions::Clock::now(), [&](const Transactions::Operation&, const Transactions::Submission& submit) {
        assert(submit.arm(receipt, Transactions::Clock::now()));
    });
    if (cancel) pager.stop(transactions);
    const auto item = [&](chest::Address address) -> chest::Stock& {
        if (address.page < 0) return pager.backpack[address.slot];
        assert(address.page == pager.active);
        return pager.contents[address.slot];
    };
    chest::Stock& from = item(move.source);
    chest::Stock& to = item(move.destination);
    if (move.swap) std::swap(from, to);
    else {
        if (to.count == 0) { to = from; to.count = 0; }
        to.count += move.count;
        from.count -= move.count;
        if (from.count == 0) from = {};
    }
    const int32_t responseBase = 50'000 + static_cast<int32_t>(pager.pending->sequence) * 2;
    if (from.count) from.networkId = responseBase;
    if (to.count) to.networkId = responseBase + 1;
    const Transactions::SlotPair observed{pager.slot(move.source, from, pager.container->opening),
        pager.slot(move.destination, to, pager.container->opening)};
    transactions.acknowledge({*pager.scope, receipt, Transactions::ServerOutcome::Accepted, observed}, Transactions::Clock::now());
    assert(transactions.state(*pager.pending) == Transactions::State::WaitingForReadback);
    pager.collect(transactions);
    assert(pager.pending);
    transactions.reconcile(*pager.pending, observed, Transactions::Clock::now());
    pager.collect(transactions);
    assert(!pager.pending && pager.matchesPlan());
    pager.pages[pager.active].slots = pager.contents;
}
}
int main() {
    commandContracts();
    ChestPagerFeature pager;
    pager.enabled = true;
    pager.session = 42;
    pager.revision = 1;
    pager.active = 0;
    pager.backpack.resize(36);
    for (int index = 0; index < 6; ++index)
        pager.pages.push_back({{{index, 64, 0}, {}}, chest::Slots(27), "ready"});
    pager.pages[0].slots[0] = stock("minecraft:stone", 30, 3);
    pager.contents = pager.pages[0].slots;
    pager.retain();
    const chest::Plan plan = chest::fetch({{0, pager.contents}}, pager.backpack, pager.contents[0], 20);
    assert(plan.error.empty() && !plan.moves.empty());
    pager.begin(plan);
    assert(pager.matchesPlan());
    pager.applied(plan.moves[0]);
    assert(!pager.matchesPlan());
    pager.contents = pager.plannedPages[0].slots;
    pager.backpack = pager.plannedBackpack;
    for (chest::Stock& item : pager.contents) if (item.count) item.networkId += 100;
    for (chest::Stock& item : pager.backpack) if (item.count) item.networkId += 100;
    assert(pager.matchesPlan());
    ++pager.contents[0].count;
    assert(!pager.matchesPlan());
    pager.operationOwner = "script-a";
    pager.order = 17;
    pager.publish();
    const Json request = parse(R"({"ticket":"17"})");
    assert(stringField(pager.query(true, "moveStatus", request.get(), "script-a").get(), "ticket") == "17");
    rejects(pager, *request, "script-b");
    rejects(pager, *request, "");
    pager.order = 18;
    pager.operationOwner = "script-b";
    pager.publish();
    assert(stringField(pager.query(true, "moveStatus", request.get(), "script-a").get(), "ticket") == "17");
    pager.results.erase("script-a");
    rejects(pager, *request, "script-a");
    const Json window = parse(R"({"session":"42","first":0})");
    const Json rows = pager.query(true, "window", window.get());
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(rows.get(), "pages")) == 4);
    assert(integerField(rows.get(), "next") == 4);
    const Json empty = object();
    assert(stringField(pager.scriptRead("status", *empty, "script-a").get(), "error") == "opening");
    pager.phase = ChestPagerFeature::Visit::Ready;
    pager.container = InventoryTransactionPort::Container{1, 8, 27, {0, 64, 0}};
    pager.moves.clear();
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(pager.scriptRead("status", *empty, "script-a").get(), "ready")));
    const Json inventory = parse(R"({"session":"42"})");
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(pager.scriptRead("inventory", *inventory, "script-a").get(), "playerSlots")) == 36);
    const Json expired = parse(R"({"session":"43","index":0})");
    assert(stringField(pager.scriptRead("page", *expired, "script-a").get(), "error") == "session_changed");
    for (unsigned index = 0; index < 20; ++index) { ++pager.revision; pager.retain(); }
    assert(pager.snapshots.size() == 8);
    assert(pager.snapshots.front().revision == pager.revision - 7);
    const Json definitions = parse(R"({"entries":{"i:stone":"石头"},"entityNames":{},"nonInventoryNeteaseNames":[],"canonicalExactAliases":{},"blockNameAliases":{},"itemLanguageAliases":{},"legacyStateLanguageKeys":{},"legacySlabFamilyAliases":{},"legacySlabLanguageKeys":{}})");
    const Json languages = parse("[]");
    const DisplayNames names(*definitions, *languages);
    pager.pages[0].slots[0] = stock("minecraft:stone", 30, 3);
    pager.pages[1].slots[0] = stock("minecraft:stone", 20, 4);
    pager.pages[2].slots[0] = stock("minecraft:stone", 1, 5);
    pager.pages[2].slots[0].stackable = false;
    const Json query = parse(R"({"session":"42","query":"STONE","offset":0})");
    const Json found = pager.search(*query, names);
    assert(integerField(found.get(), "total") == 2);
    const cJSON* group = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(found.get(), "groups"), 0);
    assert(integerField(group, "count") == 50);
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(group, "sources")) == 2);
    const Json chinese = parse(R"({"session":"42","query":"石头","offset":0})");
    assert(integerField(pager.search(*chinese, names).get(), "total") == 2);
    InventoryTransactions transactions;
    pager.scope = InventoryTransactions::Session{7, 8};
    pager.world = 7;
    transactions.observeSession(*pager.scope);
    pager.pages.resize(2);
    for (ChestPagerFeature::Page& page : pager.pages) page.slots = chest::Slots(27);
    pager.backpack = chest::Slots(36);
    pager.pages[0].slots[0] = stock("minecraft:stone", 10, 101);
    pager.pages[1].slots[0] = stock("minecraft:dirt", 5, 102);
    chest::Plan crossing;
    crossing.moves = {{{0, 0}, {-1, 0}, 10, false}, {{-1, 0}, {1, 0}, 10, true}, {{-1, 0}, {0, 0}, 5, false}};
    pager.operationOwner = "script-live";
    pager.begin(crossing);
    execute(pager, transactions);
    execute(pager, transactions);
    execute(pager, transactions);
    assert(pager.outcome == "complete" && pager.acknowledged == 3);
    assert(pager.pages[0].slots[0].id == "minecraft:dirt" && pager.pages[0].slots[0].count == 5);
    assert(pager.pages[1].slots[0].id == "minecraft:stone" && pager.pages[1].slots[0].count == 10);
    assert(pager.backpack[0].count == 0);
    const Json events = pager.history.read(7, "7", "0");
    const cJSON* settled = cJSON_GetObjectItemCaseSensitive(events.get(), "events");
    assert(cJSON_GetArraySize(settled) == 3);
    assert(integerField(cJSON_GetArrayItem(settled, 1), "reverseCount") == 5);
    chest::Plan cancelled;
    cancelled.moves = {{{0, 0}, {-1, 0}, 5, false}, {{-1, 0}, {1, 1}, 5, false}};
    pager.begin(cancelled);
    execute(pager, transactions, true);
    assert(pager.outcome == "cancelled" && pager.acknowledged == 1 && pager.moves.empty());
    assert(pager.backpack[0].count == 5 && pager.pages[1].slots[1].count == 0);
    std::cout << "chest pager readback, cross-chest reopen identities, cancellation, search, ownership and bounded snapshots passed\n";
}
