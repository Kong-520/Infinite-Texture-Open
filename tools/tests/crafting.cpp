#include "services/Crafting.h"
#include "services/ChestMemory.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace infinite;

namespace {
Json boxes(cJSON_CreateArray(), cJSON_Delete);
int lookups = 0;

const cJSON& field(const cJSON& parent, const char* key) {
    const cJSON* entry = cJSON_GetObjectItemCaseSensitive(&parent, key);
    assert(entry);
    return *entry;
}
const cJSON& at(const cJSON& array, int index) {
    const cJSON* entry = cJSON_GetArrayItem(&array, index);
    assert(entry);
    return *entry;
}
}

Json infinite::chestStorage(const cJSON& request) {
    if (stringField(&request, "worldId") != "stable:v1:test|0" || stringField(&request, "action") != "search")
        throw std::runtime_error("world-scoped lookup");
    const int offset = integerField(&request, "offset");
    const int limit = integerField(&request, "limit");
    const int total = cJSON_GetArraySize(boxes.get());
    const int end = std::min(offset + limit, total);
    ++lookups;
    Json result = object();
    cJSON* entries = cJSON_AddArrayToObject(result.get(), "entries");
    for (int i = offset; i < end; ++i) cJSON_AddItemToArray(entries, cJSON_Duplicate(&at(*boxes, i), true));
    cJSON_AddBoolToObject(result.get(), "hasMore", end < total);
    return result;
}

