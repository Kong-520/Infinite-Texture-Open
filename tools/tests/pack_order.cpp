#include "game/PackOrder.h"
#include <iostream>
#include <stdexcept>

using namespace infinite::game;

int main() {
    int checks = 0;
    const auto check = [&](bool value, const char* message) {
        if (!value) throw std::runtime_error(message);
        ++checks;
    };
    const PackIdentity first{{1, 2}, "/first"};
    const PackIdentity second{{3, 4}, "/second"};
    const PackIdentity oldVersion{{1, 2}, "/old"};
    const PackIdentity foreignSameUuid{{1, 2}, "/foreign"};
    const auto entry = [](uintptr_t address, uintptr_t pack, int subpack, std::optional<PackIdentity> id) {
        return PackEntry{address, reinterpret_cast<void*>(pack), subpack, std::move(id)};
    };
    const std::vector<PackIdentity> managed{first, second, oldVersion};
    const std::vector<PackEntry> base{entry(10, 10, 0, {}), entry(11, 11, 0, first),
        entry(12, 12, 0, oldVersion), entry(13, 13, 0, foreignSameUuid)};
    const std::vector<PackEntry> global{entry(20, 20, 0, second), entry(21, 21, 0, first), entry(22, 22, 0, {})};
    const auto plan = arrangePacks({first, second}, managed, base, global);
    check(plan.has_value(), "selection exists");
    check(plan->base == std::vector<uintptr_t>({21, 20, 10, 13}), "selection order and foreign identity");
    check(plan->global == std::vector<uintptr_t>({22}), "foreign global order");
    const auto disabled = arrangePacks({}, managed, base, global);
    check(disabled && disabled->base == std::vector<uintptr_t>({10, 13}) &&
        disabled->global == std::vector<uintptr_t>({22}), "disabled managed packs");
    const auto inherited = arrangePacks({first}, managed, base, {});
    check(inherited && inherited->base.front() == 11, "base selection when global is absent");
    check(!arrangePacks({second}, managed, base, {}), "missing selection");
    auto duplicate = global;
    duplicate.push_back(entry(23, 23, 0, first));
    check(!arrangePacks({first}, managed, base, duplicate), "conflicting handles");
    duplicate = global;
    duplicate.push_back(entry(23, 21, 1, first));
    check(!arrangePacks({first}, managed, base, duplicate), "conflicting subpacks");
    duplicate = global;
    duplicate.push_back(entry(23, 21, 0, first));
    const auto same = arrangePacks({first}, managed, base, duplicate);
    check(same && same->base.front() == 21, "repeated identical handle");
    const auto category = [&](std::string_view path, std::string_view expected, std::string_view root = "/data/user/0/game") {
        check(packSource(path, root) == expected, "Legacy resource source classification");
    };
    category("resource_packs/vanilla_netease", "bundled");
    category("assets/resource_packs/vanilla_netease/", "bundled");
    category("assets/assets/resource_packs/vanilla_netease", "bundled");
    category("resource_packs/vanilla_netease_extra", "other");
    category("/data/user/0/game/files/games/com.netease/packcache/pack", "networkUnknown");
    category("/data/data/game/files/games/com.netease/resource_packs/pack", "updates");
    category("/data/user/0/game/netease_client_packs/pack", "client", "/data/data/game");
    category("/data/user/0/game2/netease_client_packs/pack", "other");
    category("/other/netease_client_packs/pack", "other");
    category("/data/user/0/game/netease_client_packs/../pack", "other");
    category("/data/user/0/game/netease_client_packs//pack", "other");
    category("/data/user/0/game/netease_client_packs/./pack", "other");
    category("/data/user/0/game/netease_client_packs/a\\b", "other");
    category("/data/user/0/game/netease_client_packs/", "other");
    category("", "other");
    std::cout << "PASS " << checks << " resource pack ordering checks\n";
}
