#include "BuildingMapMaker.h"
#include "Startup.h"
#include "services/ChestDiscovery.h"
#include "platform/net/BuildingRpc.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace infinite::game {
namespace {

constexpr int32_t mapTileSize = 128;
constexpr int32_t mapGridOffset = 64;
constexpr size_t slotsPerChest = 27;
constexpr int32_t chestExteriorMargin = 2;
constexpr int32_t chestSpacingZ = 2;
constexpr int32_t tileHoverOffsetY = 16;
constexpr std::chrono::milliseconds chestPlaceSettle{650};
constexpr std::chrono::milliseconds tileLoadSettle{1100};
constexpr std::chrono::milliseconds mapRenderHold{3500};
constexpr std::chrono::milliseconds chestTravelSettle{550};
constexpr std::chrono::seconds stepTimeout{12};

int32_t floorDiv(int32_t a, int32_t b) {
    int32_t q = a / b;
    int32_t r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) --q;
    return q;
}

int32_t tileCoord(int32_t blockCoord) { return floorDiv(blockCoord + mapGridOffset, mapTileSize); }

std::string canonicalItemName(std::string_view id) {
    constexpr std::string_view prefix = "minecraft:";
    std::string out;
    out.reserve(id.size());
    for (unsigned char ch : id) out.push_back(static_cast<char>(std::tolower(ch)));
    if (out.starts_with(prefix)) out.erase(0, prefix.size());
    return out;
}

bool isEmptyMapId(std::string_view id) {
    const std::string name = canonicalItemName(id);
    return name == "empty_map" || name == "emptymap" || name == "empty_locator_map";
}

bool isFilledMapId(std::string_view id) {
    const std::string name = canonicalItemName(id);
    return name == "filled_map" || name == "locator_map" || name == "map";
}

struct InventoryScan {
    int emptyMapSlot = -1;
    std::array<int, 36> filledPerSlot{};
    int firstEmptyHotbarSlot = -1;
    int occupiedSlots = 0;
};

InventoryScan scanPlayerInventory(const cJSON* snapshot) {
    InventoryScan result;
    const cJSON* items = cJSON_GetObjectItemCaseSensitive(snapshot, "items");
    if (!cJSON_IsArray(items)) return result;
    std::array<bool, 9> hotbarOccupied{};
    for (const cJSON* entry = items->child; entry; entry = entry->next) {
        const cJSON* slotField = cJSON_GetObjectItemCaseSensitive(entry, "slot");
        // InventoryReader::item emits the canonical item identifier under "id".
        const cJSON* idField = cJSON_GetObjectItemCaseSensitive(entry, "id");
        const cJSON* countField = cJSON_GetObjectItemCaseSensitive(entry, "count");
        if (!cJSON_IsNumber(slotField) || !cJSON_IsString(idField) || !cJSON_IsNumber(countField)) continue;
        const int slot = slotField->valueint;
        const int count = countField->valueint;
        if (slot < 0 || slot >= 36 || count <= 0) continue;
        ++result.occupiedSlots;
        if (slot < 9) hotbarOccupied[static_cast<size_t>(slot)] = true;
        const std::string_view id(idField->valuestring);
        if (isEmptyMapId(id) && (result.emptyMapSlot < 0 || (slot < 9 && result.emptyMapSlot >= 9))) {
            result.emptyMapSlot = slot;
        }
        if (isFilledMapId(id)) {
            result.filledPerSlot[static_cast<size_t>(slot)] += count;
        }
    }
    for (int i = 0; i < 9; ++i) {
        if (!hotbarOccupied[static_cast<size_t>(i)]) {
            result.firstEmptyHotbarSlot = i;
            break;
        }
    }
    return result;
}

static bool isWaitingForSender(const PlayerActions::Result& state) {
    return state.state == PlayerActions::State::Rejected && state.reason != nullptr &&
        std::string_view(state.reason) == "player_action_sender_unavailable";
}

} // namespace

