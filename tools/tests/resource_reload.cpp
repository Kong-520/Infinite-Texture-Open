#include "game/ResourceStack.h"
#include "game/GameUpdate.h"
#include <optional>
#include <iostream>
#include <map>
#define private public
#include "game/ResourceReload.h"
#undef private
#include "game/ResourceReloadState.h"
#include "game/generated/Layout.h"

using namespace infinite;
using namespace infinite::game;
using namespace infinite::game::resource_reload;
using namespace std::chrono_literals;

namespace {
unsigned checks = 0, releases = 0, refreshes = 0, changes = 0, applies = 0;
bool sessionValid = true, sourceEnabled = true, stackMatches = true, nativeBusy = false, graphReady = true;
bool throwInvoke = false, recurseRender = false, throwRender = false;
void* currentManager = nullptr;
void* currentLevel = nullptr;
void* transferred = nullptr;
std::vector<PackEntry> candidateEntries;
std::map<void*, std::vector<PackEntry>> rows;
ResourceSelection selected{1, {}, {}, {}};
WorldRender* rendering = nullptr;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
template<class T> void put(void* buffer, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(buffer) + offset, &value, sizeof(value));
}
bool busy(void*) { return nativeBusy; }
bool ready(void*) { return graphReady; }
void* level(void*) { return currentLevel; }
void change(void*, void*) { ++changes; }
void apply(void*) { ++applies; }
void* repository(void* game) { return game; }
void refresh(void*) { ++refreshes; }
void invoke(void*) { if (throwInvoke) throw std::runtime_error("native exception"); }
void* draw(void* renderer, void* context, void* frame) {
    if (throwRender) throw std::runtime_error("draw exception");
    if (recurseRender) { recurseRender = false; rendering->dispatch(renderer, context, frame); }
    return frame;
}
EngineSelection readSelection(void*) {
    EngineSelection result;
    result.value = new int(1);
    rows[result.value] = candidateEntries;
    return result;
}
void releaseSelection(void* value) {
    ++releases;
    rows.erase(value);
    delete static_cast<int*>(value);
}
bool setStack(void*, void** value, int) {
    transferred = *value;
    *value = nullptr;
    return true;
}

using State = ResourceReload::State;
struct Fixture {
    auth::Session session{};
    ResourceSource source{"", session};
    ResourceStack stacks{source};
    WorldRender render;
    WorldSession worlds;
    GameClient clients;
    ResourceReload reload{source, stacks, render, worlds, clients};
    resource::PackLibrary library{""};
    std::array<unsigned char, 8192> game{}, manager{}, client{};
    std::array<unsigned char, 64> node{};
    uint8_t live = 1;

    Fixture() {
        sessionValid = sourceEnabled = stackMatches = graphReady = true;
        nativeBusy = throwInvoke = false;
        rows.clear(); candidateEntries.clear(); selected = {1, {}, {}, {}};
        currentManager = manager.data(); currentLevel = nullptr;
        auto& state = *reload.state;
        state.installed = true;
        clients.primaryTreeOffset = 128;
        clients.nativeLevel = reinterpret_cast<uintptr_t>(&level);
        state.busyEntry = reinterpret_cast<uintptr_t>(&busy);
        state.tasksReady = reinterpret_cast<uintptr_t>(&ready);
        state.changeEntry = reinterpret_cast<uintptr_t>(&change);
        state.selectionRead = reinterpret_cast<uintptr_t>(&readSelection);
        state.selectionDelete = reinterpret_cast<uintptr_t>(&releaseSelection);
        state.setStack = reinterpret_cast<uintptr_t>(&setStack);
        state.applyStack = reinterpret_cast<uintptr_t>(&apply);
        state.repositoryGetter = reinterpret_cast<uintptr_t>(&repository);
        state.refreshRepository = reinterpret_cast<uintptr_t>(&refresh);
        state.finishTable = 77;
        state.invokeOriginal = reinterpret_cast<void*>(&invoke);
        State::instance = &state;
        put(game.data(), clients.primaryTreeOffset, node.data());
        put(node.data(), abi::WorldRemote_nodeOwnerOffset, client.data());
        put(client.data(), abi::WorldRemote_ownerClientOffset, &live);
        put(game.data(), abi::HotReload_TaskGroupOffset, game.data());
        put(manager.data(), abi::ResourceSource_lookupActiveStackOffset, reinterpret_cast<void*>(1));
        put(manager.data(), abi::ResourceSource_stackGlobalSlotOffset, reinterpret_cast<void*>(2));
        source.prepare(library);
    }
    std::shared_ptr<ReloadRun> start() {
        reload.request(library);
        return std::atomic_load(&reload.state->current);
    }
    void loading(const std::shared_ptr<ReloadRun>& run) {
        run->game = game.data(); run->manager = manager.data(); run->level = currentLevel;
        run->dispatched = std::chrono::steady_clock::now();
        run->clients = 1;
        std::atomic_store(&run->textures, std::make_shared<const RetainedTextures>());
        run->scheduled = true; run->phase = Phase::Reloading;
    }
    void finish() {
        std::array<uintptr_t, 5> closure{77, reinterpret_cast<uintptr_t>(game.data())};
        State::invokeFinish(closure.data());
    }
    void tick() { reload.state->tick(game.data()); }
};

