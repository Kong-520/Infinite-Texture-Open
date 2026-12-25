#include "game/LooseTextureIndex.h"
#include "game/ResourceReloadState.h"
#include "game/ResourceStack.h"
#include "game/generated/Layout.h"
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace infinite;
using namespace infinite::game;

namespace {
int checks = 0;
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
    ++checks;
}

void writeFile(const std::filesystem::path& path, const char* body) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << body;
}

struct FakeLocation {
    uint32_t filesystem = 0;
    uint32_t pad = 0;
    EngineString path{};
    explicit FakeLocation(uint32_t fs, std::string_view text) : filesystem(fs) {
        if (text.size() <= 22) {
            path.bytes[0] = static_cast<unsigned char>(text.size() << 1);
            std::memcpy(path.bytes.data() + 1, text.data(), text.size());
        } else {
            const uint64_t cap = text.size() | 1ULL;
            std::memcpy(path.bytes.data(), &cap, 8);
            const uint64_t len = text.size();
            std::memcpy(path.bytes.data() + 8, &len, 8);
            const char* ptr = text.data();
            std::memcpy(path.bytes.data() + 16, &ptr, 8);
        }
    }
};

void testLooseIndexAndUiProtection() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "infinite_loose_ui_test";
    std::filesystem::remove_all(dir);
    writeFile(dir / "textures/ui/custom_override.png", "owned");
    writeFile(dir / "textures/blocks/stone.png", "owned");
    const std::optional<LooseTextureIndex> idx = LooseTextureIndex::scan(dir);
    check(idx.has_value(), "LooseTextureIndex scans pack");
    check(idx->contains("textures/ui/custom_override.png"), "Owned UI override detected");
    check(!idx->missing("textures/ui/custom_override.png"), "Owned UI override not missing");
    check(!idx->contains("textures/ui/bujidao_widget.png"), "Server UI widget absent in owned pack");
    check(idx->missing("textures/ui/bujidao_widget.png"), "Server UI widget missing in owned pack");
    check(!idx->contains("invalid_path"), "Invalid path rejected");

    resource_reload::RetainedTextures retained;
    int uiGroup = 0;
    int foreignGroup = 0;
    retained.groups = {nullptr, &uiGroup};
    retained.protectedUiPaths = {"textures/ui/bujidao_widget.png"};

    FakeLocation rawLoc(2, "textures/blocks/stone.png");
    check(retained.protects(&uiGroup, &rawLoc), "Dynamic filesystem==2 texture always protected");
    FakeLocation bujidaoLoc(0, "textures/ui/bujidao_widget.png");
    check(retained.protects(&uiGroup, &bujidaoLoc), "Unoverridden Bujidao UI widget protected");
    FakeLocation overrideLoc(0, "textures/ui/custom_override.png");
    check(!retained.protects(&uiGroup, &overrideLoc), "Owned UI override NOT protected so reload updates it");
    check(!retained.protects(&foreignGroup, &bujidaoLoc), "Foreign texture group not protected");

    FakeLocation longUiLoc(0, "textures/ui/very_long_server_widget_name_from_bujidao_hud.png");
    retained.protectedUiPaths.push_back("textures/ui/very_long_server_widget_name_from_bujidao_hud.png");
    std::sort(retained.protectedUiPaths.begin(), retained.protectedUiPaths.end());
    check(retained.protects(&uiGroup, &longUiLoc), "Long UI widget path protected");
    std::filesystem::remove_all(dir);
}

void testPackExclusions() {
    auth::Session session("", "", "", 0);
    ResourceSource source("/data/user/0/com.netease.x19", session);
    ResourceStack stack(source);
    stack.setExclusions({
        "path:/data/data/com.netease.x19/files/games/com.netease/resource_packs/update_a/",
        "uuid:AAAAAAAA-BBBB-CCCC-DDDD-EEEEEEEEEEEE",
        "uuid:0575c61f-a5da-4b7f-9961-ffda2908861e"
    }, true);
    const Json status = stack.exclusionsStatus();
    check(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(status.get(), "blockNetworkPacks")),
        "blockNetworkPacks persisted");
    check(stack.isExcludedGlobalUuid("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"),
        "Excluded UUID normalized to lowercase");
    check(!stack.isExcludedGlobalUuid("0575c61f-a5da-4b7f-9961-ffda2908861e"),
        "Vanilla pack UUID can never be excluded");
}
} // namespace

namespace infinite::game {
ResourceSource::ResourceSource(std::string dataDirectory, auth::Session& session)
    : root(std::move(dataDirectory) + "/infinitecz_resources"), authentication(session) {}
}

int main() {
    testLooseIndexAndUiProtection();
    testPackExclusions();
    std::cout << "PASS " << checks << " resource pack control and Bujidao UI preservation checks\n";
}
