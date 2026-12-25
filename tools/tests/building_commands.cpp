#include "services/BuildingCommands.h"
#include "core/Json.h"
#include <cassert>
#include <iostream>

using namespace infinite;
using namespace std::chrono_literals;
namespace {
using Commands = BuildingCommands;
using State = Commands::State;
constexpr Commands::Scope scope{10, 20, 30};
Commands::Time now{};
std::string uuid;
unsigned sends = 0;
size_t sentCommands = 0;

bool send(std::span<const std::string> commands, std::string_view id,
    const std::function<bool(size_t)>& arm) {
    assert(!commands.empty());
    if (!arm(commands.size())) return false;
    uuid = id;
    ++sends;
    sentCommands += commands.size();
    return true;
}

uint64_t start(Commands& commands, Commands::Scope context, std::vector<std::string> plan,
    uint32_t rate = 20) {
    return commands.start(context, std::move(plan), rate, now);
}

net::BuildingReply reply(bool success = true) {
    return {net::BuildingReply::Kind::Executed, uuid, success, ""};
}

void rejects(Commands& commands, Commands::Scope context, const char* expected) {
    bool rejected = false;
    try {
        start(commands, context, {"first"});
    } catch (const Error& error) {
        assert(error.code == expected);
        rejected = true;
    }
    assert(rejected);
}
}

