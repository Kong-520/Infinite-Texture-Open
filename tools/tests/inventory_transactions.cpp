#include "services/InventoryTransactions.h"

#include <cassert>
#include <cstdio>
#include <thread>

using namespace std::chrono_literals;
using Transactions = infinite::InventoryTransactions;
using Owner = Transactions::Owner;
using State = Transactions::State;
using Admission = Transactions::Admission;
using Outcome = Transactions::ServerOutcome;
using Kind = Transactions::Transfer::Kind;
using Receipt = Transactions::Receipt;

namespace {
constexpr Transactions::Time now{};
constexpr Transactions::Session first{3, 8};
constexpr Transactions::Session otherWorld{4, 8};
constexpr Transactions::Session otherConnection{4, 9};
constexpr Transactions::Position backpack{Transactions::Position::playerInventory, 10};
constexpr Transactions::Position hotbar{Transactions::Position::playerInventory, 2};
constexpr Transactions::Position chest{48, 2};
constexpr Transactions::Transfer refill{Kind::Refill, {backpack, 123, 32}, {hotbar, 0, 0}, 32};
constexpr Transactions::Transfer move{Kind::Move, {chest, 42, 20}, {backpack, 123, 32}, 8};
constexpr Transactions::Transfer swap{Kind::Swap, {chest, 42, 20}, {backpack, 123, 32}, 0};
constexpr Transactions::SlotPair refilled{{backpack, 0, 0}, {hotbar, 155, 32}};
constexpr Transactions::SlotPair moved{{chest, 42, 12}, {backpack, 123, 40}};
constexpr Transactions::SlotPair swapped{{chest, 123, 32}, {backpack, 42, 20}};
constexpr Receipt fillReceipt{-3};
constexpr Receipt moveReceipt{-5};

Transactions::Ticket enqueue(Transactions& transactions, Owner owner, const Transactions::Operation& operation,
    Transactions::Session session = first) {
    const Transactions::EnqueueResult result = transactions.enqueue(session, owner, operation);
    assert(result.admission == Admission::Queued);
    assert(result.ticket);
    return *result.ticket;
}

Transactions::Result take(Transactions& transactions, Transactions::Ticket ticket, State expected) {
    const std::optional<Transactions::Result> result = transactions.takeResult(ticket);
    assert(result && result->state == expected);
    assert(!transactions.state(ticket));
    return *result;
}

void noDispatch(const Transactions::Operation&, const Transactions::Submission&) {
    assert(false);
}

void fifoAndReceipts() {
    Transactions transactions;
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Unavailable);
    transactions.observeSession(first);
    const Transactions::Ticket a = enqueue(transactions, Owner::HotbarRefill, refill);
    const Transactions::Ticket b = enqueue(transactions, Owner::PlayerActions, move);
    const Transactions::Ticket c = enqueue(transactions, Owner::Building, Transactions::Select{hotbar.slot});
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Busy);
    transactions.tick(now, [&](const Transactions::Operation& operation, const Transactions::Submission& submission) {
        assert(std::get<Transactions::Transfer>(operation).kind == Kind::Refill);
        assert(transactions.state(a) == State::Preparing);
        assert(submission.arm(fillReceipt, now));
        assert(!submission.arm(fillReceipt, now));
        assert(!transactions.takeResult(a));
    });
    const std::optional<Transactions::PendingStackRequest> pending = transactions.pendingStackRequest(first);
    assert(pending && pending->receipt == fillReceipt && pending->slots.source == refill.source &&
        pending->slots.destination == refill.destination);
    assert(!transactions.pendingStackRequest(otherWorld));
    assert(!transactions.pendingStackRequest(otherConnection));
    transactions.acknowledge({otherWorld, fillReceipt, Outcome::Accepted, refilled}, now);
    transactions.acknowledge({otherConnection, fillReceipt, Outcome::Accepted, refilled}, now);
    transactions.acknowledge({first, moveReceipt, Outcome::Accepted, moved}, now);
    transactions.reconcile(a, refilled, now);
    assert(!transactions.pendingReadback());
    transactions.tick(now, noDispatch);
    assert(transactions.state(a) == State::WaitingForAck);
    assert(transactions.state(b) == State::Queued);

    std::thread ingress([&] { transactions.acknowledge({first, fillReceipt, Outcome::Accepted, refilled}, now + 1s); });
    ingress.join();
    assert(transactions.state(a) == State::WaitingForReadback);
    assert(!transactions.pendingStackRequest(first));
    assert(!transactions.takeResult(a));
    const std::optional<Transactions::Readback> readback = transactions.pendingReadback();
    assert(readback && readback->ticket == a && std::get<Transactions::SlotPair>(readback->expected) == refilled);
    transactions.reconcile(b, refilled, now + 1s);
    transactions.reconcile(a, moved, now + 1s);
    transactions.acknowledge({first, fillReceipt, Outcome::Rejected, std::nullopt}, now + 1s);
    transactions.tick(now + 1s, noDispatch);
    transactions.reconcile(a, refilled, now + 1s);
    assert(transactions.state(a) == State::Confirmed);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Busy);
    transactions.tick(now + 1s, [&](const Transactions::Operation& operation, const Transactions::Submission& submission) {
        assert(std::get<Transactions::Transfer>(operation).quantity == 8);
        assert(!submission.arm(fillReceipt, now + 1s));
        assert(submission.arm(moveReceipt, now + 1s));
        transactions.acknowledge({first, fillReceipt, Outcome::Accepted, refilled}, now + 1s);
        assert(transactions.state(b) == State::WaitingForAck);
        transactions.acknowledge({first, moveReceipt, Outcome::Accepted, moved}, now + 1s);
        transactions.reconcile(b, moved, now + 1s);
        transactions.tick(now + 1s, noDispatch);
    });
    const Transactions::Result fillResult = take(transactions, a, State::Confirmed);
    assert(std::get<Transactions::SlotPair>(*fillResult.evidence).destination.stackId == 155);
    const Transactions::Result moveResult = take(transactions, b, State::Confirmed);
    assert(std::get<Transactions::SlotPair>(*moveResult.evidence).source.count == 12);
    transactions.cancel(c);
    take(transactions, c, State::Cancelled);
}

