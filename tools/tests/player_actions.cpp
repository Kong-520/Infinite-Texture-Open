#include "services/PlayerActions.h"

#include <cassert>
#include <iostream>
#include <tuple>
#include <vector>

using infinite::PlayerActions;
using State = PlayerActions::State;
using Kind = PlayerActions::Kind;
using Phase = PlayerActions::Phase;
using Request = PlayerActions::Request;
using Result = PlayerActions::Result;

int main() {
    constexpr uint64_t world = 42;
    PlayerActions actions;
    std::vector<std::tuple<Kind, Phase, unsigned>> calls;
    const PlayerActions::Dispatch dispatch = [&](const Request& request, Phase phase, unsigned frames) -> Result {
        calls.emplace_back(request.kind, phase, frames);
        if (phase == Phase::Cleanup) return {State::Cancelled};
        if (request.kind == Kind::Use) return {State::Submitted};
        if (phase == Phase::After && frames + 1 == request.frames) return {State::Observed};
        return {State::Active};
    };

    const PlayerActions::Handle invalid = actions.submit(Request{.world = world, .kind = Kind::Look, .angles = {91.0f, 0.0f}});
    assert(invalid->status().state == State::Rejected);
    Request placement{world, Kind::Place};
    placement.targeting = PlayerActions::Targeting::ExplicitBlock;
    assert(actions.submit(placement)->status().state == State::Rejected);
    placement.block = PlayerActions::Block{1, 63, 2, 1};
    assert(actions.submit(placement)->status().state == State::Rejected);
    placement.held = Request::HeldStack{2, 123};
    placement.click[1] = 1.1f;
    assert(actions.submit(placement)->status().state == State::Rejected);
    const Request movement{.world = world, .kind = Kind::Move, .frames = 2, .forward = 1.0f};
    const PlayerActions::Handle request = actions.submit(movement);
    assert(request->status().state == State::Queued);
    assert(actions.submit(movement)->status().state == State::Rejected);
    actions.update(Phase::After, world, true, dispatch);
    assert(calls.empty());
    actions.update(Phase::Before, world, true, dispatch);
    assert(request->status().state == State::Active);
    actions.update(Phase::After, world, true, dispatch);
    actions.update(Phase::Before, world, true, dispatch);
    actions.update(Phase::After, world, true, dispatch);
    assert(request->status().state == State::Observed);
    assert((calls == std::vector<std::tuple<Kind, Phase, unsigned>>{
        {Kind::Move, Phase::Before, 0}, {Kind::Move, Phase::After, 0},
        {Kind::Move, Phase::Before, 1}, {Kind::Move, Phase::After, 1}}));

    calls.clear();
    const PlayerActions::Handle queued = actions.submit(movement);
    queued->cancel();
    actions.update(Phase::Before, world, true, dispatch);
    assert(queued->status().state == State::Cancelled && calls.empty());

    const PlayerActions::Handle running = actions.submit(movement);
    actions.update(Phase::Before, world, true, dispatch);
    actions.cancelAll();
    actions.update(Phase::After, world, true, dispatch);
    assert(running->status().state == State::Cancelled);
    assert((calls.back() == std::tuple{Kind::Move, Phase::Cleanup, 0U}));

    calls.clear();
    const PlayerActions::Handle switching = actions.submit(movement);
    actions.update(Phase::Before, world, true, dispatch);
    actions.update(Phase::After, world + 1, true, dispatch);
    assert(switching->status().state == State::Uncertain && calls.size() == 1);

    const PlayerActions::Handle paused = actions.submit(movement);
    actions.update(Phase::Before, world, false, dispatch);
    assert(paused->status().state == State::Cancelled && calls.size() == 1);

    const PlayerActions::Handle use = actions.submit(Request{.world = world, .kind = Kind::Use});
    actions.update(Phase::Before, world, true, dispatch);
    actions.update(Phase::After, world, true, dispatch);
    actions.update(Phase::Before, world, true, dispatch);
    assert(use->status().state == State::Submitted && calls.size() == 2);
    std::cout << "PlayerActions lifecycle checks passed\n";
}
