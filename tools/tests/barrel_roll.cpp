#include "services/BarrelRoll.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    const BarrelRoll::Clock::time_point start = BarrelRoll::Clock::now();
    BarrelRoll roll;
    Json initial = roll.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    Json request = object();
    cJSON_AddNumberToObject(request.get(), "bankingStrength", 20);
    cJSON_AddNumberToObject(request.get(), "rightingStrength", 50);
    cJSON_AddNumberToObject(request.get(), "sensitivityPercent", 100);
    cJSON_AddNumberToObject(request.get(), "smoothingMs", 100);
    cJSON_AddBoolToObject(request.get(), "submergedDisable", true);
    roll.configure(*request.get());
    Json enabled = roll.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));

    roll.observe(7, true, false, 0, 0, start);
    roll.observe(7, true, false, 0, 1, start + std::chrono::milliseconds(100));
    roll.observe(7, true, false, 1, 1, start + std::chrono::milliseconds(200));
    const std::optional<float> banked = roll.angle(7, start + std::chrono::milliseconds(210));
    assert(banked && *banked < -0.1f);

    roll.observe(7, true, true, 1, 1, start + std::chrono::milliseconds(300));
    const std::optional<float> wet = roll.angle(7, start + std::chrono::milliseconds(310));
    assert(wet && std::abs(*wet) < std::abs(*banked));

    roll.observe(7, false, false, 1, 1, start + std::chrono::milliseconds(500));
    assert(!roll.angle(7, start + std::chrono::milliseconds(1300)));

    roll.observe(8, true, false, 100, 100, start + std::chrono::milliseconds(1400));
    const std::optional<float> resetWorld = roll.angle(8, start + std::chrono::milliseconds(1410));
    assert(resetWorld && std::abs(*resetWorld) < 0.0001f);

    Json disabled = roll.setEnabled(true, false);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(disabled.get(), "enabled")));
    assert(!roll.angle(8, start + std::chrono::milliseconds(1420)));
    return 0;
}
