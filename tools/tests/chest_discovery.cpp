#include "services/ChestDiscovery.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <set>

using namespace infinite::chest;

int main() {
    const Position first{1, 2, 3}, second{2, 2, 3};
    assert(identify(first, {true, {}}, {}) == (Location{first, {}}));
    const Location pair{first, second};
    assert(identify(first, {true, second}, Pair{false, first}) == pair);
    assert(identify(second, {false, first}, Pair{true, second}) == pair);
    assert(!identify(first, {true, second}, {}));
    assert(!identify(first, {true, second}, Pair{true, first}));
    assert(!identify(first, {true, second}, Pair{false, Position{3, 2, 3}}));
    for (const std::array<float, 3> center : {std::array<float, 3>{0, 0, 0}, {0.5f, -3.25f, 4.75f}, {-8.9f, 100, -12.5f}}) {
        Discovery discovery(center);
        std::set<Position> positions;
        unsigned iterations = 0;
        while (!discovery.done()) {
            const std::optional<Position> next = discovery.next();
            ++iterations;
            if (!next) continue;
            assert(positions.insert(*next).second);
            const double x = (*next)[0] + .5 - center[0];
            const double y = (*next)[1] + .5 - center[1];
            const double z = (*next)[2] + .5 - center[2];
            assert(x * x + y * y + z * z <= 5.4 * 5.4);
        }
        assert(iterations == 12 * 12 * 12);
        assert(!discovery.next());
        for (int x = -16; x <= 16; ++x) {
            for (int y = -16; y <= 16; ++y) {
                for (int z = -16; z <= 16; ++z) {
                    const double dx = x + .5, dy = y + .5, dz = z + .5;
                    if (dx * dx + dy * dy + dz * dz > 5.4 * 5.4) continue;
                    const Position candidate{static_cast<int>(std::floor(center[0])) + x,
                        static_cast<int>(std::floor(center[1])) + y, static_cast<int>(std::floor(center[2])) + z};
                    const double a = candidate[0] + .5 - center[0], b = candidate[1] + .5 - center[1], c = candidate[2] + .5 - center[2];
                    if (a * a + b * b + c * c <= 5.4 * 5.4) assert(positions.contains(candidate));
                }
            }
        }
    }
    std::cout << "chest reciprocal pairing, unique bounded discovery and scan completion passed\n";
}
