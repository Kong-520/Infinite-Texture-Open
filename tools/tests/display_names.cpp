#include "services/DisplayNames.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::ifstream input(argv[1]);
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const infinite::Json fixture(cJSON_ParseLengthAware(text.c_str(), text.size() + 1), cJSON_Delete);
    assert(fixture);
    const cJSON* definitions = cJSON_GetObjectItemCaseSensitive(fixture.get(), "definitions");
    const cJSON* files = cJSON_GetObjectItemCaseSensitive(fixture.get(), "files");
    const cJSON* queries = cJSON_GetObjectItemCaseSensitive(fixture.get(), "queries");
    assert(definitions && files && queries);
    const infinite::DisplayNames names(*definitions, *files);
    const infinite::Json output(cJSON_CreateArray(), cJSON_Delete);
    for (const cJSON* query = queries->child; query; query = query->next) {
        const std::string_view kind = cJSON_GetArrayItem(query, 0)->valuestring;
        const cJSON* id = cJSON_GetArrayItem(query, 1);
        const std::string identifier(id->valuestring, id->valuestring_length);
        const int aux = cJSON_GetArrayItem(query, 2)->valueint;
        std::string name;
        if (kind == "item") name = names.item(identifier, aux);
        else if (kind == "block") name = names.block(identifier, aux);
        else if (kind == "entity") name = names.entity(identifier);
        else throw std::invalid_argument(std::string(kind));
        cJSON_AddItemToArray(output.get(), cJSON_CreateStringLength(name.data(), name.size()));
    }
    std::cout << infinite::encode(output.get());
}
