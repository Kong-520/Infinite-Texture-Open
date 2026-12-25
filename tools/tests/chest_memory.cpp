#include "services/ChestMemory.h"
#include <functional>
#include <iostream>
#include <utility>

using namespace infinite;
namespace {
int checks = 0;
std::vector<std::string> writes;
std::function<void()> onSave;
bool failSave = false;

void check(bool ok, const char* label) {
    if (!ok) throw std::runtime_error(label);
    ++checks;
}

std::string registry() {
    const std::string name = "minecraft:stone";
    std::string bytes{1, static_cast<char>(name.size())};
    bytes += name;
    bytes += std::string{5, 0, 0, 2, 10, 0, 9, 1, 'a', 3, 4, 2, 4, 0};
    return bytes;
}

std::string content(uint8_t slots, uint8_t name) {
    std::string body{9, static_cast<char>(slots), 10, 7, 0, 2, 1, 3, 0, 0};
    body.append(slots - 1, 0);
    body += std::string{static_cast<char>(name), 0, 0};
    return body;
}
}

Json infinite::chestStorage(const cJSON& command) {
    const std::string action = stringField(&command, "action");
    if (action == "save") {
        if (failSave) throw Error("chest_storage", "fixture");
        writes.push_back(encode(cJSON_GetObjectItemCaseSensitive(&command, "rows")));
        if (onSave) std::exchange(onSave, {})();
    }
    return parse(encode(&command));
}

int main() {
    using Chest = ChestMemory;
    Chest book;
    book.configure(true);
    const std::string world = "stable:v1:" + std::string(64, 'a') + "|0";
    const std::string open{9, 0, 3, 64, 6, 1, 10};
    const std::string clear{9, 0, 0, 0, 0, 0};
    const std::string optional{9, 1, 0, 0, 10, 1, 0, 0, 0, 0, 0};
    const Json query = parse(R"(["requestChestMemoryPage","石头",0,4])");
    check(Chest::validPage(query.get()), "Valid page");
    check(!Chest::validPage(parse(R"(["requestChestMemoryPage","",-1,1])").get()), "Negative offset");
    check(!Chest::validPage(parse(R"(["requestChestMemoryPage","",1,4.5])").get()), "Fractional limit");
    check(stringField(book.page(1, *query).get(), "error") == "world_unavailable", "Missing world");
    book.receive(1, Chest::registry, registry());
    book.enter(1, world, 0);
    check(stringField(book.page(1, *query).get(), "worldId") == world, "Exact SQLite world key");
    book.receive(1, Chest::open, open);
    book.receive(1, Chest::slot, optional);
    book.receive(1, Chest::content, content(27, 1));
    book.receive(1, Chest::slot, clear);
    book.commit();
    check(writes.empty(), "Unbound or incomplete slots cannot replace a saved chest");
    book.receive(1, Chest::content, content(27, 0));
    book.receive(1, Chest::slot, clear);
    onSave = [&] { book.receive(1, Chest::slot, optional); };
    book.commit();
    check(writes.size() == 1, "One storage call per batch");
    const Json rows = parse(writes.front());
    check(cJSON_GetArraySize(rows.get()) == 2, "Full and fixed-context update saved");
    const cJSON* first = cJSON_GetArrayItem(rows.get(), 0);
    check(integerField(first, "x") == -2 && integerField(first, "y") == 64 && integerField(first, "z") == 3, "Open coordinates");
    check(integerField(first, "slotCount") == 27 && stringField(first, "worldId") == world, "Single chest scope");
    const cJSON* stone = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(first, "items"), 0);
    check(stringField(stone, "id") == "minecraft:stone" && integerField(stone, "count") == 7 && integerField(stone, "aux") == 2,
        "Registry identifier, count and auxiliary value");
    const cJSON* second = cJSON_GetArrayItem(rows.get(), 1);
    check(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(second, "items")) == 0, "Cleared slot");
    book.commit();
    check(writes.size() == 2 && writes.back().find(R"("slot":1)") != std::string::npos, "Arrival during commit remains pending");
    book.receive(1, Chest::close, std::string{9, 0, 1});
    book.receive(1, Chest::content, content(27, 0));
    book.commit();
    check(writes.size() == 2, "Closed window ignores late content");
    book.receive(1, Chest::open, open);
    std::string damaged = content(54, 7);
    damaged.pop_back();
    book.receive(1, Chest::content, damaged);
    bool failed = false;
    try { book.commit(); }
    catch (const Error& error) { failed = error.code == "chest_memory"; }
    check(failed && writes.size() == 2, "Malformed storage tail is reported and never saved");
    book.receive(1, Chest::open, open);
    book.receive(1, Chest::content, content(54, 7));
    failSave = true;
    failed = false;
    try { book.commit(); }
    catch (const Error& error) { failed = error.code == "chest_storage"; }
    check(failed, "SQLite failure reported");
    failSave = false;
    book.commit();
    check(writes.size() == 2, "No automatic repeat of a failed batch");
    book.commit(true);
    check(writes.size() == 3 && writes.back().find(R"("slotCount":54)") != std::string::npos, "Explicit save retains double chest");
    book.receive(1, Chest::dimensionChange, {});
    book.enter(2, world.substr(0, world.size() - 1) + "1", 1);
    book.receive(1, Chest::open, open);
    book.receive(2, Chest::content, content(27, 0));
    book.commit();
    check(writes.size() == 3, "Previous dimension cannot reopen a window");
    book.receive(2, Chest::open, open);
    book.receive(2, Chest::content, content(27, 0));
    book.commit();
    check(writes.size() == 4 && writes.back().find(R"("dimension":1)") != std::string::npos, "Dimension change keeps the item registry");
    book.receive(2, Chest::slot, clear);
    book.toggle();
    book.commit();
    check(writes.size() == 4, "Disabling recording clears pending observations");
    check(stringField(book.page(2, *query).get(), "error") == "chest_memory_disabled", "Disabled page result");
    book.toggle();
    book.enter(3, "stable:v1:" + std::string(64, 'b') + "|0", 0);
    book.receive(3, Chest::open, open);
    book.receive(3, Chest::content, content(27, 0));
    failed = false;
    try { book.commit(); }
    catch (const Error& error) { failed = error.code == "chest_memory"; }
    check(failed && writes.size() == 4, "New save cannot reuse previous registry");
    book.receive(3, Chest::registry, registry());
    book.receive(3, Chest::open, open);
    book.receive(3, Chest::content, content(27, 0));
    book.commit();
    check(writes.size() == 5, "New registry enables capture in current save");
    book.leave();
    check(stringField(book.page(3, *query).get(), "error") == "world_unavailable", "Authorization change drops world and window");
    std::cout << "PASS " << checks << " chest memory checks\n";
}
