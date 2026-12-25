#include "game/ItemInfoHud.h"
#include <cassert>
#include <cstdio>

using namespace infinite::game;
using namespace infinite;

int main() {
    ItemInfoHud feature;
    assert(!feature.enabled());
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(feature.status(false).get(), "ready")));

    const Json enabled = feature.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "ready")));
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));

    feature.reset(false);
    assert(feature.enabled());
    feature.setEnabled(true, false);
    assert(!feature.enabled());
    feature.setEnabled(true, true);
    feature.reset(true);
    assert(!feature.enabled());
    std::puts("PASS 5 item information HUD state checks");
}
