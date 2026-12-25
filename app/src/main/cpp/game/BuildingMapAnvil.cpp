#include "BuildingMapMaker.h"
#include "ContainerScenes.h"
#include "Startup.h"
#include "services/ChestDiscovery.h"
#include <algorithm>
#include <cassert>
#include <cctype>

namespace infinite::game {
namespace {

constexpr std::chrono::milliseconds anvilRenameSettle{250};
constexpr std::chrono::seconds anvilStepTimeout{10};

bool isFilledMapId(std::string_view id) {
    constexpr std::string_view prefix = "minecraft:";
    std::string name;
    name.reserve(id.size());
    for (unsigned char ch : id) name.push_back(static_cast<char>(std::tolower(ch)));
    if (name.starts_with(prefix)) name.erase(0, prefix.size());
    return name == "filled_map" || name == "locator_map" || name == "map";
}

bool isWaitingForSender(const PlayerActions::Result& state) {
    return state.state == PlayerActions::State::Rejected && state.reason != nullptr &&
        std::string_view(state.reason) == "player_action_sender_unavailable";
}

std::array<int, 36> countFilledMaps(const cJSON* snapshot) {
    std::array<int, 36> counts{};
    const cJSON* items = cJSON_GetObjectItemCaseSensitive(snapshot, "items");
    if (!cJSON_IsArray(items)) return counts;
    for (const cJSON* entry = items->child; entry; entry = entry->next) {
        const cJSON* slotField = cJSON_GetObjectItemCaseSensitive(entry, "slot");
        const cJSON* idField = cJSON_GetObjectItemCaseSensitive(entry, "id");
        const cJSON* countField = cJSON_GetObjectItemCaseSensitive(entry, "count");
        if (!cJSON_IsNumber(slotField) || !cJSON_IsString(idField) || !cJSON_IsNumber(countField)) continue;
        const int slot = slotField->valueint;
        const int count = countField->valueint;
        if (slot < 0 || slot >= 36 || count <= 0) continue;
        if (isFilledMapId(idField->valuestring)) counts[static_cast<size_t>(slot)] += count;
    }
    return counts;
}

} // namespace

std::array<int32_t, 3> BuildingMapMaker::anvilPositionFor(size_t tileIndex) const {
    const std::array<int32_t, 3> chest = chestPositionFor(tileIndex);
    return {chest[0], chest[1], chest[2] - 1};
}

std::string BuildingMapMaker::formatMapTileName(const Tile& tile, const Plan& plan) {
    const int32_t row = tile.row - plan.minRow + 1;
    const int32_t col = tile.col - plan.minCol + 1;
    std::string formatted = "地图 " + std::to_string(row) + "行" + std::to_string(col) + "列";
    assert(formatted.size() <= 24);
    return formatted;
}

std::string BuildingMapMaker::stageTextLocked() const {
    const std::string progress = std::to_string(std::min(cursor + 1, plan.tiles.size())) +
        "/" + std::to_string(plan.tiles.size());
    switch (phase) {
    case Phase::PrepareChest:
    case Phase::WaitChestPlaced: return "自动制图 " + progress + " · 放置存图箱子与铁砧";
    case Phase::TeleportTile:
    case Phase::WaitTileLoad: return "自动制图 " + progress + " · 传送至图格中心加载区块";
    case Phase::EquipEmptyMap:
    case Phase::WaitEquip: return "自动制图 " + progress + " · 切换空白地图";
    case Phase::UseEmptyMap:
    case Phase::WaitFilledMap:
    case Phase::HoldFilledMapEquip:
    case Phase::WaitHoldEquip:
    case Phase::HoldFilledMap: return "自动制图 " + progress + " · 创建并等待地图渲染";
    case Phase::TeleportChest:
    case Phase::WaitAtChest: return "自动制图 " + progress + " · 返回箱子位置";
    case Phase::OpenAnvil:
    case Phase::WaitAnvilOpen:
    case Phase::PutAnvilMap:
    case Phase::WaitAnvilInput:
    case Phase::RenameAnvilMap:
    case Phase::WaitAnvilRename:
    case Phase::TakeAnvilResult:
    case Phase::WaitAnvilResult:
    case Phase::CloseAnvil:
    case Phase::WaitAnvilClosed: return "自动制图 " + progress + " · 铁砧静默改名";
    case Phase::OpenChest:
    case Phase::WaitChestOpen: return "自动制图 " + progress + " · 静默打开箱子";
    case Phase::StoreMap:
    case Phase::WaitStoreConfirm: return "自动制图 " + progress + " · 存入已绘制地图";
    case Phase::CloseChest:
    case Phase::WaitChestClosed: return "自动制图 " + progress + " · 关闭箱子";
    case Phase::Complete: return "像素画与地图存箱已完成（共 " + std::to_string(plan.tiles.size()) + " 张地图）";
    case Phase::Failed: return errorText.empty() ? "自动制图存箱失败" : errorText;
    default: return "准备自动制图";
    }
}

bool BuildingMapMaker::tickAnvil(Startup& startup, void* player, uint64_t worldRev,
    std::chrono::steady_clock::time_point now) {
    const std::array<int32_t, 3> anvilPos = anvilPositionFor(cursor);
    switch (phase) {
    case Phase::OpenAnvil: {
        if (startup.inventoryPort.anvil(worldRev) && startup.containerScenes.heldAnvil()) {
            phase = Phase::PutAnvilMap;
            return true;
        }
        const chest::Location loc{anvilPos, std::nullopt};
        if (!startup.containerScenes.arm(worldRev, loc, player, startup.inventoryPort,
                ContainerScenes::anvilContainerType)) {
            if (now >= deadline) failLocked(&startup, "无法静默拦截铁砧界面");
            return true;
        }
        containerArmed = true;
        if (!submitOpenChest(startup, player, worldRev, anvilPos, actionHandle)) {
            startup.containerScenes.retire(false);
            containerArmed = false;
            return true;
        }
        deadline = now + anvilStepTimeout;
        phase = Phase::WaitAnvilOpen;
        return true;
    }
    case Phase::WaitAnvilOpen: {
        const auto open = startup.inventoryPort.anvil(worldRev);
        if (open && open->position == anvilPos && startup.containerScenes.heldAnvil()) {
            actionHandle.reset();
            phase = Phase::PutAnvilMap;
            return true;
        }
        if (actionHandle) {
            const PlayerActions::Result state = actionHandle->status();
            if (isWaitingForSender(state) && now < deadline) {
                submitOpenChest(startup, player, worldRev, anvilPos, actionHandle);
                return true;
            }
        }
        if (now >= deadline) failLocked(&startup, "静默打开铁砧超时");
        return true;
    }
    case Phase::PutAnvilMap: {
        if (filledMapSlot < 0 || filledMapSlot >= 36) {
            failLocked(&startup, "待改名地图槽位无效");
            return true;
        }
        const auto srcSlot = startup.inventoryReader.transactionSlot(player,
            {InventoryTransactions::Position::playerInventory, static_cast<uint16_t>(filledMapSlot)});
        if (!srcSlot || srcSlot->count != 1 || srcSlot->stackId <= 0) {
            failLocked(&startup, "背包中找不到待改名的单张地图");
            return true;
        }
        const Json inv = startup.inventoryReader.capture(player);
        filledCountsBeforeRename = countFilledMaps(inv.get());
        startup.inventoryPort.clearAnvilInput();
        if (!startup.inventoryPort.sendAnvilInput(player, worldRev, static_cast<uint16_t>(filledMapSlot), 1, srcSlot->stackId)) {
            if (now >= deadline) failLocked(&startup, "发送地图放入铁砧请求失败");
            return true;
        }
        deadline = now + anvilStepTimeout;
        phase = Phase::WaitAnvilInput;
        return true;
    }
    case Phase::WaitAnvilInput: {
        const auto state = startup.inventoryPort.anvilInputState(worldRev);
        if (state == InventoryTransactionPort::AnvilInputState::Rejected) {
            failLocked(&startup, "服务端拒绝将地图放入铁砧");
            return true;
        }
        if (state == InventoryTransactionPort::AnvilInputState::Accepted &&
            startup.containerScenes.anvilInputOccupied(startup.inventoryReader)) {
            phase = Phase::RenameAnvilMap;
            return true;
        }
        if (now >= deadline) failLocked(&startup, "等待地图进入铁砧超时");
        return true;
    }
    case Phase::RenameAnvilMap: {
        const std::string title = formatMapTileName(plan.tiles[cursor], plan);
        if (!startup.containerScenes.renameHeldAnvil(title)) {
            failLocked(&startup, "静默设置铁砧名称失败");
            return true;
        }
        waitUntil = now + anvilRenameSettle;
        phase = Phase::WaitAnvilRename;
        return true;
    }
    case Phase::WaitAnvilRename:
        if (now >= waitUntil) phase = Phase::TakeAnvilResult;
        return true;
    case Phase::TakeAnvilResult:
        if (!startup.containerScenes.takeHeldAnvilResult()) {
            failLocked(&startup, "静默触发铁砧改名产出失败");
            return true;
        }
        deadline = now + anvilStepTimeout;
        phase = Phase::WaitAnvilResult;
        return true;
    case Phase::WaitAnvilResult: {
        const bool inputEmpty = !startup.containerScenes.anvilInputOccupied(startup.inventoryReader);
        if (inputEmpty) {
            const Json inv = startup.inventoryReader.capture(player);
            const std::array<int, 36> counts = countFilledMaps(inv.get());
            for (int i = 0; i < 36; ++i) {
                if (counts[static_cast<size_t>(i)] > filledCountsBeforeRename[static_cast<size_t>(i)] ||
                    (i == filledMapSlot && counts[static_cast<size_t>(i)] > 0)) {
                    filledMapSlot = i;
                    phase = Phase::CloseAnvil;
                    return true;
                }
            }
        }
        if (now >= deadline) failLocked(&startup, "铁砧静默改名超时（请确认处于创造模式或拥有足够经验）");
        return true;
    }
    case Phase::CloseAnvil:
        startup.inventoryPort.clearAnvilInput();
        if (containerArmed) {
            startup.containerScenes.retire(true);
            containerArmed = false;
        }
        deadline = now + anvilStepTimeout;
        phase = Phase::WaitAnvilClosed;
        return true;
    case Phase::WaitAnvilClosed:
        if (!startup.inventoryPort.anvil(worldRev) && !startup.containerScenes.heldAnvil()) {
            deadline = now + anvilStepTimeout;
            phase = Phase::OpenChest;
            return true;
        }
        if (now >= deadline) failLocked(&startup, "关闭静默铁砧超时");
        return true;
    default:
        return false;
    }
}

} // namespace infinite::game
