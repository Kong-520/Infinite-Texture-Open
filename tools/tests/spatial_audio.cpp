#include "services/SpatialAudio.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    SpatialAudio spatial;
    Json initial = spatial.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    Json request = object();
    cJSON_AddNumberToObject(request.get(), "rearPercent", 40);
    cJSON_AddNumberToObject(request.get(), "sidePercent", 60);
    cJSON_AddNumberToObject(request.get(), "nearBoostPercent", 30);
    cJSON_AddNumberToObject(request.get(), "nearRadius", 5);
    cJSON_AddNumberToObject(request.get(), "farPercent", 50);
    cJSON_AddNumberToObject(request.get(), "farStart", 20);
    spatial.configure(*request.get());
    Json enabled = spatial.toggle(true);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(enabled.get(), "enabled")));
    const std::optional<SoundHistory::Listener> listener = SoundHistory::Listener{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
    const float front = spatial.apply(listener, {0, 0, 3}, 1.0f);
    const float side = spatial.apply(listener, {3, 0, 0}, 1.0f);
    const float rear = spatial.apply(listener, {0, 0, -3}, 1.0f);
    const float far = spatial.apply(listener, {0, 0, 40}, 1.0f);
    assert(front > 1.1f);
    assert(side < 0.8f);
    assert(rear < 0.6f);
    assert(std::abs(far - 0.5f) < 1e-6f);
    spatial.reset(true);
    assert(std::abs(spatial.apply(listener, {0, 0, -3}, 1.0f) - 1.0f) < 1e-6f);
    return 0;
}