bool BuildingMapMaker::submitOpenChest(Startup& startup, void* player, uint64_t worldRev,
    const std::array<int32_t, 3>& chestPos, PlayerActions::Handle& out) {
    const uint8_t selected = startup.inventoryReader.selectedHotbar(player);
    const auto held = startup.inventoryReader.transactionSlot(player,
        {InventoryTransactions::Position::playerInventory, selected});
    if (!held) return false;
    PlayerActions::Request req{worldRev, PlayerActions::Kind::Place};
    req.targeting = PlayerActions::Targeting::ExplicitBlock;
    req.block = PlayerActions::Block{chestPos[0], chestPos[1], chestPos[2], 1};
    req.held = PlayerActions::Request::HeldStack{selected, held->stackId};
    out = startup.playerActions.submit(std::move(req));
    return true;
}

BuildingMapMaker::EquipResult BuildingMapMaker::enqueueEquipToHotbar(Startup& startup, void* player,
    const InventoryTransactions::Session& invSession, int sourceSlot, int firstEmptyHotbarSlot) {
    if (sourceSlot < 9) {
        const uint8_t targetHotbar = static_cast<uint8_t>(sourceSlot);
        if (startup.inventoryReader.selectedHotbar(player) == targetHotbar) {
            return {EquipStep::Ready, std::nullopt, sourceSlot};
        }
        // Match NativeHotbarSelection's current userSequence so valid selections are not refused as superseded.
        const auto enq = startup.inventoryTransactions.enqueue(
            invSession, InventoryTransactions::Owner::Building,
            InventoryTransactions::Select{targetHotbar, startup.hotbarSelection.userSequence()});
        if (enq.admission != InventoryTransactions::Admission::Queued || !enq.ticket) return {};
        return {EquipStep::Queued, *enq.ticket, sourceSlot};
    }
    const uint8_t selected = startup.inventoryReader.selectedHotbar(player);
    uint16_t dstHotbar = firstEmptyHotbarSlot >= 0 ? static_cast<uint16_t>(firstEmptyHotbarSlot) : 0;
    // WholeMove and Swap reject destination == selectedHotbar; shift to an adjacent hotbar slot.
    if (dstHotbar == selected) dstHotbar = static_cast<uint16_t>((selected + 1) % 9);
    const auto src = startup.inventoryReader.transactionSlot(player,
        {InventoryTransactions::Position::playerInventory, static_cast<uint16_t>(sourceSlot)});
    const auto dst = startup.inventoryReader.transactionSlot(player,
        {InventoryTransactions::Position::playerInventory, dstHotbar});
    if (!src || !dst) return {};
    const auto kind = dst->count == 0
        ? InventoryTransactions::Transfer::Kind::WholeMove
        : InventoryTransactions::Transfer::Kind::Swap;
    // InventoryTransactions requires quantity == 0 for Swap and source.count for WholeMove.
    const uint16_t qty = kind == InventoryTransactions::Transfer::Kind::Swap ? 0 : src->count;
    const auto enq = startup.inventoryTransactions.enqueue(
        invSession, InventoryTransactions::Owner::Building,
        InventoryTransactions::Transfer{kind, *src, *dst, qty});
    if (enq.admission != InventoryTransactions::Admission::Queued || !enq.ticket) return {};
    return {EquipStep::Queued, *enq.ticket, static_cast<int>(dstHotbar)};
}

std::array<int32_t, 3> BuildingMapMaker::alignOriginToMapGrid(
    const std::array<int32_t, 3>& origin,
    const std::array<int32_t, 3>& localMin) {
    const int32_t alignedMinX = tileCoord(origin[0] + localMin[0]) * mapTileSize - mapGridOffset;
    const int32_t alignedMinZ = tileCoord(origin[2] + localMin[2]) * mapTileSize - mapGridOffset;
    return {alignedMinX - localMin[0], origin[1], alignedMinZ - localMin[2]};
}

