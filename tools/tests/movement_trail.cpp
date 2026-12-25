#include "game/MovementTrail.h"
#include <cassert>

using namespace infinite;
using namespace infinite::game;

int main() {
    MovementTrail trail;
    trail.setEnabled(true, true);
    const MovementTrail::Clock::time_point now{};
    trail.observe(3, 11, {0, 2, 0}, now);
    trail.observe(3, 11, {1, 2, 0}, now + std::chrono::milliseconds{60});

    std::vector<render::Primitive> geometry;
    trail.append(3, now + std::chrono::milliseconds{60}, geometry);
    assert(geometry.size() == 1);
    assert((geometry[0].points == std::array<double, 9>{0, 2, 0, 1, 2, 0, 0, 0, 0}));
    assert(geometry[0].color == 0xffffffffU && !geometry[0].triangle);

    geometry.clear();
    trail.observe(3, 12, {8, 2, 0}, now + std::chrono::milliseconds{120});
    trail.append(3, now + std::chrono::milliseconds{120}, geometry);
    assert(geometry.empty());

    trail.observe(4, 12, {9, 2, 0}, now + std::chrono::milliseconds{180});
    trail.append(4, now + std::chrono::milliseconds{180}, geometry);
    assert(geometry.empty());

    trail.reset(true);
    assert(!trail.enabled());
    trail.append(4, now + std::chrono::milliseconds{180}, geometry);
    assert(geometry.empty());
}