void cancellation() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket a = enqueue(transactions, Owner::HotbarRefill, refill);
    transactions.cancel(a);
    take(transactions, a, State::Cancelled);

    const Transactions::Ticket b = enqueue(transactions, Owner::HotbarRefill, refill);
    transactions.cancel(a);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        transactions.cancel(b);
        assert(!submission.arm(fillReceipt, now));
    });
    take(transactions, b, State::Cancelled);

    const Transactions::Ticket c = enqueue(transactions, Owner::HotbarRefill, refill);
    transactions.tick(now, [](const Transactions::Operation&, const Transactions::Submission&) {});
    take(transactions, c, State::NotSubmitted);

    const Transactions::Ticket d = enqueue(transactions, Owner::HotbarRefill, refill);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now));
        transactions.cancel(d);
    });
    transactions.tick(now, noDispatch);
    assert(transactions.state(d) == State::WaitingForAck);
    transactions.acknowledge({first, fillReceipt, Outcome::Accepted, refilled}, now);
    transactions.reconcile(d, refilled, now);
    take(transactions, d, State::Confirmed);
}

void timeoutAndRescope() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket a = enqueue(transactions, Owner::HotbarRefill, refill);
    const Transactions::Ticket b = enqueue(transactions, Owner::Script, move);
    transactions.tick(now, [](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now));
    });
    transactions.tick(now + 7s, noDispatch);
    assert(transactions.state(a) == State::WaitingForAck);
    transactions.tick(now + 8s, noDispatch);
    take(transactions, a, State::Ambiguous);
    take(transactions, b, State::Fenced);
    transactions.acknowledge({first, fillReceipt, Outcome::Accepted, refilled}, now + 9s);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Fenced);

    transactions.observationLost(first);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Unavailable);
    transactions.observeSession(first);
    assert(transactions.enqueue(first, Owner::Script, move).admission == Admission::Fenced);

    transactions.observeSession(otherWorld);
    assert(transactions.enqueue(otherWorld, Owner::HotbarRefill, refill).admission == Admission::Fenced);
    assert(transactions.stackFences().contains(refill.source.stackId));
    Transactions::Transfer refreshedRefill = refill;
    refreshedRefill.source.stackId = 160;
    const Transactions::Ticket c = enqueue(transactions, Owner::HotbarRefill, refreshedRefill, otherWorld);
    transactions.tick(now + 10s, [](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(!submission.arm(fillReceipt, now + 10s));
        assert(submission.arm(moveReceipt, now + 10s));
    });
    Transactions::Transfer refreshedMove = move;
    refreshedMove.destination.stackId = 161;
    const Transactions::Ticket d = enqueue(transactions, Owner::Script, refreshedMove, otherWorld);
    transactions.observationLost(first);
    assert(transactions.state(c) == State::WaitingForAck);
    transactions.observeSession(otherConnection);
    assert(transactions.stackFences().empty());
    take(transactions, c, State::Ambiguous);
    take(transactions, d, State::Cancelled);

    const Transactions::Ticket e = enqueue(transactions, Owner::HotbarRefill, refill, otherConnection);
    transactions.tick(now + 11s, [](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now + 11s));
    });
    transactions.acknowledge({otherConnection, fillReceipt, Outcome::Accepted, refilled}, now + 19s);
    take(transactions, e, State::Ambiguous);
}