void queuedLifecycle() {
    Fixture f;
    auto run = f.start();
    f.reload.cancel("different");
    check(!run->cancelled, "Cancellation belongs to the matching request");
    f.reload.cancel(std::to_string(run->number));
    f.reload.status();
    check(run->phase == Phase::Cancelled && !f.reload.busy(), "Queued cancellation completes without a game tick");
    run = f.start();
    run->queued -= 9s;
    f.reload.status();
    check(run->phase == Phase::Failed && std::string(run->error) == "game_update_not_observed", "Unclaimed queue has a visible timeout");
    run = f.start();
    sessionValid = false;
    f.tick();
    check(run->phase == Phase::Cancelled, "A revoked resource session cancels before publication");

    sessionValid = true;
    run = f.start();
    const auto dispatched = changes;
    f.worlds.changed(); f.tick();
    check(run->phase == Phase::Failed && changes == dispatched, "World changes discard queued reload before native work");
}

void candidateOwnership() {
    Fixture f;
    selected.enabled = {{{1, 2}, "pack"}};
    selected.managed = selected.enabled;
    auto run = f.start();
    stackMatches = false;
    const auto deleted = releases, refreshed = refreshes, dispatched = changes;
    f.tick();
    check(releases == deleted + 1 && refreshes == refreshed + 1, "Missing native candidate is destroyed and triggers discovery");
    check(changes == dispatched && !run->submitted, "Missing discovery never dispatches reload");
    run->nextDiscovery = {};
    f.tick();
    check(refreshes == refreshed + 1 && releases == deleted + 2, "Discovery retains one refresh and releases each temporary selection");
    candidateEntries = {{0, reinterpret_cast<void*>(3), 0, selected.enabled[0]}};
    check(f.reload.state->publish(*run, f.game.data(), f.manager.data()), "Complete candidate publishes");
    check(run->submitted && transferred && releases == deleted + 2, "Native publication consumes unique ownership");
    releaseSelection(transferred); transferred = nullptr;

    Fixture foreign;
    auto pending = foreign.start();
    candidateEntries = {{0, reinterpret_cast<void*>(5), 0, {}}};
    rows[reinterpret_cast<void*>(2)] = {{0, reinterpret_cast<void*>(6), 0, {}}};
    const auto before = releases;
    try { foreign.reload.state->publish(*pending, foreign.game.data(), foreign.manager.data()); }
    catch (const Error&) {}
    check(releases == before + 1 && !pending->submitted, "Changed foreign pack ownership rejects and destroys candidate");
}

void completionLifecycle() {
    Fixture f;
    auto run = f.start(); f.loading(run);
    f.tick();
    check(run->phase == Phase::Reloading, "A ready task graph alone cannot complete reload");
    f.finish(); nativeBusy = true; f.tick();
    check(run->completed && f.reload.busy(), "Native completion also waits for engine busy state");
    nativeBusy = false; graphReady = false; f.tick();
    check(f.reload.busy(), "Native completion also waits for the task graph");
    graphReady = true; f.tick();
    check(run->phase == Phase::Finished && !std::atomic_load(&run->textures), "Completion releases retained textures after the native receipt");
    const auto status = f.reload.scriptStatus();
    check(stringField(status.get(), "state") == "finished" && cJSON_IsNull(cJSON_GetObjectItem(status.get(), "reason")), "Legacy status success shape");
    f.tick();
    check(run->phase == Phase::Finished, "Terminal success stays terminal");
}

