#include "services/WeaponTrail.h"
#include "core/Json.h"

#include <array>
#include <cassert>
#include <chrono>
#include <iostream>
#include <vector>

using namespace infinite;
using namespace std::chrono_literals;

namespace {
int trails(const Json& state) {
    const cJSON* value = cJSON_GetObjectItemCaseSensitive(state.get(), "trails");
    assert(cJSON_IsNumber(value));
    return value->valueint;
}

std::array<float, 16> identity() {
    std::array<float, 16> matrix{};
    matrix[0] = 1;
    matrix[5] = 1;
    matrix[10] = 1;
    matrix[15] = 1;
    return matrix;
}
}

int main() {
    WeaponTrail trail;
    const WeaponTrail::Clock::time_point epoch{};
    assert(!trail.enabled());
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(trail.toggle(true).get(), "enabled")));
    trail.observe(7, {1, 2, 3}, epoch);
    assert(trails(trail.status(true)) == 1);
    std::vector<render::Primitive> geometry;
    trail.append(7, identity(), epoch, geometry);
    assert(geometry.size() == 6);
    for (const render::Primitive& primitive : geometry) {
        assert(!primitive.triangle);
        assert(primitive.color == 0xffffffffU);
        assert(primitive.width > 2.5f);
    }
    geometry.clear();
    trail.append(8, identity(), epoch, geometry);
    assert(geometry.empty());
    geometry.clear();
    trail.append(7, identity(), epoch + 219ms, geometry);
    assert(geometry.size() == 6 && (geometry.front().color >> 24U) > 0);
    geometry.clear();
    trail.append(7, identity(), epoch + 220ms, geometry);
    assert(geometry.empty());

    trail.observe(7, {2, 3, 4}, epoch + 230ms);
    assert(trails(trail.status(true)) == 1);
    for (size_t index = 0; index < 40; ++index) trail.observe(7, {double(index), 0, 0}, epoch + 240ms);
    assert(trails(trail.status(true)) == 32);
    geometry.clear();
    trail.append(7, identity(), epoch + 240ms, geometry);
    assert(geometry.size() == 192);

    trail.observe(8, {0, 0, 0}, epoch + 240ms);
    assert(trails(trail.status(true)) == 1);
    trail.leave();
    assert(trails(trail.status(true)) == 0);
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(trail.setEnabled(true, false).get(), "enabled")));
    trail.toggle(true);
    trail.observe(9, {0, 0, 0}, epoch);
    trail.reset(true);
    assert(!trail.enabled() && trails(trail.status(true)) == 0);

    const Error failure("weapon_trail", "broken");
    trail.failed(failure);
    const Json failed = trail.status(false);
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(failed.get(), "ready")));
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(failed.get(), "enabled")));
    assert(std::string(cJSON_GetObjectItemCaseSensitive(failed.get(), "reason")->valuestring) == "broken");
    const Json initial = trail.status(true);
    assert(stringField(initial.get(), "color") == "#FFFFFF");
    assert(integerField(initial.get(), "glowPercent") == 100);
    Json cfg = parse(R"({"color":"#00ff00","glowPercent":160,"lineWidth":4})");
    const Json configured = trail.configure(true, *cfg);
    assert(stringField(configured.get(), "color") == "#00FF00");
    assert(integerField(configured.get(), "glowPercent") == 160);
    assert(integerField(configured.get(), "lineWidth") == 4);
    assert(std::abs(trail.glowIntensity() - 1.6f) < 1e-6f);

    // 1st-person and 3rd-person sweeping weapon swing ribbons + neon glow edges.
    trail.setEnabled(true, true);
    trail.observeSwing(12, epoch);
    trail.observeWorldSwing(12, {0.0, 65.0, 0.0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, epoch);
    std::vector<render::Primitive> fpRibbon, fpGlow, worldRibbon, worldGlow;
    trail.appendRender(12, {0, 65, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, epoch + 120ms,
        fpRibbon, fpGlow, worldRibbon, worldGlow);
    assert(!fpRibbon.empty() && !fpGlow.empty());
    assert(!worldRibbon.empty() && !worldGlow.empty());
    assert(fpRibbon.front().triangle && !fpGlow.front().triangle);
    fpRibbon.clear(); fpGlow.clear(); worldRibbon.clear(); worldGlow.clear();
    trail.appendRender(12, {0, 65, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, epoch + 360ms,
        fpRibbon, fpGlow, worldRibbon, worldGlow);
    assert(fpRibbon.empty() && fpGlow.empty() && worldRibbon.empty() && worldGlow.empty());

    std::cout << "PASS weapon trail state, sweeping swing ribbon, arc geometry, lifetime, bounds, world fencing and cleanup checks\n";
}