void serverOutcomes() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket a = enqueue(transactions, Owner::Script, swap);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(moveReceipt, now));
        transactions.acknowledge({first, moveReceipt, Outcome::Accepted, swapped}, now);
    });
    transactions.reconcile(a, swapped, now);
    take(transactions, a, State::Confirmed);

    const Transactions::Ticket b = enqueue(transactions, Owner::HotbarRefill, refill);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now));
        transactions.acknowledge({first, fillReceipt, Outcome::Rejected, std::nullopt}, now);
    });
    take(transactions, b, State::Rejected);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Fenced);

    const Transactions::Ticket c = enqueue(transactions, Owner::PlayerActions, Transactions::Select{hotbar.slot});
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.beginSelection(now));
        transactions.interruptSelection(c);
    });
    take(transactions, c, State::Ambiguous);
    assert(transactions.enqueue(first, Owner::PlayerActions, Transactions::Select{hotbar.slot}).admission == Admission::Fenced);
}

void wrongEvidenceAndReadbackTimeout() {
    Transactions transactions;
    transactions.observeSession(first);
    constexpr Transactions::Position reopenedChest{49, chest.slot};
    constexpr Transactions::SlotPair wrongContainer{{reopenedChest, 42, 12}, {backpack, 123, 40}};
    constexpr Transactions::Transfer intoUncertainStack{Kind::Move, {chest, 124, 20}, {backpack, 123, 32}, 8};
    constexpr Transactions::Transfer otherRefill{Kind::Refill, {backpack, 160, 32}, {hotbar, 0, 0}, 32};
    constexpr Transactions::Transfer fromAckStack{Kind::Move, {hotbar, 155, 32}, {chest, 0, 0}, 32};
    assert(transactions.enqueue(first, Owner::PlayerActions, Transactions::Select{9}).admission == Admission::Invalid);
    const Transactions::Ticket a = enqueue(transactions, Owner::Script, move);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(moveReceipt, now));
        transactions.acknowledge({first, moveReceipt, Outcome::Accepted, wrongContainer}, now);
    });
    take(transactions, a, State::Ambiguous);
    assert(transactions.enqueue(first, Owner::Script, intoUncertainStack).admission == Admission::Fenced);

    const Transactions::Ticket b = enqueue(transactions, Owner::PlayerActions, Transactions::Select{hotbar.slot});
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.beginSelection(now));
    });
    transactions.reconcile(b, Transactions::Select{hotbar.slot}, now + 8s);
    take(transactions, b, State::Ambiguous);

    transactions.observeSession(otherWorld);
    const Transactions::Ticket c = enqueue(transactions, Owner::HotbarRefill, otherRefill, otherWorld);
    transactions.tick(now + 9s, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now + 9s));
        transactions.acknowledge({otherWorld, fillReceipt, Outcome::Accepted, refilled}, now + 9s);
    });
    transactions.tick(now + 17s, noDispatch);
    take(transactions, c, State::Ambiguous);
    assert(transactions.enqueue(otherWorld, Owner::Script, fromAckStack).admission == Admission::Fenced);
}

void observationGap() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket a = enqueue(transactions, Owner::PlayerActions, Transactions::Select{hotbar.slot});
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.beginSelection(now));
    });
    transactions.reconcile(a, Transactions::Select{hotbar.slot}, now);
    take(transactions, a, State::Confirmed);
    const Transactions::Ticket b = enqueue(transactions, Owner::HotbarRefill, refill);
    const Transactions::Ticket c = enqueue(transactions, Owner::Script, move);
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(fillReceipt, now));
        transactions.observationLost(first);
    });
    take(transactions, b, State::Ambiguous);
    take(transactions, c, State::Cancelled);
    transactions.observeSession(first);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Fenced);
}

void explicitRefusal() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket ticket = enqueue(transactions, Owner::Script, move);
    transactions.tick(now, [](const Transactions::Operation&, const Transactions::Submission& submission) {
        submission.refuse("source_changed");
    });
    const std::optional<Transactions::Result> result = transactions.takeResult(ticket);
    assert(result && result->state == State::NotSubmitted && result->error == "source_changed");
    const Transactions::Ticket sent = enqueue(transactions, Owner::Script, move);
    transactions.tick(now, [](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.arm(moveReceipt, now));
        submission.refuse("inventory_allocation");
    });
    assert(transactions.state(sent) == State::WaitingForAck);
    transactions.tick(now + 8s, noDispatch);
    const std::optional<Transactions::Result> uncertain = transactions.takeResult(sent);
    assert(uncertain && uncertain->state == State::Ambiguous && uncertain->error.empty());
}

