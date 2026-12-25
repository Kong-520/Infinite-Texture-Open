#include "game/CameraMotionBlur.h"
#include <cassert>
#include <cmath>

using namespace infinite;
using namespace infinite::game;

int main() {
    CameraMotionBlur blur;
    const Json schema = blur.schema();
    assert(cJSON_GetArraySize(schema.get()) == 3);
    const Json initial = blur.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    for (const cJSON* field = schema.get()->child; field; field = field->next) {
        const char* key = cJSON_GetObjectItemCaseSensitive(field, "key")->valuestring;
        const int minimum = cJSON_GetObjectItemCaseSensitive(field, "min")->valueint;
        const int maximum = cJSON_GetObjectItemCaseSensitive(field, "max")->valueint;
        const int initialValue = cJSON_GetObjectItemCaseSensitive(field, "default")->valueint;
        const cJSON* setting = cJSON_GetObjectItemCaseSensitive(initial.get(), key);
        assert(setting->valueint == initialValue);
        assert(initialValue >= minimum && initialValue <= maximum);
    }

    const Json configured = parse(
        R"({"pixelsPerRadianPerSecond":24,"maximumBlurPixels":12,"minimumAngularVelocity":30})");
    blur.configure(true, *configured.get());
    const Json configuredStatus = blur.status(true);
    assert(cJSON_GetObjectItemCaseSensitive(configuredStatus.get(), "pixelsPerRadianPerSecond")->valueint == 24);
    assert(cJSON_GetObjectItemCaseSensitive(configuredStatus.get(), "maximumBlurPixels")->valueint == 12);
    assert(cJSON_GetObjectItemCaseSensitive(configuredStatus.get(), "minimumAngularVelocity")->valueint == 30);
    blur.setEnabled(true, true);
    CameraSnapshot::View first{};
    first.right = {1, 0, 0};
    first.up = {0, 1, 0};
    first.forward = {0, 0, -1};
    const CameraMotionBlur::Clock::time_point now{};
    assert(!blur.sample(5, first, now));

    constexpr double yaw = 0.05;
    CameraSnapshot::View second = first;
    second.forward = {static_cast<float>(std::sin(yaw)), 0, static_cast<float>(-std::cos(yaw))};
    const std::optional<CameraMotionBlur::Blur> sample =
        blur.sample(5, second, now + std::chrono::milliseconds{16});
    assert(sample);
    assert(std::abs(sample->radiusPixels - static_cast<float>(yaw * 24)) < 0.01f);
    assert(std::abs(std::abs(sample->directionX) - 1.0f) < 0.01f);
    assert(std::abs(sample->directionY) < 0.01f);

    const std::optional<CameraMotionBlur::Blur> stationary =
        blur.sample(5, second, now + std::chrono::milliseconds{32});
    assert(!stationary);
    assert(!blur.sample(6, second, now + std::chrono::milliseconds{48}));

    blur.reset(false);
    assert(blur.enabled());
    blur.reset(true);
    assert(!blur.enabled());
}
