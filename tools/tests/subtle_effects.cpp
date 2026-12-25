#include "game/SubtleEffects.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <chrono>

using namespace infinite;
using namespace infinite::game;
using namespace std::chrono_literals;

namespace {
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
    SubtleEffects feature;
    const Json disabled = feature.status(false);
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(disabled.get(), "ready")));
    assert(!feature.enabled());
    const Json enabled = feature.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));
    const Json schema = SubtleEffects::schema();
    assert(cJSON_GetArraySize(schema.get()) == 3);
    Json settings = object();
    cJSON_AddNumberToObject(settings.get(), "density", 3);
    cJSON_AddNumberToObject(settings.get(), "sizePercent", 100);
    cJSON_AddNumberToObject(settings.get(), "lifetimeMs", 900);
    feature.configure(*settings.get());
    const auto epoch = SubtleEffects::Clock::time_point{};
    const void* player = reinterpret_cast<const void*>(uintptr_t{1});
    const Json effects = parse(R"({"effects":[]})");
    feature.observe(7, player, {1, 2, 3}, {false, false, false}, std::nullopt, *effects.get(), epoch);
    feature.impact(8, {4, 5, 6}, epoch);
    feature.impact(7, {4, 5, 6}, epoch);
    const Json active = feature.status(true);
    assert(cJSON_GetObjectItemCaseSensitive(active.get(), "particles")->valueint == 6);
    std::vector<render::Primitive> geometry;
    feature.append(7, identity(), epoch, geometry);
    assert(geometry.size() == 24);
    for (const render::Primitive& primitive : geometry) {
        assert(primitive.triangle);
        assert((primitive.color & 0x00ffffffU) == 0x00ff8a3dU);
    }
    geometry.clear();
    feature.append(7, identity(), epoch + 420ms, geometry);
    assert(geometry.empty());
    feature.reset(true);
    assert(!feature.enabled());

    SubtleEffects dust;
    dust.toggle(true);
    dust.configure(*settings.get());
    dust.observe(9, player, {0, 0, 0}, {true, true, false}, std::nullopt, *effects.get(), epoch);
    dust.observe(9, player, {0.2, 0, 0}, {true, true, false}, std::nullopt, *effects.get(), epoch + 100ms);
    geometry.clear();
    dust.append(9, identity(), epoch + 100ms, geometry);
    assert(geometry.size() == 8);
    const bool hasDust = std::any_of(geometry.begin(), geometry.end(), [](const render::Primitive& item) {
        return (item.color & 0x00ffffffU) == 0x00c8a878U;
    });
    assert(hasDust);

    SubtleEffects airflow;
    airflow.toggle(true);
    airflow.configure(*settings.get());
    airflow.observe(9, player, {0, 0, 0}, {false, false, true}, std::nullopt, *effects.get(), epoch);
    airflow.observe(9, player, {0.3, -0.1, 0.2}, {false, false, true}, std::nullopt, *effects.get(), epoch + 100ms);
    geometry.clear();
    airflow.append(9, identity(), epoch + 100ms, geometry);
    assert(geometry.size() == 16);
    const bool hasAirflow = std::any_of(geometry.begin(), geometry.end(), [](const render::Primitive& item) {
        return (item.color & 0x00ffffffU) == 0x00c7f2ffU;
    });
    assert(hasAirflow);

    SubtleEffects heat;
    heat.toggle(true);
    heat.configure(*settings.get());
    heat.observe(9, player, {0, 0, 0}, {true, false, false}, std::optional<float>{1.5f},
        *effects.get(), epoch);
    heat.observe(9, player, {0, 0, 0}, {true, false, false}, std::optional<float>{1.5f},
        *effects.get(), epoch + 150ms);
    geometry.clear();
    heat.append(9, identity(), epoch + 150ms, geometry);
    assert(geometry.size() == 8);
    const bool hasHeat = std::any_of(geometry.begin(), geometry.end(), [](const render::Primitive& item) {
        return (item.color & 0x00ffffffU) == 0x00ffd48aU;
    });
    assert(hasHeat);
    std::puts("PASS subtle effects state, schema, impact sparks, sprint dust, gliding airflow and heat particles checks");
}
