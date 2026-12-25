#include "services/FreeCam.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    const FreeCam::Clock::time_point start = FreeCam::Clock::now();
    FreeCam camera;
    Json initial = camera.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    Json settings = object();
    cJSON_AddNumberToObject(settings.get(), "speed", 10);
    cJSON_AddNumberToObject(settings.get(), "sprintPercent", 200);
    cJSON_AddNumberToObject(settings.get(), "smoothingMs", 100);
    camera.configure(*settings.get());
    camera.toggle(true);
    camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 0, 1}, 0, 0, false, start);
    camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 0, 1}, 1, 0, false, start + std::chrono::milliseconds(100));
    const std::optional<std::array<float, 3>> moved = camera.position(9, start + std::chrono::milliseconds(110));
    assert(moved && (*moved)[0] > 0.5f && std::abs((*moved)[1] - 64.0f) < 1e-5f);
    const float firstX = (*moved)[0];
    camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 1, 0}, 0, 1, true, start + std::chrono::milliseconds(200));
    const std::optional<std::array<float, 3>> climbed = camera.position(9, start + std::chrono::milliseconds(210));
    assert(climbed && (*climbed)[0] > firstX && (*climbed)[1] > 64.0f);
    // Explicit vertical Jump (+1) and Sneak (-1) movement.
    const float beforeJumpY = (*climbed)[1];
    camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 0, 1}, 0, 0, false, start + std::chrono::milliseconds(300), 1.0f);
    const std::optional<std::array<float, 3>> ascended = camera.position(9, start + std::chrono::milliseconds(310));
    assert(ascended && (*ascended)[1] > beforeJumpY);
    const float beforeSneakY = (*ascended)[1];
    camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 0, 1}, 0, 0, false, start + std::chrono::milliseconds(450), -1.0f);
    const std::optional<std::array<float, 3>> descended = camera.position(9, start + std::chrono::milliseconds(460));
    assert(descended && (*descended)[1] < beforeSneakY);
    assert(!camera.position(9, start + std::chrono::seconds(2)));
    bool rejected = false;
    try { camera.observe(9, {0, 64, 0}, {1, 0, 0}, {0, 0, 1}, 2, 0, false, start + std::chrono::seconds(3)); }
    catch (const Error& error) { rejected = error.code == "free_camera_input"; }
    assert(rejected);
    camera.reset(true);
    assert(!camera.active());
    return 0;
}
