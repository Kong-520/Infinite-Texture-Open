#include "render/TrajectoryGeometry.h"
#include "services/Trajectory.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace infinite::trajectory;

namespace {
constexpr Point origin{0, 50, 0};

bool almost(double actual, double expected) { return std::abs(actual - expected) < 1e-6; }

void launches() {
    constexpr std::string_view items[]{"bow", "trident", "ender_pearl", "snowball", "egg", "blue_egg", "brown_egg",
        "splash_potion", "lingering_potion", "experience_bottle"};
    for (std::string_view name : items) assert(supports("minecraft:" + std::string(name)));
    assert(!supports("minecraft:crossbow"));
    assert(!launch("minecraft:bow", origin, origin, {}, std::numeric_limits<double>::quiet_NaN(), 0, std::nullopt));
    assert(!launch("minecraft:bow", origin, origin, {}, 0, 0, 1));
    const std::optional<Flight> bow = launch("minecraft:bow", origin, {1, 51, 1}, {2, 2, 2}, 0, 0, 10);
    assert(bow && almost(bow->velocity[2], 25. / 12) && almost(bow->origin[1], 50.9));
    assert(bow->origin[0] == 1 && bow->velocity[0] == 0 && almost(bow->baseSpeed, 25. / 12));
    assert(!launch("minecraft:trident", origin, origin, {}, 0, 0, 9));
    const std::optional<Flight> trident = launch("minecraft:trident", origin, origin, {.25, 0, 0}, 0, 90, 10);
    assert(trident && almost(trident->velocity[0], -3.75) && almost(trident->baseSpeed, 4));
    const std::optional<Flight> potion = launch("minecraft:splash_potion", origin, origin, {}, 0, 0, std::nullopt);
    assert(potion && potion->velocity[1] > .17 && potion->origin == origin);
}

void collision() {
    const Flight snow = *launch("minecraft:snowball", origin, origin, {}, 0, 0, std::nullopt);
    const Path air = predict(snow, [](const Point&) { return Medium::Air; }, [](const Point&, const Point&) { return Hit{Trace::Clear}; });
    const Path water = predict(snow, [](const Point&) { return Medium::Liquid; }, [](const Point&, const Point&) { return Hit{Trace::Clear}; });
    assert(almost(air.points[2][2], 2.985) && almost(water.points[2][2], 2.4));
    assert(almost(air.points[2][1], 49.87));
    constexpr Target entities[]{{12, {-1, 49, .25}, {1, 51, .40}}, {13, {-1, 49, .6}, {1, 51, .70}}};
    const Path entity = predict(snow, [](const Point&) { return Medium::Air; }, [&](const Point& from, const Point& to) {
        return nearestHit(from, to, {Trace::Block, {0, 49.9, .8}, 2}, entities);
    });
    assert(entity.hit.type == Trace::Entity && entity.hit.entity == 12 && almost(entity.duration, 1. / 6));
    const Path terrain = predict(snow, [](const Point&) { return Medium::Air; }, [&](const Point& from, const Point& to) {
        return nearestHit(from, to, {Trace::Block, {0, 49.9, .2}, 2}, entities);
    });
    assert(terrain.hit.type == Trace::Block && terrain.hit.face == 2 && almost(terrain.duration, .2 / 1.5));
    size_t traces = 0;
    const Path unknown = predict(snow, [](const Point&) { return Medium::Air; }, [&](const Point&, const Point&) {
        if (++traces > 1) return Hit{};
        return Hit{Trace::Clear};
    });
    assert(unknown.size == 2 && unknown.hit.type == Trace::Unknown);
    std::vector<std::array<int, 3>> cells;
    assert(walkCells({.5, .5, .5}, {-1.5, .5, .5}, [&](int x, int y, int z) {
        cells.push_back({x, y, z});
        return true;
    }));
    assert(cells.size() == 3 && cells.back()[0] == -2);
    assert(!walkCells({.5, .5, .5}, {2.5, .5, .5}, [](int x, int, int) { return x == 0; }));
}

void presentation() {
    Path previous;
    previous.size = 2;
    previous.points[0] = {0, 1, 0};
    previous.points[1] = {0, 0, 1};
    previous.duration = .8;
    previous.hit = {Trace::Block, previous.points[1], 1};
    Path current = previous;
    current.points[1] = {1, 0, 1};
    current.hit.point = current.points[1];
    current.duration = .9;
    const std::optional<Path> blended = interpolate(previous, current, .5);
    assert(blended && almost(blended->duration, .85) && almost(blended->hit.point[0], .5));
    current.hit.face = 2;
    assert(!interpolate(previous, current, .5));
    std::vector<infinite::render::Primitive> geometry;
    infinite::render::trajectoryGeometry(previous, 0xaabbcc, 100, 120, 200, geometry);
    assert(geometry.size() == 35 && (geometry[0].color & 0x00ffffffU) == 0xaabbccU &&
        (geometry[0].color >> 24U) == 244U && almost(geometry[0].width, 6));
    assert(almost(geometry[1].points[0], .46) && almost(geometry[1].points[1], .012));
    geometry.clear();
    previous.hit = {};
    infinite::render::trajectoryGeometry(previous, 0xffffff, 0, 100, 100, geometry);
    assert(geometry.size() == 1 && (geometry[0].color >> 24U) == 31U &&
        (geometry[0].color & 0x00ffffffU) == 0xffffffU);
}
}

int main() {
    launches();
    collision();
    presentation();
    std::puts("trajectory fixture passed");
}
