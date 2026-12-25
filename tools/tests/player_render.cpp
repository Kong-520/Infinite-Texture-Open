#include "services/PlayerRender.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    const PlayerRender::Clock::time_point start = PlayerRender::Clock::now();
    PlayerRender render;
    Json initial = render.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));

    Json settings = object();
    cJSON_AddNumberToObject(settings.get(), "fill", 0.5);
    cJSON_AddNumberToObject(settings.get(), "wave", 0.3);
    cJSON_AddNumberToObject(settings.get(), "haloRadius", 2.0);
    render.configure(*settings.get());
    render.toggle(true);
    render.observe(5, {10, 64, -3}, start);

    const std::optional<PlayerRender::SilhouetteStyle> style = render.silhouette(
        5, start + std::chrono::milliseconds(250), {1.0, 1.0, 0x66d9ffU});
    assert(style.has_value());
    assert(style->color == 0xff66d9ffU);
    assert(std::abs(style->fill - 0.5f) < 1e-5f);
    assert(std::abs(style->wave - 0.3f) < 1e-5f);
    assert(style->borderPx >= 1.2f && style->borderPx <= 4.5f);
    assert(style->glowPadPx >= 2.5f && style->glowPadPx <= 14.0f);
    assert(std::abs(style->phase - 0.25f) < 1e-4f);

    // Zero glow, wrong world, or expired observation produce no draw style.
    assert(!render.silhouette(5, start + std::chrono::milliseconds(100), {1.0, 0.0, 0x66d9ffU}));
    assert(!render.silhouette(6, start + std::chrono::milliseconds(120), {1.0, 1.0, 0x66d9ffU}));
    assert(!render.silhouette(5, start + std::chrono::seconds(2), {1.0, 1.0, 0x66d9ffU}));

    bool rejected = false;
    Json invalid = object();
    cJSON_AddNumberToObject(invalid.get(), "fill", 2.0);
    cJSON_AddNumberToObject(invalid.get(), "wave", 0.2);
    cJSON_AddNumberToObject(invalid.get(), "haloRadius", 1.0);
    try { render.configure(*invalid.get()); }
    catch (const Error& error) { rejected = error.code == "invalid_argument"; }
    assert(rejected);

    render.reset(true);
    assert(!render.enabled());
    return 0;
}
