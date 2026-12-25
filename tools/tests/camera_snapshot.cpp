#include "game/CameraSnapshot.h"
#include "game/generated/Layout.h"
#include <dobby.h>
#include <cmath>
#include <cstring>
#include <iostream>
#include <thread>

using namespace infinite;
using namespace infinite::game;
using namespace std::chrono_literals;

namespace {
unsigned checks = 0, calls = 0, hooks = 0, observers = 0;
bool copyCompleted = true, wrongState = false, wrongContext = false, switchWorld = false, nested = false;
CameraSnapshot* active = nullptr;
WorldSession* session = nullptr;
void (*replacement)(void*, void*, float) = nullptr;
dobby_instrument_callback_t primaryObserver = nullptr;
dobby_instrument_callback_t secondaryObserver = nullptr;
dobby_instrument_callback_t observer = nullptr;
std::array<unsigned char, abi::CameraSnapshot_projection + 16 * sizeof(float)> state{};
std::array<unsigned char, 0x500> contextBytes{};
std::array<unsigned char, 0x500> globalBytes{};
uintptr_t globalSlotValue = reinterpret_cast<uintptr_t>(globalBytes.data());
alignas(16) std::array<unsigned char, 0x118> primaryComponent{};
constexpr uintptr_t setupAddress = 0x10000, callerAddress = 0x20000, getterAddress = 0x30000;
constexpr uintptr_t primaryReadAddress = 0x40000, secondaryCallAddress = 0x50000, secondaryReadAddress = 0x60000;
constexpr uintptr_t buildDerivedAddress = 0x70000;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}
void eye(float x, float y, float z) {
    const std::array<float, 3> values{x, y, z};
    std::memcpy(state.data() + abi::CameraSnapshot_eye, values.data(), sizeof(values));
}
void stockSetup(void* suppliedState, void* suppliedContext, float partialTick) {
    ++calls;
    check(suppliedState == state.data() && suppliedContext == contextBytes.data() && partialTick == 0.75f,
        "Native arguments preserved");
    if (nested) {
        nested = false;
        const auto previousCopy = copyCompleted;
        copyCompleted = false;
        active->setup(suppliedState, suppliedContext, partialTick, callerAddress + 4);
        copyCompleted = previousCopy;
    }
    if (copyCompleted) {
        DobbyRegisterContext registers{};
        registers.general.regs.x19 = reinterpret_cast<uintptr_t>(suppliedState) + (wrongState ? 8 : 0);
        registers.general.regs.x22 = reinterpret_cast<uintptr_t>(suppliedContext) + (wrongContext ? 8 : 0);
        if (primaryObserver) {
            registers.general.regs.x27 = reinterpret_cast<uintptr_t>(primaryComponent.data());
            primaryObserver(nullptr, &registers);
            if (registers.general.regs.x27 != reinterpret_cast<uintptr_t>(primaryComponent.data())) {
                std::memcpy(primaryComponent.data(), reinterpret_cast<const void*>(registers.general.regs.x27), primaryComponent.size());
            }
        }
        observer(nullptr, &registers);
    }
    if (switchWorld) session->changed();
}
void capture() { active->setup(state.data(), contextBytes.data(), 0.75f, callerAddress + 4); }
bool available() { return bool(active->position(session->revision())); }
}

namespace infinite::game {
Signatures::Signatures(Image image) : loaded(std::move(image)) {}
uintptr_t Signatures::resolve(const std::string& name) {
    if (name == "NativeCamera_setup") return setupAddress;
    if (name == "NativeCamera_setupWorldCallsite") return callerAddress;
    if (name == "CameraSnapshot_completeCopy") return setupAddress + abi::CameraSnapshot_copy;
    if (name == "CameraSnapshot_stateGetter") return getterAddress;
    if (name == "CameraSnapshot_worldArguments" || name == "CameraSnapshot_levelEye") return 1;
    if (name == "NativeCamera_componentReadCallsite") return primaryReadAddress;
    if (name == "NativeCamera_secondaryCallsite") return secondaryCallAddress;
    if (name == "NativeCamera_secondaryReadCallsite") return secondaryReadAddress;
    if (name == "NativeCamera_buildDerived") return buildDerivedAddress;
    if (name == "NativeCamera_overrideGlobalPointer") return reinterpret_cast<uintptr_t>(&globalSlotValue);
    throw std::runtime_error("Unexpected dependency");
}
uintptr_t Image::branch(uintptr_t address, bool) const {
    if (address == callerAddress) return setupAddress;
    if (address == callerAddress - 12) return getterAddress;
    if (address == secondaryCallAddress + 12) return buildDerivedAddress;
    throw std::runtime_error("Unexpected callsite");
}
void WorldSession::changed() { serial.fetch_add(1, std::memory_order_acq_rel); }
}

extern "C" int DobbyHook(void* target, void* callback, void** original) {
    check(reinterpret_cast<uintptr_t>(target) == setupAddress, "Setup hook target");
    replacement = reinterpret_cast<decltype(replacement)>(callback);
    *original = reinterpret_cast<void*>(stockSetup);
    ++hooks;
    return 0;
}
extern "C" int DobbyInstrument(void* target, dobby_instrument_callback_t callback) {
    const uintptr_t addr = reinterpret_cast<uintptr_t>(target);
    if (addr == primaryReadAddress) {
        primaryObserver = callback;
    } else if (addr == secondaryReadAddress) {
        secondaryObserver = callback;
    } else {
        check(addr == setupAddress + abi::CameraSnapshot_copy, "Complete copy observer");
        observer = callback;
    }
    ++observers;
    return 0;
}

