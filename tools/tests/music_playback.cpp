#include "services/MusicPlayback.h"
#include "core/Json.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace infinite;

namespace {
using Playback = MusicPlayback;
constexpr Playback::Scope scope{10, 20, 30};

std::vector<Playback::Point> points(std::initializer_list<std::pair<uint64_t, const char*>> source) {
    std::vector<Playback::Point> result;
    result.reserve(source.size());
    for (const auto& [tick, command] : source) result.push_back({tick, command});
    return result;
}

struct Recorder {
    std::vector<size_t> batches;
    std::vector<std::string> commands;
    std::vector<std::string> transmittedUuids;
    std::vector<std::string> attemptedUuids;
    bool accepted = true;

    bool call(std::span<const std::string> batch, std::string_view uuid,
        const std::function<bool(size_t, const std::function<void()>&)>& submit) {
        attemptedUuids.emplace_back(uuid);
        if (!accepted) return false;
        return submit(batch.size(), [&] {
            batches.push_back(batch.size());
            commands.insert(commands.end(), batch.begin(), batch.end());
            transmittedUuids.emplace_back(uuid);
        });
    }
    operator Playback::Send() {
        return [this](std::span<const std::string> batch, std::string_view uuid,
            const std::function<bool(size_t, const std::function<void()>&)>& submit) {
            return call(batch, uuid, submit);
        };
    }
};

void rejectStart(Playback& playback, const char* code) {
    bool rejected = false;
    try {
        playback.start(scope, 0, points({{0, "duplicate"}}), 1);
    } catch (const Error& error) {
        rejected = error.code == code;
    }
    assert(rejected);
}
}

int main() {
    Playback timed;
    assert(timed.status().state == Playback::State::Idle && !timed.busy());
    const uint64_t first = timed.start(scope, 100,
        points({{0, "zero-a"}, {0, "zero-b"}, {1, "one"}}), 2);
    assert(first == 1 && timed.status().total == 3 && timed.status().durationTicks == 2);
    rejectStart(timed, "music_busy");
    timed.advance(scope, true, 100, {});
    assert(timed.busy() && timed.status().submitted == 0);

    Recorder recorder;
    timed.advance(scope, true, 100, recorder);
    assert(recorder.batches == std::vector<size_t>{2});
    assert(recorder.commands == (std::vector<std::string>{"zero-a", "zero-b"}));
    assert(recorder.transmittedUuids == (std::vector<std::string>{"infinitecz_music_1_0"}));
    assert(timed.status().submitted == 2 && timed.status().elapsedTicks == 0);
    timed.advance(scope, true, 100, recorder);
    assert(recorder.batches == std::vector<size_t>{2} && timed.status().submitted == 2);

    timed.advance(scope, true, 101, recorder);
    assert(recorder.batches == (std::vector<size_t>{2, 1}));
    assert(recorder.commands.back() == "one");
    assert(timed.status().submitted == 3 && timed.status().elapsedTicks == 1 && timed.busy());
    timed.advance(scope, true, 102, recorder);
    assert(timed.status().state == Playback::State::Finished && timed.status().submitted == 3);
    assert(timed.status().elapsedTicks == 2 && !timed.busy());

    Playback batched;
    std::vector<Playback::Point> crowded;
    for (size_t index = 0; index < 130; ++index) crowded.push_back({0, "note-" + std::to_string(index)});
    batched.start(scope, 500, std::move(crowded), 1);
    Recorder large;
    batched.advance(scope, true, 500, large);
    batched.advance(scope, true, 500, large);
    assert(large.batches == (std::vector<size_t>{128, 2}));
    assert(large.commands.front() == "note-0" && large.commands[127] == "note-127");
    assert(large.commands[128] == "note-128" && large.commands[129] == "note-129");
    assert(batched.status().submitted == 130 && batched.busy());
    batched.advance(scope, true, 501, large);
    assert(batched.status().state == Playback::State::Finished);

    Playback retry;
    retry.start(scope, 1000, points({{0, "retry-a"}, {1, "retry-b"}}), 2);
    Recorder failing;
    failing.accepted = false;
    retry.advance(scope, true, 1000, failing);
    assert(retry.status().submitted == 0 && failing.attemptedUuids.size() == 1);
    assert(failing.transmittedUuids.empty());
    failing.accepted = true;
    retry.advance(scope, true, 1000, failing);
    assert(failing.attemptedUuids.size() == 2);
    assert(failing.attemptedUuids[0] == failing.attemptedUuids[1]);
    assert(failing.transmittedUuids == (std::vector<std::string>{"infinitecz_music_1_0"}));
    assert(retry.status().submitted == 1);
    retry.advance(scope, true, 1001, failing);
    assert(failing.commands == (std::vector<std::string>{"retry-a", "retry-b"}));
    assert(failing.transmittedUuids.back() == "infinitecz_music_1_1");

    Playback reentrant;
    reentrant.start(scope, 0, points({{0, "cancel"}}), 0);
    reentrant.advance(scope, true, 0, [&](std::span<const std::string>, std::string_view,
        const std::function<bool(size_t, const std::function<void()>&)>& submit) {
        reentrant.cancel();
        bool transmitted = false;
        const bool armed = submit(1, [&] { transmitted = true; });
        assert(!armed && !transmitted);
        return armed;
    });
    assert(reentrant.status().state == Playback::State::Cancelled && !reentrant.busy());
    assert(reentrant.status().submitted == 0);

    const std::vector<Playback::Scope> changed{
        {11, scope.connection, scope.authorization},
        {scope.world, 21, scope.authorization},
        {scope.world, scope.connection, 31}};
    for (const Playback::Scope& current : changed) {
        Playback playback;
        playback.start(scope, 0, points({{0, "scope"}}), 1);
        Recorder untouched;
        playback.advance(current, true, 0, untouched);
        assert(playback.status().state == Playback::State::Cancelled);
        assert(playback.status().error == "music_context_changed");
        assert(untouched.attemptedUuids.empty());
    }
    Playback stopped;
    stopped.start(scope, 0, points({{0, "pause"}}), 1);
    stopped.advance(scope, false, 0, recorder);
    assert(stopped.status().state == Playback::State::Cancelled);

    Playback rollback;
    rollback.start(scope, 100, points({{2, "future"}}), 3);
    Recorder clock;
    rollback.advance(scope, true, 100, clock);
    rollback.advance(scope, true, 99, clock);
    rollback.advance(scope, true, 101, clock);
    assert(clock.attemptedUuids.empty() && rollback.status().submitted == 0);
    rollback.advance(scope, true, 102, clock);
    assert(clock.commands == (std::vector<std::string>{"future"}));

    Playback zero;
    zero.start(scope, 0, points({{0, "instant"}}), 0);
    Recorder instant;
    zero.advance(scope, true, 0, instant);
    assert(zero.status().state == Playback::State::Finished && zero.status().submitted == 1);

    Playback resettable;
    resettable.start(scope, 0, points({{0, "reset"}}), 1);
    resettable.reset();
    assert(resettable.status().state == Playback::State::Idle && resettable.status().total == 0);
    const uint64_t next = resettable.start(scope, 0, points({{0, "next"}}), 1);
    assert(next > first);

    std::cout << "PASS command music timing, batching, retry, cancellation, scope fencing and reset checks\n";
}
