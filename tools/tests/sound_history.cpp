#include "services/SoundHistory.h"
#include <cassert>
#include <cmath>
#include <numbers>

using namespace infinite;

int main() {
    const SoundHistory::Clock::time_point start = SoundHistory::Clock::now();
    SoundHistory history;
    assert(SoundHistory::classify("random.explode") == SoundHistory::Category::Combat);
    assert(SoundHistory::classify("step.grass") == SoundHistory::Category::Movement);
    assert(SoundHistory::classify("music.game") == SoundHistory::Category::Music);
    assert(SoundHistory::label("mob.zombie.say", SoundHistory::Category::Mob) == "生物·僵尸·叫声");
    assert(SoundHistory::label("mob.piglin.ambient", SoundHistory::Category::Mob) == "生物·猪灵·环境");
    assert(SoundHistory::label("hit.nylium", SoundHistory::Category::Block) == "命中·菌岩");
    assert(SoundHistory::label("mob.llama.step", SoundHistory::Category::Mob) == "生物·羊驼·脚步");

    assert(history.record(7, "random.click", true, {0, 0, 2}, 1.0f, 1.0f, start));
    assert(history.record(7, "random.click", true, {0, 0, 2.2f}, 0.7f, 1.1f, start + std::chrono::milliseconds(100)));
    Json recent = history.recent(7, start + std::chrono::milliseconds(200));
    cJSON* recentRows = cJSON_GetObjectItemCaseSensitive(recent.get(), "sounds");
    assert(cJSON_GetArraySize(recentRows) == 1);
    cJSON* coalesced = cJSON_GetArrayItem(recentRows, 0);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(coalesced, "spatial")));
    assert(std::abs(cJSON_GetObjectItemCaseSensitive(coalesced, "volume")->valuedouble - 0.7) < 1e-6);
    assert(cJSON_GetObjectItemCaseSensitive(coalesced, "count")->valueint == 2);

    assert(history.record(7, "mob.zombie.say", true, {0, 0, 8}, 1.0f, 1.0f, start + std::chrono::milliseconds(250)));
    assert(history.record(7, "random.click", true, {8, 0, 0}, 1.0f, 1.0f, start + std::chrono::milliseconds(300)));
    assert(history.record(7, "random.explode", true, {70, 0, 0}, 1.0f, 1.0f, start + std::chrono::milliseconds(350)));
    assert(history.record(7, "ui.button.click", false, {0, 0, 0}, 1.0f, 1.0f, start + std::chrono::milliseconds(400)));
    const SoundHistory::Listener listener{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};

    Json subtitles = history.subtitles(7, &listener, start + std::chrono::milliseconds(500), 64.0f);
    cJSON* subtitleRows = cJSON_GetObjectItemCaseSensitive(subtitles.get(), "sounds");
    assert(cJSON_GetArraySize(subtitleRows) == 4);
    bool sawFront = false;
    for (int index = 0; index < cJSON_GetArraySize(subtitleRows); ++index) {
        cJSON* row = cJSON_GetArrayItem(subtitleRows, index);
        cJSON* angle = cJSON_GetObjectItemCaseSensitive(row, "angle");
        if (std::string(cJSON_GetObjectItemCaseSensitive(row, "id")->valuestring) == "mob.zombie.say") {
            assert(cJSON_IsNumber(angle));
            assert(std::abs(angle->valuedouble) < 1e-6);
            sawFront = true;
        }
    }
    assert(sawFront);

    Json compass = history.compass(7, listener, start + std::chrono::milliseconds(500), 64.0f);
    cJSON* compassRows = cJSON_GetObjectItemCaseSensitive(compass.get(), "sounds");
    assert(cJSON_GetArraySize(compassRows) == 3);
    bool sawRight = false;
    for (int index = 0; index < cJSON_GetArraySize(compassRows); ++index) {
        cJSON* row = cJSON_GetArrayItem(compassRows, index);
        if (std::string(cJSON_GetObjectItemCaseSensitive(row, "id")->valuestring) == "random.click" &&
            cJSON_GetObjectItemCaseSensitive(row, "angle")->valuedouble > 1.5) sawRight = true;
    }
    assert(sawRight);

    history.selectWorld(8);
    Json cleared = history.recent(8, start + std::chrono::milliseconds(600));
    assert(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cleared.get(), "sounds")) == 0);
    assert(!history.record(8, "line\nbreak", true, {0, 0, 0}, 1, 1, start));
    std::string oversized(SoundHistory::nameCapacity, 'a');
    assert(!history.record(8, oversized, true, {0, 0, 0}, 1, 1, start));
    return 0;
}