void drainingLifecycle() {
    Fixture f;
    auto run = f.start(); f.loading(run);
    f.reload.cancel(std::to_string(run->number)); f.tick();
    check(f.reload.busy() && std::atomic_load(&run->textures), "Cancellation retains native-owned reload resources");
    f.finish(); f.tick();
    check(run->phase == Phase::Cancelled, "Cancellation completes after native closure runs");

    run = f.start(); f.loading(run); run->dispatched -= 181s; f.tick();
    check(run->phase == Phase::Failed && std::string(run->error) == "native_reload_timeout", "Timeout fails reload cleanly");

    run = f.start(); f.loading(run); currentManager = reinterpret_cast<void*>(8); f.tick();
    check(run->phase == Phase::Failed, "Replaced owner cannot report success");
    currentManager = f.manager.data();

    run = f.start(); f.loading(run); currentLevel = reinterpret_cast<void*>(9); f.finish(); f.tick();
    check(run->phase == Phase::Failed && std::string(run->error) == "native_world_changed", "World replacement invalidates reload success");
    currentLevel = nullptr;

    run = f.start(); f.loading(run); f.worlds.changed(); f.tick();
    check(run->phase == Phase::Draining && f.reload.busy(), "Same-pointer world reuse retains native-owned resources until completion");
    f.finish(); f.tick();
    check(run->phase == Phase::Failed && std::string(run->error) == "native_world_changed", "Same-pointer world reuse cannot acknowledge success");

    run = f.start(); f.loading(run); throwInvoke = true;
    try { f.finish(); } catch (const std::runtime_error&) {}
    check(!run->completed && run->phase == Phase::Draining && run->error.load()[0] != '\0', "Throwing native completion marks failure before exit");
    throwInvoke = false;
    run->completed.store(true);
    f.tick();
    check(run->phase == Phase::Failed, "Throwing completion cannot resurrect a terminal run");
}

void renderFrames() {
    Fixture f;
    rendering = &f.render;
    f.render.original = reinterpret_cast<void*>(&draw);
    f.render.installed = true;
    auto run = f.start(); f.loading(run); f.finish(); f.tick();
    recurseRender = true;
    check(f.render.dispatch(nullptr, nullptr, f.game.data()) == f.game.data(), "World draw preserves the native return value");
    check(f.render.completedFrames() == 1, "Nested world rendering counts one completed outer frame");
    auto status = f.reload.scriptStatus();
    check(cJSON_GetObjectItem(status.get(), "sceneFrames")->valueint == 1, "Reload status reports completed scene frames");
    throwRender = true;
    try { f.render.dispatch(nullptr, nullptr, nullptr); } catch (const std::runtime_error&) {}
    check(f.render.completedFrames() == 1, "Throwing render never acknowledges a completed frame");
    throwRender = false;
    f.render.dispatch(nullptr, nullptr, nullptr); f.render.dispatch(nullptr, nullptr, nullptr);
    status = f.reload.scriptStatus();
    check(cJSON_GetObjectItem(status.get(), "sceneFrames")->valueint == 2, "Legacy frame receipt is capped at two frames");
}
}

namespace infinite::auth {
Session::Session() = default;
Session::~Session() = default;
void Session::publishResources(uint64_t session, const std::function<void()>& publish, uint32_t) const {
    if (!sessionValid || session != 1) throw Error("auth", "session revoked");
    publish();
}
}
namespace infinite::resource {
PackLibrary::PackLibrary(std::filesystem::path) {}
}
namespace infinite::game {
ResourceSource::ResourceSource(std::string root, auth::Session& session) : root(std::move(root)), authentication(session) {}
bool ResourceSource::enabled() const { return sourceEnabled; }
void ResourceSource::prepare(resource::PackLibrary&) { selection = std::make_shared<const ResourceSelection>(selected); }
void* ResourceStack::manager(void*) const { return currentManager; }
std::vector<PackEntry> ResourceStack::entries(void* stack) const { return rows[stack]; }
bool ResourceStack::matches(const std::vector<PackEntry>&, const ResourceSelection&) const { return stackMatches; }
bool ResourceStack::hasNetworkPacks(const std::vector<PackEntry>&) const { return false; }
void ResourceStack::prepareLooseTextures(const std::shared_ptr<const ResourceSelection>&) {}
void ResourceStack::endLooseTextureReload() {}
void HookManager::install(uintptr_t, void*, void**) {}
}

int main() {
    queuedLifecycle(); candidateOwnership(); completionLifecycle(); drainingLifecycle(); renderFrames();
    std::cout << "PASS " << checks << " resource reload and render lifecycle checks\n";
}
