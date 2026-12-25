#include "core/Json.h"
#include "platform/net/InventoryWindowMessages.h"
#include "services/InventoryWindow.h"
#include <cassert>
#include <cstdio>
#include <string>
using infinite::InventoryWindow;
using Phase = InventoryWindow::Phase;
using Command = InventoryWindow::Command;
using namespace std::chrono_literals;
using namespace std::string_view_literals;
using namespace std::string_literals;
namespace {
constexpr InventoryWindow::Time now{};
constexpr infinite::InventoryTransactions::Session session{3, 9};

void roundTrip() {
    InventoryWindow window;
    window.enter(session);
    assert(window.advance(now, true, true, false) == Command::None);
    assert(window.advance(now, false, true, true) == Command::None);
    assert(window.advance(now, true, false, true) == Command::None);
    assert(window.advance(now, true, true, true) == Command::Open);
    assert(window.advance(now, true, true, true) == Command::None);
    assert(!window.opened(5, false, now));
    assert(window.opened(5, true, now));
    window.content();
    assert(window.advance(now, true, true, true) == Command::None && !window.ready());
    assert(!window.present(6));
    assert(window.present(5));
    assert(!window.present(5));
    assert(window.advance(now, true, true, true) == Command::None && window.ready());
    assert(window.advance(now, false, true, false) == Command::None);
    assert(window.advance(now, false, true, true) == Command::Close);
    assert(window.id() == 5);
    assert(window.advance(now, false, true, true) == Command::None);
    window.closed(6);
    assert(window.state() == Phase::Closing);
    window.closed(5);
    assert(window.state() == Phase::Idle && !window.stopped());
    assert(window.advance(now, true, true, true) == Command::Open);
}

void lateAndRevoked() {
    InventoryWindow window;
    window.enter(session);
    assert(window.advance(now, true, true, true) == Command::Open);
    assert(window.advance(now + 8s, true, true, true) == Command::None && window.stopped());
    assert(window.opened(7, true, now + 9s));
    assert(window.present(7));
    assert(window.advance(now + 9s, true, true, true) == Command::Close);
    assert(window.advance(now + 17s, true, true, true) == Command::None);
    assert(window.state() == Phase::Fenced);
    window.enter(session);
    assert(window.state() == Phase::Fenced);
    window.enter({session.world + 1, session.connection});
    assert(window.state() == Phase::Idle);
    assert(window.advance(now, true, true, true) == Command::Open);
    assert(window.opened(8, true, now));
    window.content();
    window.closed(8);
    assert(window.state() == Phase::Fenced && window.present(8));
    assert(!window.present(8));
}

void stopBeforeOpen() {
    InventoryWindow window;
    window.enter(session);
    assert(window.advance(now, true, true, true) == Command::Open);
    window.stop();
    assert(window.opened(9, true, now));
    assert(window.present(9));
    assert(window.advance(now, true, true, true) == Command::Close);
}

void manualWindowAndUnsentOpen() {
    InventoryWindow window;
    window.enter(session);
    window.stop();
    assert(window.advance(now, true, false, true) == Command::None);
    assert(window.advance(now, true, true, true) == Command::Open);
    assert(window.opened(11, true, now));
    assert(window.present(11));
    window.content();
    assert(window.advance(now, true, true, true) == Command::None && window.ready());
    assert(window.advance(now, false, true, true) == Command::Close);
    window.closed(11);
    assert(window.advance(now, true, true, true) == Command::Open);
    window.openNotSent();
    assert(window.state() == Phase::Idle && !window.stopped());
    assert(window.advance(now, true, true, true) == Command::Open);
    assert(window.opened(12, true, now));
    assert(window.present(12));
    assert(window.advance(now, true, true, true) == Command::None && !window.ready());
    window.content();
    assert(window.advance(now, true, true, true) == Command::None && window.ready());
}

void messages() {
    using namespace infinite::net;
    const auto open = readInventoryWindowOpen("\x05\xff\x00\x00\x00\x01"sv);
    assert(open.id == 5 && open.playerInventory);
    assert(!readInventoryWindowOpen("\x05\xff\x00\x00\x00\x02"sv).playerInventory);
    assert(!readInventoryWindowOpen("\x05\x00\x00\x00\x00\x01"sv).playerInventory);
    const InventoryWindowOpen chest = readInventoryWindowOpen("\x05\x00\x03\x40\x0a\x01"sv);
    assert(chest.type == 0 && (chest.position == std::array<int32_t, 3>{-2, 64, 5}));
    assert(readInventoryWindowClose("\x05\xff\x00"sv) == 5);
    const std::string contents = "\0\x24"s + std::string(36, '\0') + "\x1e\0\0"s;
    assert(isPlayerInventoryContent(contents));
    assert(!isPlayerInventoryContent("\x01"sv));
    for (uint16_t slots : {27, 54}) {
        std::string chestContents = "\x05"s + static_cast<char>(slots) + std::string(slots, '\0') + "\x07\0\0"s;
        assert(readContainerContent(chestContents, 5) == slots);
        assert(!readContainerContent(chestContents, 6));
        for (size_t length = 1; length < chestContents.size(); ++length) {
            bool rejected = false;
            try { readContainerContent(std::string_view(chestContents).substr(0, length), 5); }
            catch (const infinite::Error& error) { rejected = error.code == "inventory_wire"; }
            assert(rejected);
        }
    }
    const InventoryWindowOpen chestExt = readInventoryWindowOpen("\x05\x00\x03\x40\x0a\x01\x00\x01"sv);
    assert(chestExt.id == 5 && chestExt.type == 0 && (chestExt.position == std::array<int32_t, 3>{-2, 64, 5}));
    const std::string oversized(1025, '\0');
    for (std::string_view invalid : {"\x05\xff"sv, std::string_view(oversized)}) {
        bool rejected = false;
        try { readInventoryWindowOpen(invalid); }
        catch (const infinite::Error& error) { rejected = error.code == "inventory_wire"; }
        assert(rejected);
    }
}
}
int main() {
    roundTrip();
    lateAndRevoked();
    stopBeforeOpen();
    manualWindowAndUnsentOpen();
    messages();
    std::puts("inventory window session and wire fixture passed");
}
