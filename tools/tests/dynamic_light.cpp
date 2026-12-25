#include "services/DynamicLight.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    const DynamicLight::Clock::time_point start = DynamicLight::Clock::now();
    DynamicLight light;
    Json initial = light.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    Json request = object();
    cJSON_AddNumberToObject(request.get(), "radiusPercent", 30);
    cJSON_AddNumberToObject(request.get(), "intensityPercent", 90);
    light.configure(*request.get());
    Json enabled = light.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));

    light.observe(true, start);
    std::optional<DynamicLight::Glow> glow = light.glow(start + std::chrono::milliseconds(100));
    assert(glow && std::abs(glow->radius - 0.3f) < 1e-6f && std::abs(glow->intensity - 0.9f) < 1e-6f);
    light.observe(false, start + std::chrono::milliseconds(150));
    assert(!light.glow(start + std::chrono::milliseconds(160)));
    light.observe(true, start + std::chrono::milliseconds(200));
    assert(!light.glow(start + std::chrono::milliseconds(800)));
    light.reset(true);
    assert(!light.enabled());
    return 0;
}
