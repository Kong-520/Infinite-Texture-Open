#include "game/HitEffect.h"
#include <cassert>
#include <cstdio>

using namespace infinite;
using namespace infinite::game;

int main() {
    HitEffect feature;
    assert(!feature.enabled());
    const Json enabled = feature.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));
    feature.observe(7, {1, 2, 3}, HitEffect::Clock::now());
    std::vector<render::Primitive> geometry;
    feature.append(7, {0.0f, 0.0f, 0.0f}, HitEffect::Clock::now(), geometry);
    assert(!geometry.empty());
    feature.reset(true);
    assert(!feature.enabled());
    std::puts("PASS hit effect state and geometry checks");
}