BuildingMapMaker::Plan BuildingMapMaker::buildPlan(
    const std::array<int32_t, 3>& worldMin,
    const std::array<int32_t, 3>& worldMax,
    uint64_t worldRev,
    uint64_t authorization) {
    Plan plan;
    plan.worldRev = worldRev;
    plan.authorization = authorization;
    plan.maxY = worldMax[1];
    const int32_t minCol = tileCoord(worldMin[0]);
    const int32_t maxCol = tileCoord(worldMax[0]);
    const int32_t minRow = tileCoord(worldMin[2]);
    const int32_t maxRow = tileCoord(worldMax[2]);
    plan.minCol = minCol;
    plan.minRow = minRow;
    for (int32_t row = minRow; row <= maxRow; ++row) {
        for (int32_t col = minCol; col <= maxCol; ++col) {
            plan.tiles.push_back({col, row});
        }
    }
    return plan;
}

void BuildingMapMaker::arm(Plan nextPlan) {
    std::lock_guard lock(mutex);
    plan = std::move(nextPlan);
    cursor = 0;
    phase = plan.tiles.empty() ? Phase::Idle : Phase::Armed;
    errorText.clear();
    invTicket.reset();
    actionHandle.reset();
    feedbackMutedByMaker = false;
    if (containerArmed) { pendingRetire = true; containerArmed = false; }
}

bool BuildingMapMaker::begin() {
    std::lock_guard lock(mutex);
    if (phase != Phase::Armed || plan.tiles.empty()) return false;
    phase = Phase::PrepareChest;
    cursor = 0;
    errorText.clear();
    return true;
}

void BuildingMapMaker::cancel(Startup* startup) {
    std::lock_guard lock(mutex);
    if (actionHandle) actionHandle->cancel();
    actionHandle.reset();
    if (startup && invTicket) startup->inventoryTransactions.cancel(*invTicket);
    invTicket.reset();
    // ContainerScenes::retire asserts GameUpdate::active(); defer retirement to the next tick.
    if (containerArmed) { pendingRetire = true; containerArmed = false; }
    feedbackMutedByMaker = false;
    phase = Phase::Idle;
    errorText.clear();
}

void BuildingMapMaker::reset() { cancel(nullptr); }

bool BuildingMapMaker::armed() const {
    std::lock_guard lock(mutex);
    return phase == Phase::Armed;
}

bool BuildingMapMaker::active() const {
    std::lock_guard lock(mutex);
    return phase != Phase::Idle && phase != Phase::Armed &&
        phase != Phase::Complete && phase != Phase::Failed;
}

BuildingMapMaker::Status BuildingMapMaker::status() const {
    std::lock_guard lock(mutex);
    Status out;
    out.active = phase != Phase::Idle && phase != Phase::Armed &&
        phase != Phase::Complete && phase != Phase::Failed;
    out.finished = phase == Phase::Complete;
    out.failed = phase == Phase::Failed;
    out.completedTiles = cursor;
    out.totalTiles = plan.tiles.size();
    out.stageDetail = stageTextLocked();
    out.error = errorText;
    return out;
}

std::array<int32_t, 3> BuildingMapMaker::chestPositionFor(size_t tileIndex) const {
    const int32_t chestIdx = static_cast<int32_t>(tileIndex / slotsPerChest);
    const int32_t x = plan.minCol * mapTileSize - mapGridOffset - chestExteriorMargin;
    const int32_t y = plan.maxY + 1;
    const int32_t z = plan.minRow * mapTileSize - mapGridOffset + chestIdx * chestSpacingZ;
    return {x, y, z};
}

std::array<int32_t, 3> BuildingMapMaker::standPositionFor(size_t tileIndex) const {
    const auto chest = chestPositionFor(tileIndex);
    return {chest[0] - 2, chest[1], chest[2]};
}