void testLocations(const Crafting& book, const cJSON& alias) {
    const cJSON& expected = field(alias, "expected");
    const std::string id = stringField(&expected, "id");
    const int aux = integerField(&expected, "aux");
    const Json result = parse(R"({"worldId":"stable:v1:test|0","dimension":0,"materials":[]})");
    cJSON* materials = cJSON_GetObjectItemCaseSensitive(result.get(), "materials");
    const auto addItem = [](cJSON& array, const std::string& id, int aux, const char* field, int count) {
        Json row = object();
        setString(row.get(), "id", id);
        cJSON_AddNumberToObject(row.get(), "aux", aux);
        cJSON_AddNumberToObject(row.get(), field, count);
        cJSON_AddItemToArray(&array, row.release());
    };
    addItem(*materials, id, aux, "missing", 6);
    addItem(*materials, id, -1, "missing", 3);
    addItem(*materials, "minecraft:dirt", 0, "missing", 0);
    for (int i = 0; i < 70; ++i) {
        Json entry = parse(R"({"y":70,"z":8,"observedAt":1789123456789,"items":[]})");
        cJSON_AddNumberToObject(entry.get(), "x", i);
        cJSON_AddNumberToObject(entry.get(), "dimension", i < 63);
        cJSON* items = cJSON_GetObjectItemCaseSensitive(entry.get(), "items");
        addItem(*items, stringField(&alias, "id"), integerField(&alias, "aux"), "count", 11);
        addItem(*items, stringField(&alias, "id"), integerField(&alias, "aux"), "count", 11);
        addItem(*items, id, aux + 1, "count", 4);
        cJSON_AddItemToArray(boxes.get(), entry.release());
    }
    ChestMemory memory;
    memory.locate(*result, book);
    const cJSON& exact = at(*materials, 0);
    const cJSON& locations = field(exact, "locations");
    const cJSON& anyLocations = field(at(*materials, 1), "locations");
    if (lookups != 2 || cJSON_GetArraySize(&locations) != 5 || integerField(&at(locations, 0), "x") != 63 ||
        integerField(&at(locations, 4), "x") != 67 ||
        integerField(&at(locations, 0), "observedAt") != 1789123456789LL ||
        integerField(&at(locations, 0), "count") != 22 ||
        integerField(&at(anyLocations, 0), "count") != 26 || integerField(&exact, "missing") != 6 ||
        cJSON_GetObjectItemCaseSensitive(&at(*materials, 2), "locations"))
        throw std::runtime_error("material locations, paging, dimension, alias or counts");
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    try {
        std::ifstream input(argv[1]);
        const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const Json fixture = parse(text);
        const Crafting book(field(*fixture, "catalog"));
        testLocations(book, at(field(*fixture, "aliases"), 0));
        const Json files = parse("[]");
        const DisplayNames names(field(*fixture, "names"), *files);
        const Json search = book.targets("crafting_table", names);
        const cJSON& table = at(field(*search, "targets"), 0);
        if (stringField(&table, "key") != "minecraft:crafting_table@0") throw std::runtime_error("exact crafting target");
        const Json request = parse(R"({"quantity":2,"selections":{}})");
        setString(request.get(), "recipe", stringField(&table, "recipe"));
        const Json offline = parse(R"({"ready":false,"error":"world_unavailable"})");
        const Json plan = book.checklist(*request, *offline, names);
        const cJSON& decisions = field(*plan, "decisions");
        if (cJSON_IsTrue(&field(*plan, "inventoryApplied")) || cJSON_GetArraySize(&field(*plan, "steps")) == 0 ||
            cJSON_GetArraySize(&decisions) == 0 ||
            stringField(&at(field(at(decisions, 0), "options"), 0), "name").empty())
            throw std::runtime_error("offline checklist and alternatives");
        const Json bag = parse(R"({"ready":true,"items":[{"id":"minecraft:crafting_table","aux":0,"count":2}],
            "worldId":"stable:v1:test|0","dimension":0})");
        const Json complete = book.checklist(*request, *bag, names);
        if (!cJSON_IsTrue(&field(*complete, "inventoryApplied")) || integerField(complete.get(), "targetFromInventory") != 2 ||
            cJSON_GetArraySize(&field(*complete, "steps")) != 0)
            throw std::runtime_error("checklist inventory deduction");
        for (const cJSON* test = field(*fixture, "queries").child; test; test = test->next) {
            const cJSON& arguments = field(*test, "args");
            const std::string operation = at(arguments, 0).valuestring;
            const bool valid = Crafting::validArguments(operation, &arguments);
            if (valid != static_cast<bool>(cJSON_IsTrue(&field(*test, "valid"))))
                throw std::runtime_error("argument contract " + encode(&arguments));
            const cJSON* expected = cJSON_GetObjectItemCaseSensitive(test, "expected");
            if (!valid || !expected) continue;
            const Json actual = book.query(operation, &arguments, names);
            if (!cJSON_Compare(actual.get(), expected, true))
                throw std::runtime_error("query " + encode(&arguments) + "\n" + encode(actual.get()) + "\n" + encode(expected));
        }
        for (const cJSON* test = field(*fixture, "aliases").child; test; test = test->next) {
            const Crafting::Item item = book.canonical(stringField(test, "id"), integerField(test, "aux"));
            const cJSON& expected = field(*test, "expected");
            if (item.id != stringField(&expected, "id") || item.aux != integerField(&expected, "aux"))
                throw std::runtime_error("canonical alias " + encode(test));
        }
        const Json results(cJSON_CreateArray(), cJSON_Delete);
        for (const cJSON* test = field(*fixture, "plans").child; test; test = test->next) {
            Crafting::Ledger stock;
            for (const cJSON* item = field(*test, "stock").child; item; item = item->next) {
                const Crafting::Item key{stringField(item, "id"), static_cast<int>(integerField(item, "aux"))};
                stock[key] = integerField(item, "count");
            }
            Crafting::Selections selections;
            for (const cJSON* entry = field(*test, "selections").child; entry; entry = entry->next) {
                selections.emplace(entry->string, entry->valuestring);
            }
            const Crafting::Item target{stringField(test, "id"), static_cast<int>(integerField(test, "aux"))};
            Json result = book.plan(target, integerField(test, "quantity"), std::move(stock), selections);
            cJSON_AddItemToArray(results.get(), result.release());
        }
        std::cout << encode(results.get());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