int main() {
    Commands batched;
    std::vector<std::string> largePlan(600, "setblock 1 2 3 stone");
    batched.start(scope, std::move(largePlan), 200000, now);
    std::vector<size_t> batchSizes;
    std::string batchUuid;
    const Commands::Send batchSend = [&](std::span<const std::string> batch, std::string_view id,
        const std::function<bool(size_t)>& arm) {
        assert(arm(batch.size()));
        batchSizes.push_back(batch.size());
        batchUuid = id;
        return true;
    };
    batched.advance(scope, true, now + 1s, batchSend);
    assert(batchSizes == std::vector<size_t>{512});
    batched.receive(scope, {net::BuildingReply::Kind::Executed, batchUuid, true, ""});
    assert(batched.status().confirmed == 512 && batched.status().state == State::Running);
    batched.advance(scope, true, now + 1s, batchSend);
    assert(batchSizes.size() == 1);
    batched.advance(scope, true, now + 2s, batchSend);
    assert(batchSizes == (std::vector<size_t>{512, 88}));
    batched.receive(scope, {net::BuildingReply::Kind::Executed, batchUuid, true, ""});
    assert(batched.status().state == State::Complete && batched.status().confirmed == 600);

    Commands commands;
    assert(commands.status().state == State::Idle && !commands.busy());
    const uint64_t first = start(commands, scope, {"first", "second"});
    assert(commands.status().blocksPerSecond == 20);
    rejects(commands, scope, "building_busy");
    commands.advance(scope, true, now, {});
    assert(commands.status().state == State::Running && sends == 0);
    commands.advance(scope, true, now, [](std::span<const std::string>, std::string_view,
        const std::function<bool(size_t)>&) { return false; });
    assert(commands.status().state == State::Failed && commands.status().error == "building_not_submitted");
    const uint64_t retry = start(commands, scope, {"first", "second"});
    assert(retry > first);
    commands.advance(scope, true, now, send);
    assert(commands.status().state == State::Waiting && sends == 1);
    commands.advance(scope, true, now + 1s, send);
    assert(sends == 1);
    commands.receive({11, 20, 30}, reply());
    commands.receive({10, 21, 30}, reply());
    commands.receive({10, 20, 31}, reply());
    net::BuildingReply unrelated = reply();
    unrelated.uuid += 'x';
    commands.receive(scope, unrelated);
    unrelated = reply();
    unrelated.kind = net::BuildingReply::Kind::Output;
    commands.receive(scope, unrelated);
    assert(commands.status().confirmed == 0);
    commands.receive(scope, reply());
    commands.receive(scope, reply());
    assert(commands.status().confirmed == 1 && commands.status().state == State::Running);
    const std::string old = uuid;
    commands.advance(scope, true, now + 2s, send);
    assert(uuid != old && sends == 2);
    commands.receive(scope, {net::BuildingReply::Kind::Executed, old, true, ""});
    assert(commands.status().confirmed == 1);
    commands.receive(scope, reply());
    assert(commands.status().state == State::Complete && commands.status().confirmed == 2 && !commands.busy());

    const uint64_t second = start(commands, scope, {"first", "second"});
    assert(second > retry);
    commands.advance(scope, true, now, send);
    commands.cancel();
    assert(commands.busy() && commands.status().cancelling);
    commands.receive(scope, reply());
    assert(commands.status().state == State::Cancelled && commands.status().confirmed == 1);
    start(commands, scope, {"first"});
    commands.cancel();
    commands.advance(scope, true, now, send);
    assert(sends == 3 && commands.status().state == State::Cancelled);
    start(commands, scope, {"first"});
    commands.advance(scope, true, now, [&](std::span<const std::string> batch, std::string_view,
        const std::function<bool(size_t)>& arm) {
        commands.cancel();
        assert(!arm(batch.size()));
        return false;
    });
    assert(commands.status().state == State::Cancelled && sends == 3);
    start(commands, scope, {"first"});
    commands.advance(scope, true, now, send);
    commands.receive(scope, reply(false));
    assert(commands.status().state == State::Failed);
    start(commands, scope, {"first"});
    commands.advance(scope, true, now, send);
    commands.advance(scope, true, now + 15s, send);
    assert(commands.status().state == State::Uncertain && commands.status().error == "building_ack_timeout");
    const unsigned before = sends;
    commands.receive(scope, reply());
    commands.advance(scope, true, now + 30s, send);
    assert(sends == before && commands.status().confirmed == 0);
    rejects(commands, scope, "building_uncertain");
    rejects(commands, {11, scope.connection, 31}, "building_uncertain");
    const Commands::Scope next{11, 21, 31};
    start(commands, next, {"first"});
    commands.advance(next, true, now, send);
    commands.advance({}, false, now + 1s, send);
    assert(commands.status().state == State::Uncertain);
    rejects(commands, next, "building_uncertain");
    start(commands, scope, {"first"});
    commands.advance(next, true, now, send);
    assert(commands.status().state == State::Cancelled);
    start(commands, scope, {"first"});
    commands.advance(scope, false, now, send);
    assert(commands.status().state == State::Cancelled);
    start(commands, scope, {"first"});
    commands.advance(scope, true, now, send);
    commands.invalidReply(next);
    assert(commands.status().state == State::Waiting);
    commands.invalidReply(scope);
    assert(commands.status().state == State::Uncertain && commands.status().error == "building_rpc_wire");
    start(commands, next, {"first"});
    commands.advance(next, true, now, send);
    commands.receive(next, {net::BuildingReply::Kind::Unavailable, "", false, "denied"});
    assert(commands.status().state == State::Uncertain && commands.status().error == "denied");
    Commands resumable;
    resumable.start(scope, {"one", "two", "three"}, 200000, now);
    size_t resumableBatch = 0;
    const Commands::Send countSend = [&](std::span<const std::string> batch, std::string_view id,
        const std::function<bool(size_t)>& arm) {
        resumableBatch = batch.size();
        return arm(batch.size()) && !id.empty();
    };
    resumable.advance(scope, true, now, countSend);
    resumable.receive(scope, {net::BuildingReply::Kind::Executed, "infinitecz_build_1_0", true, ""});
    assert(resumable.status().confirmed == 1 && resumable.status().state == State::Running);
    resumable.cancel();
    assert(resumable.status().state == State::Cancelled && resumable.status().confirmed == 1);
    const uint64_t resumed = resumable.resume(scope, 200000, now + 1s);
    assert(resumable.status().state == State::Running && resumable.status().confirmed == 1 &&
        resumable.status().operation == resumed && !resumable.status().cancelling);
    resumable.advance(scope, true, now + 1s, countSend);
    resumable.receive(scope, {net::BuildingReply::Kind::Executed, "infinitecz_build_2_1", true, ""});
    assert(resumableBatch == 1 && resumable.status().confirmed == 2);
    resumable.cancel();
    const Commands::Scope replacement{11, 21, 31};
    resumable.resume(replacement, 200000, now + 2s);
    resumable.advance(replacement, true, now + 2s, countSend);
    resumable.receive(replacement, {net::BuildingReply::Kind::Executed, "infinitecz_build_3_2", true, ""});
    assert(resumable.status().state == State::Complete && resumable.status().confirmed == 3);
    bool rejected = false;
    try { resumable.resume(replacement, 200000, now + 3s); }
    catch (const Error& error) { rejected = error.code == "building_not_resumable"; }
    assert(rejected);
    resumable.clear();
    assert(resumable.status().state == State::Idle && resumable.status().total == 0);
    commands.clear();
    assert(commands.status().state == State::Idle);
    rejects(commands, next, "building_uncertain");

    std::cout << "PASS building command batching, confirmed resume cursor, cancellation, document fence and uncertain-send ownership\n";
}
