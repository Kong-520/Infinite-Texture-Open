#include "services/DeathDissolve.h"
#include "core/Json.h"

#include <array>
#include <cassert>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>

using namespace infinite;
using namespace std::chrono_literals;

namespace {
using Effect = DeathDissolve;
using Actor = Effect::ActorSample;

Actor actor(uint64_t key, int32_t health, double x = 0, uint64_t runtimeId = 0) {
    return {key, {x, 64.0, 0.0}, 1.8, health, 20, runtimeId, 0.6};
}

std::string actorEventPacketBody(uint64_t runtimeId, uint8_t eventId, uint8_t data = 0) {
    std::string out;
    uint64_t value = runtimeId;
    do {
        uint8_t byte = static_cast<uint8_t>(value & 0x7fU);
        value >>= 7;
        if (value != 0) byte |= 0x80U;
        out.push_back(static_cast<char>(byte));
    } while (value != 0);
    out.push_back(static_cast<char>(eventId));
    out.push_back(static_cast<char>(data));
    return out;
}

int bursts(const Json& state) {
    const cJSON* value = cJSON_GetObjectItemCaseSensitive(state.get(), "bursts");
    assert(cJSON_IsNumber(value));
    return value->valueint;
}

std::array<Actor, 1> one(Actor value) {
    return {value};
}

std::array<float, 16> simpleProj() {
    std::array<float, 16> matrix{};
    matrix[0] = 1.0f;
    matrix[5] = 1.0f;
    matrix[10] = 1.0f;
    matrix[11] = 1.0f; // cw = z
    matrix[15] = 0.0f;
    return matrix;
}
} // namespace

