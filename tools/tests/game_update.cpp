#include "game/GameUpdate.h"
#include <dobby.h>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <thread>

using namespace infinite;
using namespace infinite::game;
using namespace std::chrono_literals;

namespace {
int checks = 0, hookCalls = 0, nativeCalls = 0, hookResult = 0;
bool publishTrampoline = true, enterDuringInstall = false, recurse = false;
std::function<void(void*)> replacement;
std::vector<int> order;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

template<class Call>
void rejects(Call call, const std::string& code) {
    try { call(); }
    catch (const Error& error) { check(error.code == code, "Error contract"); return; }
    throw std::runtime_error("Expected error " + code);
}

void nativeUpdate(void* game) {
    ++nativeCalls;
    order.push_back(2);
    if (recurse) { recurse = false; replacement(game); }
}

void lifecycle() {
    Signatures signatures({});
    HookManager hooks;
    GameUpdate update;
    rejects([&] { update.read([](void*) { return object(); }, 10ms); }, "game_update");
    update.observe([](void*) { order.push_back(1); }, [](void*) { order.push_back(3); });
    enterDuringInstall = true;
    update.install(signatures, hooks);
    check(order == std::vector<int>{2}, "Installation window only invokes original");
    order.clear();
    update.install(signatures, hooks);
    check(hookCalls == 1, "One update hook per target");
    recurse = true;
    replacement(nullptr);
    check(order == std::vector<int>({1, 2, 2, 3}), "Matched before and after with recursive original");
    auto status = update.status();
    check(stringField(status.get(), "updates") == "1", "Recursive call is not a second dispatch");

    bool registered = false;
    update.observe([&](void*) {
        order.push_back(4);
        if (!registered) {
            registered = true;
            update.observe([](void*) { order.push_back(6); }, [](void*) { order.push_back(7); });
        }
    }, [](void*) { order.push_back(5); });
    order.clear();
    replacement(nullptr);
    check(order == std::vector<int>({1, 4, 2, 3, 5}), "Callback registration keeps this tick's paired snapshot");
    order.clear();
    replacement(nullptr);
    check(order == std::vector<int>({1, 4, 6, 2, 3, 5, 7}), "New observer joins the following tick");
    update.observe({}, [](void*) { throw Error("observer_error", "invalid observer state"); });
    rejects([&] { update.dispatch(nullptr); }, "observer_error");
}

void partialInstallation() {
    const auto first = hookCalls;
    Signatures signatures({});
    HookManager hooks;
    GameUpdate update;
    hookResult = -1;
    enterDuringInstall = false;
    rejects([&] { update.install(signatures, hooks); }, "hook_install");
    rejects([&] { update.install(signatures, hooks); }, "hook_install");
    check(hookCalls == first + 1, "Partial installation cannot patch twice");
    order.clear();
    replacement(nullptr);
    check(order == std::vector<int>{2}, "Partial installation forwards to original");
    rejects([&] { update.read([](void*) { return object(); }, 10ms); }, "game_update");

    HookManager retryHooks;
    publishTrampoline = false;
    rejects([&] { update.install(signatures, retryHooks); }, "hook_install");
    hookResult = 0;
    publishTrampoline = true;
    update.install(signatures, retryHooks);
    check(hookCalls == first + 3, "Failure before trampoline publication remains retryable");
    void* original = nullptr;
    rejects([&] { retryHooks.install(4096, reinterpret_cast<void*>(8192), &original); }, "hook_conflict");
}

void queries() {
    Signatures signatures({});
    HookManager hooks;
    GameUpdate update;
    update.install(signatures, hooks);
    int captured = 0;
    rejects([&] { update.read([&](void*) { ++captured; return object(); }, 5ms); }, "game_update_timeout");
    replacement(nullptr);
    check(captured == 0, "Expired queued request is removed");

    std::atomic<bool> stop{false};
    std::thread::id gameThread;
    std::thread engine([&] {
        gameThread = std::this_thread::get_id();
        while (!stop.load()) { replacement(reinterpret_cast<void*>(42)); std::this_thread::sleep_for(1ms); }
    });
    auto snapshot = update.read([&](void* game) {
        if (gameThread != std::this_thread::get_id() || game != reinterpret_cast<void*>(42))
            throw std::runtime_error("Query ran on another thread");
        auto result = object();
        setString(result.get(), "value", "copied");
        return result;
    }, 2s);
    check(stringField(snapshot.get(), "value") == "copied", "Query captures on game thread");
    rejects([&] { update.read([](void*) -> Json { throw Error("capture_error", "capture failed"); }, 2s); }, "capture_error");

    std::promise<void> started, release;
    auto unblock = release.get_future();
    auto running = std::async(std::launch::async, [&] {
        rejects([&] { update.read([&](void*) {
            started.set_value();
            unblock.wait();
            return object();
        }, 100ms); }, "game_update_timeout");
    });
    started.get_future().get();
    running.get();
    release.set_value();
    stop.store(true);
    engine.join();
    check(true, "Timed-out running capture can complete without retaining its caller");
}

void writes() {
    Signatures signatures({});
    HookManager hooks;
    GameUpdate update;
    update.install(signatures, hooks);
    bool published = false;
    rejects([&] { update.write([&](void*) { published = true; return object(); }, 5ms); }, "game_update_timeout");
    replacement(nullptr);
    check(!published, "Expired queued mutation is never executed");
    std::promise<void> started, release;
    std::future<void> unblock = release.get_future();
    std::future<Json> result = std::async(std::launch::async, [&] {
        return update.write([&](void*) {
            started.set_value();
            unblock.wait();
            published = true;
            return object();
        }, 100ms);
    });
    std::atomic<bool> stop{false};
    std::thread engine([&] {
        while (!stop.load()) { replacement(nullptr); std::this_thread::sleep_for(1ms); }
    });
    started.get_future().get();
    check(result.wait_for(150ms) == std::future_status::timeout, "Started mutation retains its caller until publication");
    release.set_value();
    result.get();
    check(published, "Caller receives successful mutation after publication");
    rejects([&] { update.write([](void*) -> Json { throw Error("write_failed", "write failed"); }, 2s); }, "write_failed");
    stop.store(true);
    engine.join();
}
}

extern "C" int DobbyHook(void*, void* target, void** original) {
    ++hookCalls;
    replacement = reinterpret_cast<void(*)(void*)>(target);
    __atomic_store_n(original, publishTrampoline ? reinterpret_cast<void*>(nativeUpdate) : nullptr, __ATOMIC_RELEASE);
    if (enterDuringInstall) replacement(nullptr);
    return hookResult;
}

extern "C" int DobbyInstrument(void*, dobby_instrument_callback_t) { return 0; }

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string&) { return 4096; }
}

int main() {
    lifecycle();
    partialInstallation();
    queries();
    writes();
    std::cout << "PASS " << checks << " game update and hook lifecycle checks\n";
}