void distinctSelectionAndTransferDispatch() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::Ticket select = enqueue(transactions, Owner::Script, Transactions::Select{2, 42});
    const Transactions::Ticket transfer = enqueue(transactions, Owner::HotbarRefill, refill);
    assert(!transactions.hasWork(first, Transactions::DispatchKind::Transfer));
    assert(transactions.hasWork(first, Transactions::DispatchKind::Selection));
    transactions.tick(now, noDispatch, Transactions::DispatchKind::Transfer);
    assert(transactions.state(select) == State::Queued);
    transactions.tick(now, [&](const Transactions::Operation& operation, const Transactions::Submission& submission) {
        assert(std::get<Transactions::Select>(operation).userSequence == 42);
        assert(submission.beginSelection(now));
        assert(!submission.beginSelection(now));
        assert(transactions.state(select) == State::WaitingForReadback);
        assert(!transactions.pendingStackRequest(first));
    }, Transactions::DispatchKind::Selection);
    transactions.tick(now, noDispatch, Transactions::DispatchKind::Transfer);
    transactions.reconcile(select, Transactions::Select{2, 41}, now);
    assert(transactions.state(select) == State::WaitingForReadback);
    transactions.reconcile(select, Transactions::Select{2, 42}, now);
    take(transactions, select, State::Confirmed);
    assert(transactions.hasWork(first, Transactions::DispatchKind::Transfer));
    transactions.tick(now, noDispatch, Transactions::DispatchKind::Selection);
    transactions.cancel(transfer);
    take(transactions, transfer, State::Cancelled);
}

void queueAndSelectionDeadlines() {
    Transactions transactions;
    transactions.observeSession(first);
    const Transactions::EnqueueResult queued = transactions.enqueue(first, Owner::Script, Transactions::Select{2}, now + 2s);
    transactions.tick(now + 1999ms, {});
    assert(transactions.state(*queued.ticket) == State::Queued);
    transactions.tick(now + 2s, {});
    const Transactions::Result expired = take(transactions, *queued.ticket, State::NotSubmitted);
    assert(expired.error == "game_tick_timeout");
    const Transactions::Ticket selected = enqueue(transactions, Owner::Script, Transactions::Select{2});
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submission) {
        assert(submission.beginSelection(now));
    });
    transactions.tick(now + 749ms, {});
    assert(transactions.state(selected) == State::WaitingForReadback);
    transactions.tick(now + 750ms, {});
    take(transactions, selected, State::Ambiguous);
    assert(transactions.enqueue(first, Owner::Script, Transactions::Select{2}).admission == Admission::Fenced);
    transactions.selectionObserved(selected, Transactions::Select{4});
    assert(transactions.enqueue(first, Owner::Script, Transactions::Select{2}).admission == Admission::Queued);
}

void workflowLease() {
    Transactions transactions;
    transactions.observeSession(first);
    assert(transactions.acquire(first, Owner::AutoTool));
    assert(transactions.hasWork(first));
    assert(!transactions.hasWork(first, Transactions::DispatchKind::Transfer));
    assert(!transactions.acquire(first, Owner::AutoBreed));
    assert(transactions.enqueue(first, Owner::Script, refill).admission == Admission::Busy);
    assert(transactions.acquire(first, Owner::AutoTool));
    const Transactions::Ticket selected = enqueue(transactions, Owner::AutoTool, Transactions::Select{2});
    transactions.tick(now, [&](const Transactions::Operation&, const Transactions::Submission& submit) {
        assert(submit.beginSelection(now));
    });
    transactions.reconcile(selected, Transactions::Select{2}, now);
    take(transactions, selected, State::Confirmed);
    assert(transactions.enqueue(first, Owner::HotbarRefill, refill).admission == Admission::Busy);
    transactions.release(Owner::AutoBreed);
    assert(!transactions.acquire(first, Owner::AutoBreed));
    transactions.release(Owner::AutoTool);
    assert(transactions.acquire(first, Owner::AutoBreed));
    transactions.observationLost(first);
    transactions.observeSession(first);
    assert(!transactions.acquire(first, Owner::AutoTool));
    transactions.release(Owner::AutoBreed);
    assert(transactions.acquire(first, Owner::AutoTool));
    transactions.observeSession(otherWorld);
    assert(transactions.acquire(otherWorld, Owner::AutoBreed));
}
}

int main() {
    fifoAndReceipts();
    cancellation();
    timeoutAndRescope();
    serverOutcomes();
    wrongEvidenceAndReadbackTimeout();
    observationGap();
    explicitRefusal();
    distinctSelectionAndTransferDispatch();
    queueAndSelectionDeadlines();
    workflowLease();
    std::puts("inventory transactions fixture passed");
}
