#include "game/UnderwaterCaustics.h"
#include <cassert>

using namespace infinite::game;

int main() {
    UnderwaterCaustics effect;
    assert(!effect.enabled());

    effect.setEnabled(true, true);
    const UnderwaterCaustics::Clock::time_point start{};
    effect.observe(4, false, start);
    assert(!effect.frame(4, start));

    effect.observe(4, true, start + std::chrono::milliseconds{16});
    assert(effect.frame(4, start + std::chrono::milliseconds{16}));
    assert(!effect.frame(5, start + std::chrono::milliseconds{16}));
    assert(!effect.frame(4, start + std::chrono::milliseconds{517}));

    effect.observe(4, true, start + std::chrono::milliseconds{520});
    effect.reset(false);
    assert(effect.enabled());
    assert(!effect.frame(4, start + std::chrono::milliseconds{520}));

    effect.observe(4, true, start + std::chrono::milliseconds{530});
    effect.reset(true);
    assert(!effect.enabled());
    assert(!effect.frame(4, start + std::chrono::milliseconds{530}));
}