int main() {
    WorldSession worlds;
    CameraSnapshot camera(worlds);
    active = &camera;
    session = &worlds;
    Signatures signatures({});
    HookManager manager;
    check(!camera.ready() && !available(), "Camera begins unavailable");
    camera.install(signatures, manager);
    camera.install(signatures, manager);
    check(camera.ready() && camera.rollReady() && hooks == 1 && observers == 3, "Hooks installed once");
    const std::array<float, 16> view{1,0,0,0, 0,0,-1,0, 0,1,0,0, 0,0,0,1};
    const std::array<float, 16> projection{2,0,0,0, 0,3,0,0, 0,0,-1,-1, 0,0,-2,0};
    std::memcpy(state.data() + abi::CameraSnapshot_view, view.data(), sizeof(view));
    std::memcpy(state.data() + abi::CameraSnapshot_projection, projection.data(), sizeof(projection));
    eye(1.25f, 64.5f, -8.75f);
    capture();
    const std::optional<CameraSnapshot::View> frame = camera.frame(worlds.revision());
    check(frame && frame->eye[2] == -8.75f && frame->matrix[7] == 1 && frame->matrix[9] == 3,
        "Projection multiplies the world view in column-major order");
    check(frame->forward[0] == 0.0f && frame->forward[1] == 1.0f && frame->forward[2] == 0.0f,
        "Right-handed projection negates view row 2 to face forward into the scene");
    const std::array<float, 4> identityQuat{0.0f, 0.0f, 0.0f, 1.0f};
    std::memcpy(primaryComponent.data() + 0x28, identityQuat.data(), sizeof(identityQuat));
    camera.rollAngle = [](uint64_t) { return 0.5f; };
    capture();
    std::array<float, 4> rolledQuat{};
    std::memcpy(rolledQuat.data(), primaryComponent.data() + 0x28, sizeof(rolledQuat));
    check(std::fabs(rolledQuat[2] - std::sin(0.25f)) < 1e-4f && std::fabs(rolledQuat[3] - std::cos(0.25f)) < 1e-4f,
        "Native camera quaternion receives local roll around forward axis");
    camera.rollAngle = nullptr;
    eye(1.25f, 64.5f, -8.75f);
    capture();
    check(!camera.projectionRequested(), "Idle renderer does not request the viewport");
    check(cJSON_IsNull(camera.projection(worlds.revision()).get()) && camera.projectionRequested(), "Projection waits for a rendered frame");
    camera.present(*frame, worlds.revision(), 372, 1920, 1080);
    const Json viewData = camera.projection(worlds.revision());
    check(integerField(viewData.get(), "worldDrawCount") == 372 && integerField(viewData.get(), "width") == 1920 &&
        integerField(viewData.get(), "height") == 1080 && integerField(viewData.get(), "ageMs") >= 0, "Script viewport and frame metadata");
    check(cJSON_GetArraySize(cJSON_GetObjectItem(viewData.get(), "matrix")) == 16 &&
        cJSON_GetArrayItem(cJSON_GetObjectItem(viewData.get(), "eye"), 1)->valuedouble == 64.5, "Owned matrix and absolute eye");
    check(cJSON_IsNull(camera.projection(worlds.revision() + 1).get()), "World change invalidates the viewport");
    camera.pause();
    check(!camera.projectionRequested() && cJSON_IsNull(camera.projection(worlds.revision()).get()), "Pause drops current projected frame");
    bool otherThread = true;
    std::thread other([&] { otherThread = camera.frame(worlds.revision()).has_value(); });
    other.join();
    check(!otherThread, "Only the rendering thread consumes camera transforms");
    bool otherSnapshot = false;
    std::thread snapshotThread([&] {
        const std::optional<CameraSnapshot::View> copied = camera.snapshot(worlds.revision());
        otherSnapshot = copied && copied->eye[2] == -8.75f && copied->matrix[7] == 1;
    });
    snapshotThread.join();
    check(otherSnapshot, "Worker threads can read an owned camera snapshot for HUD bearings");
    auto first = camera.position(worlds.revision());
    check(first && cJSON_GetObjectItemCaseSensitive(first.get(), "y")->valuedouble == 64.5, "Completed world copy published");
    eye(2, 65, -9);
    check(cJSON_GetObjectItemCaseSensitive(first.get(), "x")->valuedouble == 1.25, "JSON owns copied values");
    replacement(state.data(), contextBytes.data(), 0.75f);
    check(available(), "Unrelated callers preserve world sample");
    check(!camera.position(worlds.revision() + 1), "Different world revision rejected");
    copyCompleted = false;
    capture();
    check(!available(), "Incomplete copy clears previous sample");
    copyCompleted = true;
    wrongState = true;
    capture();
    check(!available(), "Observer must belong to captured state");
    wrongState = false;
    wrongContext = true;
    capture();
    check(!available(), "Observer must belong to captured context");
    wrongContext = false;
    nested = true;
    capture();
    check(available(), "Outer invocation owns nested setup lifetime");
    switchWorld = true;
    capture();
    check(!available(), "World switch during setup cancels publication");
    switchWorld = false;
    eye(NAN, 64, 1);
    capture();
    check(!available(), "Nonfinite native position rejected");
    eye(4, 64, 1);
    capture();
    check(available(), "Next complete frame recovers");
    worlds.changed();
    check(!available(), "Published frame invalidated by world switch");
    capture();
    std::this_thread::sleep_for(410ms);
    check(!available(), "Stopped render expires copied sample");
    check(calls == 13, "Every invocation calls native once");
    std::cout << "PASS " << checks << " camera snapshot and hook lifecycle checks\n";
}

