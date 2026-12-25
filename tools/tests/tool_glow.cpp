#include "services/ToolGlow.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    const ToolGlow::Clock::time_point start = ToolGlow::Clock::now();
    ToolGlow glow;
    Json initial = glow.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    Json settings = object();
    cJSON_AddNumberToObject(settings.get(), "radiusPercent", 20);
    cJSON_AddNumberToObject(settings.get(), "intensityPercent", 100);
    glow.configure(*settings.get());
    glow.toggle(true);
    glow.observe(true, start);
    const std::optional<ToolGlow::Glow> active = glow.glow(start + std::chrono::milliseconds(100));
    assert(active && std::abs(active->radius - 0.2f) < 1e-6f && std::abs(active->intensity - 1.0f) < 1e-6f);
    glow.observe(false, start + std::chrono::milliseconds(150));
    assert(!glow.glow(start + std::chrono::milliseconds(160)));
    glow.observe(true, start + std::chrono::milliseconds(200));
    assert(!glow.glow(start + std::chrono::milliseconds(800)));
    glow.reset(true);
    assert(!glow.enabled());
    return 0;
}