bool BuildingMapMaker::sendCommands(Startup& startup, void* player, uint64_t worldRev,
    const std::optional<uint64_t>& connection, uint64_t authorization,
    std::span<const std::string> batch) {
    if (!startup.inventoryPort.native.hasSender()) return false;
    const std::string uuid = std::string(net::buildingUuidPrefix) + "map_" + std::to_string(++commandSeq);
    return startup.buildingRpc.send(player, batch, uuid,
        [&](size_t, const std::function<void()>& transmit) {
            bool sent = false;
            try {
                startup.authentication.publishResources(authorization, [&] {
                    if (!startup.visibleWorld || startup.worlds.revision() != worldRev ||
                        startup.worlds.connectionGeneration(worldRev) != connection) return;
                    transmit();
                    sent = true;
                });
            } catch (const Error& error) {
                if (error.code != "auth_required" && error.code != "auth_capability" && error.code != "auth_changed") throw;
            }
            return sent;
        });
}

void BuildingMapMaker::failLocked(Startup* startup, std::string reason) {
    if (actionHandle) actionHandle->cancel();
    actionHandle.reset();
    if (startup && invTicket) startup->inventoryTransactions.cancel(*invTicket);
    invTicket.reset();
    if (startup) startup->inventoryPort.clearAnvilInput();
    if (containerArmed) {
        if (startup && GameUpdate::active()) startup->containerScenes.retire(true);
        else pendingRetire = true;
        containerArmed = false;
    }
    feedbackMutedByMaker = false;
    errorText = std::move(reason);
    phase = Phase::Failed;
}

