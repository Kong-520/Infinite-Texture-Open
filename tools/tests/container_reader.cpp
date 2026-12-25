#include "core/Json.h"
#include "game/EngineTypes.h"
#include "game/Signatures.h"
#include "game/generated/Layout.h"
#include <array>
#include <cassert>
#include <cstdio>
#define private public
#include "game/ContainerReader.h"
#undef private

using infinite::game::ContainerReader;
using namespace infinite::game;

namespace {
struct Owner {
    const void* object = nullptr;
    void* control = nullptr;
    ~Owner() {}
};
struct Model {
    uintptr_t table;
    uint16_t capacity;
    std::array<int, 54> items{};
};
constexpr uintptr_t managerTable = 0x1000, chestTable = 0x2000, cursorTable = 0x3000;
constexpr uint8_t windowId = 8;
int control, alternateControl, chestControl, cursorControl, player;
uintptr_t manager = managerTable;
Model chest{chestTable, 27}, cursor{cursorTable, 1};
void* weakControl = &control;
bool expired = false, available = true;
uint8_t currentWindow = windowId;
unsigned weakReferences = 0, sharedReferences = 0, visits = 0;

Owner getWeak(const void* actor, uint32_t member) {
    assert(actor == &player && member == 0);
    if (!available) return {};
    ++weakReferences;
    return {&manager, weakControl};
}
void* lockWeak(void* owner) {
    assert(owner == weakControl);
    if (expired) return nullptr;
    ++sharedReferences;
    return owner;
}
void releaseWeak(void* owner) {
    assert(owner == &control || owner == &alternateControl);
    assert(weakReferences > 0);
    --weakReferences;
}
void releaseShared(Owner* owner) {
    assert(owner->control && sharedReferences > 0);
    --sharedReferences;
}
uint8_t getWindow(const void* object) { assert(object == &manager); return currentWindow; }
uint8_t getType(const void* object) { assert(object == &manager); return 0; }
Owner getMember(const void* object, uint32_t semantic) {
    assert(object == &manager);
    ++sharedReferences;
    if (semantic == 7) return {&chest, &chestControl};
    assert(semantic == 60);
    return {&cursor, &cursorControl};
}
size_t getCapacity(const void* model) { return static_cast<const Model*>(model)->capacity; }
const void* getSlot(const void* model, int index) {
    const Model& value = *static_cast<const Model*>(model);
    assert(index >= 0 && index < value.capacity);
    return &value.items[index];
}

void initialize(ContainerReader& reader) {
    reader.targets = {reinterpret_cast<uintptr_t>(getWeak), reinterpret_cast<uintptr_t>(lockWeak),
        reinterpret_cast<uintptr_t>(releaseWeak), reinterpret_cast<uintptr_t>(releaseShared), managerTable,
        reinterpret_cast<uintptr_t>(getWindow), reinterpret_cast<uintptr_t>(getType), reinterpret_cast<uintptr_t>(getMember),
        chestTable, cursorTable, reinterpret_cast<uintptr_t>(getCapacity), reinterpret_cast<uintptr_t>(getSlot)};
    reader.installed = true;
}
void visit(const ContainerReader::Borrowed& borrowed) {
    ++visits;
    assert(borrowed.capacity == chest.capacity);
    assert(borrowed.slot(borrowed.capacity - 1) == &chest.items[chest.capacity - 1]);
    assert(borrowed.cursorStack() == &cursor.items[0]);
    assert(sharedReferences == 3);
}
}

int main() {
    ContainerReader reader;
    initialize(reader);
    assert(reader.visit(&player, 1, windowId, 27, visit));
    assert(weakReferences == 1 && sharedReferences == 0 && visits == 1);
    assert(reader.visit(&player, 1, windowId, 27, visit));
    assert(weakReferences == 1 && visits == 2);
    weakControl = &alternateControl;
    assert(!reader.visit(&player, 1, windowId, 27, visit));
    assert(weakReferences == 1 && visits == 2);
    chest.capacity = 54;
    assert(reader.visit(&player, 2, windowId, 54, visit));
    assert(weakReferences == 1 && sharedReferences == 0 && visits == 3);
    assert(!reader.visit(&player, 2, windowId, 27, visit));
    currentWindow = windowId + 1;
    assert(!reader.visit(&player, 2, windowId, 54, visit));
    currentWindow = windowId;
    expired = true;
    assert(!reader.visit(&player, 2, windowId, 54, visit));
    expired = false;
    available = false;
    assert(!reader.visit(&player, 2, windowId, 54, visit));
    available = true;
    reader.reset();
    assert(weakReferences == 0 && sharedReferences == 0);
    assert(reader.visit(&player, 3, windowId, 54, visit));
    reader.reset();
    assert(weakReferences == 0 && sharedReferences == 0 && visits == 4);
    std::puts("container borrowed models, weak identity and owner release fixture passed");
}