int main() {
    Effect effect;
    const Effect::Clock::time_point epoch{};
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(effect.status(true).get(), "enabled")));
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(effect.toggle(true).get(), "enabled")));

    // 1. Captured living 3D model -> intact frozen model during hold -> 3D voxel blocks floating up!
    int fakeActor = 0;
    std::vector<render::ModelTriangle> modelTris{
        {{0.0f, 0.0f, 3.0f}, {0.8f, 0.0f, 3.0f}, {0.8f, 1.4f, 3.0f}, 1U},
        {{0.0f, 0.0f, 3.0f}, {0.8f, 1.4f, 3.0f}, {0.0f, 1.4f, 3.0f}, 1U}
    };
    std::vector<render::ModelCube> modelCubes{
        {{0.0f, 0.0f, 3.0f}, {0.8f, 0.0f, 0.0f}, {0.0f, 1.4f, 0.0f}, {0.0f, 0.0f, 0.6f}}
    };
    std::array<Effect::FrameActorModel, 1> frame{{{&fakeActor, 101, modelTris, modelCubes}}};
    const std::array<float, 3> eye{0.0f, 64.0f, 0.0f};
    effect.cacheFrameModels(10, frame, eye, simpleProj(), epoch + 50ms);
    assert(!effect.shouldSuppress(&fakeActor, 101, epoch + 60ms));

    effect.receiveActorEvent(10, actorEventPacketBody(101, DeathDissolve::deathAnimationEvent), epoch + 100ms);
    assert(bursts(effect.status(true)) == 1);
    assert(effect.shouldSuppress(&fakeActor, 101, epoch + 150ms));
    const std::vector<Effect::AtlasCapture> captures = effect.drainAtlasCaptures();
    assert(captures.size() == 1);
    assert(captures[0].uvRect[2] > captures[0].uvRect[0] && captures[0].uvRect[3] > captures[0].uvRect[1]);

    // Phase 1 (hold 0..320ms): renders the intact frozen normal model triangles (2 tris = 6 verts) with atlas texture!
    std::vector<render::DissolveVertex> verts;
    effect.appendMeshes(10, eye, epoch + 150ms, verts);
    assert(verts.size() == 6);
    assert(verts[0].useAtlas == 1.0f && verts[0].tint[3] == 1.0f);

    // Phase 2 (after 320ms): shatters into many 3D cubes drifting upward into the air!
    verts.clear();
    effect.appendMeshes(10, eye, epoch + 700ms, verts);
    assert(verts.size() >= 36 * 20); // dozens of 3D cubes (36 verts per cube)
    assert(verts[0].useAtlas == 1.0f);
    float maxY = -1e9f;
    for (const render::DissolveVertex& v : verts) maxY = std::max(maxY, v.position[1]);
    assert(maxY > 1.4f); // cubes floated upward above original model top!

    // Duplicate ActorEventPacket within dedupe window must not double-burst.
    effect.receiveActorEvent(10, actorEventPacketBody(101, DeathDissolve::deathAnimationEvent), epoch + 200ms);
    assert(bursts(effect.status(true)) == 1);

    // 2. Health transition fallback triggers 3D block shatter even without cached model.
    std::vector<Actor> alive{actor(2, 10, 2.0, 102)};
    effect.observe(10, alive, epoch + 220ms);
    std::vector<Actor> dead{actor(2, 0, 2.0, 102)};
    effect.observe(10, dead, epoch + 260ms);
    assert(bursts(effect.status(true)) == 2);

    // Hurt event (2) ignored; style configure works.
    effect.receiveActorEvent(10, actorEventPacketBody(103, 2), epoch + 270ms);
    assert(bursts(effect.status(true)) == 2);

    Json styleReq = parse(R"({"color":"#123456","glowPercent":50})");
    const Json styled = effect.configure(true, *styleReq);
    assert(stringField(styled.get(), "color") == "#123456");
    assert(integerField(styled.get(), "glowPercent") == 50);
    assert(effect.glowScale() == 0.5f);

    // Lifetime expiry (1850ms) and world fencing.
    verts.clear();
    effect.appendMeshes(10, eye, epoch + 2200ms, verts);
    assert(verts.empty());
    verts.clear();
    effect.appendMeshes(11, eye, epoch + 150ms, verts);
    assert(verts.empty());

    // 3. Pending ActorEventPacket arriving before observe triggers on observe.
    Effect pendingTest;
    pendingTest.setEnabled(true, true);
    pendingTest.receiveActorEvent(15, actorEventPacketBody(505, DeathDissolve::deathAnimationEvent), epoch + 50ms);
    assert(bursts(pendingTest.status(true)) == 0);
    pendingTest.observe(15, one(actor(5, 20, 4.0, 505)), epoch + 100ms);
    assert(bursts(pendingTest.status(true)) == 1);

    // 4. Actor disappears before health=0 check (non-packet path).
    Effect disappear;
    disappear.setEnabled(true, true);
    disappear.observe(20, one(actor(8, 5)), epoch);
    disappear.observe(20, {}, epoch + 100ms);
    disappear.observe(20, one(actor(8, 0)), epoch + 200ms);
    assert(bursts(disappear.status(true)) == 0);

    // 5. Bounded bursts cap & cleanup.
    Effect bounded;
    bounded.setEnabled(true, true);
    std::vector<Actor> crowd;
    std::vector<Actor> fallen;
    crowd.reserve(130);
    fallen.reserve(130);
    for (size_t index = 0; index < 130; ++index) {
        crowd.push_back(actor(1000 + index, 5, double(index), 2000 + index));
        fallen.push_back(actor(1000 + index, 0, double(index), 2000 + index));
    }
    bounded.observe(30, crowd, epoch);
    bounded.observe(30, fallen, epoch + 100ms);
    assert(bursts(bounded.status(true)) == 128);

    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(bounded.setEnabled(true, false).get(), "enabled")));
    verts.clear();
    bounded.appendMeshes(30, eye, epoch + 100ms, verts);
    assert(verts.empty());
    bounded.setEnabled(true, true);
    bounded.observe(30, crowd, epoch + 200ms);
    bounded.observe(30, fallen, epoch + 300ms);
    bounded.leave();
    assert(bursts(bounded.status(true)) == 0);

    const Error failure("death_dissolve", "broken");
    bounded.failed(failure);
    const Json failed = bounded.status(false);
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(failed.get(), "enabled")));
    assert(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(failed.get(), "ready")));
    assert(std::string(cJSON_GetObjectItemCaseSensitive(failed.get(), "reason")->valuestring) == "broken");

    std::cout << "PASS death dissolve frozen-model hold, 3D textured voxel block shatter, suppression, dedupe, bounded bursts and cleanup checks\n";
}