void BuildingMapMaker::tick(Startup& startup, void* game,
    const std::optional<BuildingCommands::Scope>& scope,
    bool admitted, uint64_t worldRev,
    const std::optional<uint64_t>& connection) {
    std::lock_guard lock(mutex);
    if (pendingRetire) {
        startup.containerScenes.retire(true);
        pendingRetire = false;
    }
    if (phase == Phase::Idle || phase == Phase::Armed || phase == Phase::Complete || phase == Phase::Failed) return;
    if (!admitted || !scope || !connection || worldRev != plan.worldRev) {
        failLocked(&startup, "世界或授权状态变化，已中断自动制图");
        return;
    }
    void* client = startup.clients.primary(game);
    const std::optional<WorldSession::Snapshot> identity = startup.worlds.snapshot(game);
    if (!client || !identity) return;
    void* player = identity->player;
    const auto now = std::chrono::steady_clock::now();
    const InventoryTransactions::Session invSession{worldRev, *connection};

    switch (phase) {
    case Phase::PrepareChest: {
        if (cursor % slotsPerChest != 0) {
            phase = Phase::TeleportTile;
            return;
        }
        const auto chest = chestPositionFor(cursor);
        const auto anvil = anvilPositionFor(cursor);
        const auto stand = standPositionFor(cursor);
        std::vector<std::string> cmds;
        if (!feedbackMutedByMaker) cmds.push_back("/gamerule sendcommandfeedback false");
        cmds.push_back("/tp @s " + std::to_string(stand[0]) + " " + std::to_string(stand[1]) + " " + std::to_string(stand[2]));
        cmds.push_back("/fill " + std::to_string(stand[0]) + " " + std::to_string(chest[1] - 1) + " " + std::to_string(anvil[2]) +
            " " + std::to_string(chest[0]) + " " + std::to_string(chest[1] - 1) + " " + std::to_string(chest[2]) + " stone");
        cmds.push_back("/setblock " + std::to_string(chest[0]) + " " + std::to_string(chest[1]) + " " + std::to_string(chest[2]) + " chest");
        cmds.push_back("/setblock " + std::to_string(anvil[0]) + " " + std::to_string(anvil[1]) + " " + std::to_string(anvil[2]) + " anvil");
        if (!sendCommands(startup, player, worldRev, connection, plan.authorization, cmds)) return;
        feedbackMutedByMaker = true;
        waitUntil = now + chestPlaceSettle;
        phase = Phase::WaitChestPlaced;
        return;
    }
    case Phase::WaitChestPlaced: if (now >= waitUntil) phase = Phase::TeleportTile; return;
    case Phase::TeleportTile: {
        const Tile& tile = plan.tiles[cursor];
        const int32_t tx = tile.col * mapTileSize;
        const int32_t ty = plan.maxY + tileHoverOffsetY;
        const int32_t tz = tile.row * mapTileSize;
        const Json inv = startup.inventoryReader.capture(player);
        const InventoryScan scan = scanPlayerInventory(inv.get());
        if (scan.emptyMapSlot < 0 && scan.occupiedSlots >= 36) {
            failLocked(&startup, "背包已满，请至少空出 1 格后再自动制图");
            return;
        }
        std::vector<std::string> cmds;
        cmds.push_back("/tp @s " + std::to_string(tx) + " " + std::to_string(ty) + " " + std::to_string(tz));
        if (scan.emptyMapSlot < 0) cmds.push_back("/give @s minecraft:empty_map 1");
        if (!sendCommands(startup, player, worldRev, connection, plan.authorization, cmds)) return;
        waitUntil = now + tileLoadSettle;
        deadline = waitUntil + stepTimeout;
        phase = Phase::WaitTileLoad;
        return;
    }
    case Phase::WaitTileLoad: if (now >= waitUntil) phase = Phase::EquipEmptyMap; return;
    case Phase::EquipEmptyMap: {
        const Json inv = startup.inventoryReader.capture(player);
        const InventoryScan scan = scanPlayerInventory(inv.get());
        if (scan.emptyMapSlot < 0) {
            // Server /give inventory sync can arrive after tileLoadSettle; poll until stepTimeout.
            if (now >= deadline) failLocked(&startup, "背包中未找到空白地图（empty_map）");
            return;
        }
        const EquipResult equip = enqueueEquipToHotbar(startup, player, invSession, scan.emptyMapSlot, scan.firstEmptyHotbarSlot);
        if (equip.step == EquipStep::Ready) {
            filledCountsBefore = scan.filledPerSlot;
            phase = Phase::UseEmptyMap;
            return;
        }
        if (equip.step != EquipStep::Queued) {
            if (now >= deadline) failLocked(&startup, "切换空白地图请求未能入队");
            return;
        }
        invTicket = equip.ticket;
        deadline = now + stepTimeout;
        phase = Phase::WaitEquip;
        return;
    }
    case Phase::WaitEquip:
    case Phase::WaitHoldEquip: {
        const Phase retryPhase = phase == Phase::WaitEquip ? Phase::EquipEmptyMap : Phase::HoldFilledMapEquip;
        const std::string label = phase == Phase::WaitEquip ? "切换空白地图" : "手持已绘制地图";
        if (!invTicket) { phase = retryPhase; return; }
        const auto res = startup.inventoryTransactions.takeResult(*invTicket);
        if (!res) {
            if (now >= deadline) failLocked(&startup, label + "超时");
            return;
        }
        invTicket.reset();
        if (res->state != InventoryTransactions::State::Confirmed && !(res->error == "hotbar_selection_superseded" && now < deadline)) {
            failLocked(&startup, label + "失败：" + res->error);
            return;
        }
        phase = retryPhase;
        return;
    }
    case Phase::UseEmptyMap: {
        const uint8_t selected = startup.inventoryReader.selectedHotbar(player);
        const auto held = startup.inventoryReader.transactionSlot(player,
            {InventoryTransactions::Position::playerInventory, selected});
        if (!held || !startup.nativeBlockUse.ready() || !startup.nativeBlockUse.useAir(player, selected, held->stackId)) {
            if (now >= deadline) failLocked(&startup, "发送使用空白地图请求超时");
            return;
        }
        deadline = now + stepTimeout;
        phase = Phase::WaitFilledMap;
        return;
    }
    case Phase::WaitFilledMap: {
        const Json inv = startup.inventoryReader.capture(player);
        const InventoryScan scan = scanPlayerInventory(inv.get());
        for (int i = 0; i < 36; ++i) {
            if (scan.filledPerSlot[static_cast<size_t>(i)] > filledCountsBefore[static_cast<size_t>(i)]) {
                filledMapSlot = i;
                actionHandle.reset();
                deadline = now + stepTimeout;
                phase = Phase::HoldFilledMapEquip;
                return;
            }
        }
        if (now >= deadline) failLocked(&startup, "使用空白地图后未检测到已绘制地图");
        return;
    }
    case Phase::HoldFilledMapEquip: {
        // Bedrock only paints a filled_map while it is actively held in hand; equip it before counting mapRenderHold.
        const Json inv = startup.inventoryReader.capture(player);
        const InventoryScan scan = scanPlayerInventory(inv.get());
        const EquipResult equip = enqueueEquipToHotbar(startup, player, invSession, filledMapSlot, scan.firstEmptyHotbarSlot);
        if (equip.step == EquipStep::Ready) {
            waitUntil = now + mapRenderHold;
            phase = Phase::HoldFilledMap;
            return;
        }
        if (equip.step != EquipStep::Queued) {
            if (now >= deadline) failLocked(&startup, "切换空白地图请求未能入队");
            return;
        }
        filledMapSlot = equip.nextSlot;
        invTicket = equip.ticket;
        deadline = now + stepTimeout;
        phase = Phase::WaitHoldEquip;
        return;
    }
    case Phase::HoldFilledMap: if (now >= waitUntil) phase = Phase::TeleportChest; return;
    case Phase::TeleportChest: {
        const auto stand = standPositionFor(cursor);
        // Ensure 1 XP level per tile so anvil rename succeeds in Survival as well as Creative.
        const std::array<std::string, 2> cmds{
            "/tp @s " + std::to_string(stand[0]) + " " + std::to_string(stand[1]) + " " + std::to_string(stand[2]),
            "/xp 1L @s"
        };
        if (!sendCommands(startup, player, worldRev, connection, plan.authorization, cmds)) return;
        waitUntil = now + chestTravelSettle;
        phase = Phase::WaitAtChest;
        return;
    }
    case Phase::WaitAtChest:
        if (now >= waitUntil) {
            deadline = now + stepTimeout;
            phase = Phase::OpenAnvil;
        }
        return;

    case Phase::OpenAnvil:
    case Phase::WaitAnvilOpen:
    case Phase::PutAnvilMap:
    case Phase::WaitAnvilInput:
    case Phase::RenameAnvilMap:
    case Phase::WaitAnvilRename:
    case Phase::TakeAnvilResult:
    case Phase::WaitAnvilResult:
    case Phase::CloseAnvil:
    case Phase::WaitAnvilClosed:
        tickAnvil(startup, player, worldRev, now);
        return;

    case Phase::OpenChest: {
        const auto chestPos = chestPositionFor(cursor);
        if (const auto open = startup.inventoryPort.container(worldRev)) {
            if (open->position == chestPos) { phase = Phase::StoreMap; return; }
            if (now >= deadline) failLocked(&startup, "已有其他容器窗口打开");
            return;
        }
        const chest::Location loc{chestPos, std::nullopt};
        if (!startup.containerScenes.arm(worldRev, loc, player, startup.inventoryPort)) return;
        containerArmed = true;
        if (!submitOpenChest(startup, player, worldRev, chestPos, actionHandle)) {
            startup.containerScenes.retire(false);
            containerArmed = false;
            return;
        }
        deadline = now + stepTimeout;
        phase = Phase::WaitChestOpen;
        return;
    }
    case Phase::WaitChestOpen: {
        const auto chestPos = chestPositionFor(cursor);
        const auto open = startup.inventoryPort.container(worldRev);
        if (open && open->position == chestPos) { actionHandle.reset(); phase = Phase::StoreMap; return; }
        if (actionHandle) {
            const PlayerActions::Result state = actionHandle->status();
            // PacketSender is only captured on 20 TPS ticks; resubmit after quiet render frames.
            if (isWaitingForSender(state) && now < deadline) {
                submitOpenChest(startup, player, worldRev, chestPos, actionHandle);
                return;
            }
            const bool done = state.state == PlayerActions::State::Rejected || state.state == PlayerActions::State::Cancelled;
            if (done && now >= deadline) { failLocked(&startup, "静默打开存图箱子失败"); return; }
        }
        if (now >= deadline) failLocked(&startup, "打开存图箱子超时");
        return;
    }
    case Phase::StoreMap: {
        const auto open = startup.inventoryPort.container(worldRev);
        if (!open || open->position != chestPositionFor(cursor)) { failLocked(&startup, "存图箱子窗口已关闭"); return; }
        if (filledMapSlot < 0 || filledMapSlot >= 36) { failLocked(&startup, "地图槽位索引无效"); return; }
        std::optional<InventoryTransactions::Slot> dstSlot;
        const uint16_t preferred = static_cast<uint16_t>(cursor % slotsPerChest);
        const bool visited = startup.inventoryPort.visitContainer(player, worldRev, *open,
            [&](const ContainerReader::Borrowed& model) {
                if (preferred < model.capacity) {
                    const auto slot = startup.inventoryReader.transactionStack(model.slot(preferred), {open->opening, preferred});
                    if (slot && slot->count == 0) { dstSlot = slot; return; }
                }
                for (uint16_t i = 0; i < model.capacity; ++i) {
                    const auto slot = startup.inventoryReader.transactionStack(model.slot(i), {open->opening, i});
                    if (slot && slot->count == 0) { dstSlot = slot; return; }
                }
            });
        if (!visited || !dstSlot) { failLocked(&startup, "存图箱子已满或无法读取槽位"); return; }
        const auto srcSlot = startup.inventoryReader.transactionSlot(player,
            {InventoryTransactions::Position::playerInventory, static_cast<uint16_t>(filledMapSlot)});
        if (!srcSlot || srcSlot->count == 0) { failLocked(&startup, "背包中找不到待存入的地图物品"); return; }
        const auto enq = startup.inventoryTransactions.enqueue(
            invSession, InventoryTransactions::Owner::Building,
            InventoryTransactions::Transfer{InventoryTransactions::Transfer::Kind::Move, *srcSlot, *dstSlot, srcSlot->count});
        if (enq.admission != InventoryTransactions::Admission::Queued || !enq.ticket) {
            if (now >= deadline) failLocked(&startup, "存入地图事务入队失败");
            return;
        }
        invTicket = *enq.ticket;
        deadline = now + stepTimeout;
        phase = Phase::WaitStoreConfirm;
        return;
    }
    case Phase::WaitStoreConfirm: {
        if (!invTicket) { phase = Phase::CloseChest; return; }
        const auto res = startup.inventoryTransactions.takeResult(*invTicket);
        if (!res) {
            if (now >= deadline) failLocked(&startup, "存入地图至箱子超时");
            return;
        }
        invTicket.reset();
        if (res->state != InventoryTransactions::State::Confirmed) {
            const std::string detail = !res->error.empty() ? res->error
                : (res->state == InventoryTransactions::State::Ambiguous ? "readback_timeout" : "rejected");
            failLocked(&startup, "存入地图至箱子失败：" + detail);
            return;
        }
        phase = Phase::CloseChest;
        return;
    }
    case Phase::CloseChest: {
        if (containerArmed) {
            startup.containerScenes.retire(true);
            containerArmed = false;
        } else {
            const chest::Location loc{chestPositionFor(cursor), std::nullopt};
            startup.containerScenes.pop(client, player, loc);
        }
        deadline = now + stepTimeout;
        phase = Phase::WaitChestClosed;
        return;
    }
    case Phase::WaitChestClosed: {
        if (startup.inventoryPort.container(worldRev)) {
            if (now >= deadline) failLocked(&startup, "关闭存图箱子超时");
            return;
        }
        ++cursor;
        if (cursor >= plan.tiles.size()) {
            if (feedbackMutedByMaker) {
                static const std::array<std::string, 1> kRestore{"/gamerule sendcommandfeedback true"};
                sendCommands(startup, player, worldRev, connection, plan.authorization, kRestore);
                feedbackMutedByMaker = false;
            }
            phase = Phase::Complete;
        } else {
            phase = Phase::PrepareChest;
        }
        return;
    }
    default:
        return;
    }
}

} // namespace infinite::game
