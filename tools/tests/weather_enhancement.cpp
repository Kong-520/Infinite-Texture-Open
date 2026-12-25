#include "game/WeatherEnhancement.h"
#include <cassert>
#include <cmath>

using namespace infinite;
using namespace infinite::game;

int main() {
    WeatherEnhancement weather;
    assert(!weather.enabled());
    assert(!weather.frame(1, WeatherEnhancement::Clock::time_point{}));

    weather.setEnabled(true, true);
    const WeatherEnhancement::Clock::time_point start{};
    weather.observe(7, 0.8f, 0.3f, start);
    const std::optional<WeatherEnhancement::Frame> active = weather.frame(7, start);
    assert(active);
    assert(std::abs(active->rain - 0.8f) < 0.0001f);
    assert(std::abs(active->lightning - 0.3f) < 0.0001f);

    assert(!weather.frame(8, start));
    assert(!weather.frame(7, start + std::chrono::milliseconds{501}));
    weather.observe(7, 0, 0, start + std::chrono::milliseconds{510});
    assert(!weather.frame(7, start + std::chrono::milliseconds{510}));

    weather.observe(7, 0.2f, 0.1f, start + std::chrono::milliseconds{520});
    weather.reset(false);
    assert(weather.enabled());
    assert(!weather.frame(7, start + std::chrono::milliseconds{520}));
    weather.observe(7, 0.5f, 0.2f, start + std::chrono::milliseconds{530});
    weather.reset(true);
    assert(!weather.enabled());
    assert(!weather.frame(7, start + std::chrono::milliseconds{530}));
}
