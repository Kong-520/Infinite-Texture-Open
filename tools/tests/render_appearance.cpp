#include "services/RenderAppearance.h"
#include <cassert>
#include <cmath>

using namespace infinite;

int main() {
    RenderAppearance appearance;
    Json initial = appearance.status();
    assert(appearance.scalePercent("playerRender") == 100);
    assert(appearance.scalePercent("tool") == 100);
    RenderAppearance::Value value = appearance.applied(RenderAppearance::Effect::PlayerRender);
    assert(std::abs(value.scale - 1.0) < 1e-9 && value.color == 0xffffffU);

    Json settings = object();
    cJSON_AddNumberToObject(settings.get(), "playerScale", 100);
    cJSON_AddNumberToObject(settings.get(), "playerGlow", 100);
    setString(settings.get(), "playerColor", "#112233");
    cJSON_AddNumberToObject(settings.get(), "toolScale", 100);
    cJSON_AddNumberToObject(settings.get(), "toolGlow", 100);
    setString(settings.get(), "toolColor", "#445566");
    Json configured = appearance.configure(*settings.get());
    assert(cJSON_GetObjectItemCaseSensitive(configured.get(), "playerScale")->valueint == 100);

    Json scale = appearance.configureScale("player", 150.0);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(scale.get(), "accepted")));
    assert(appearance.scalePercent("playerRender") == 150);
    Json style = appearance.configureStyle("tool", "0A0B0C", 125.0);
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(style.get(), "accepted")));
    value = appearance.applied(RenderAppearance::Effect::ToolGlow);
    assert(value.scale == 1.0 && value.glow == 1.25 && value.color == 0x0a0b0cU);
    Json toolStyle = appearance.style("toolGlow");
    assert(std::string(stringField(toolStyle.get(), "color")) == "#0A0B0C");
    assert(cJSON_GetObjectItemCaseSensitive(toolStyle.get(), "glowPercent")->valuedouble == 125.0);

    bool rejected = false;
    try { appearance.configureScale("unknown", 100.0); }
    catch (const Error& error) { rejected = error.code == "invalid_argument"; }
    assert(rejected);
    rejected = false;
    try { appearance.configureStyle("tool", "xyz", 100.0); }
    catch (const Error& error) { rejected = error.code == "invalid_argument"; }
    assert(rejected);

    // Per-feature effect schema, status, partial/full patch and atomic validation.
    Json playerSchema(cJSON_CreateArray(), cJSON_Delete);
    RenderAppearance::appendEffectSchema(*playerSchema, RenderAppearance::Effect::PlayerRender);
    assert(cJSON_GetArraySize(playerSchema.get()) == 3);
    assert(std::string(stringField(cJSON_GetArrayItem(playerSchema.get(), 2), "type")) == "color");
    assert(std::string(stringField(cJSON_GetArrayItem(playerSchema.get(), 2), "default")) == "#FFFFFF");

    Json patchReq = parse(R"({"scalePercent":175,"glowPercent":80,"color":"#ff5cd6"})");
    const RenderAppearance::EffectPatch patch = RenderAppearance::parseEffect(*patchReq);
    assert(patch.scale && *patch.scale == 175 && patch.glow && *patch.glow == 80.0 && patch.color && *patch.color == 0xff5cd6U);
    appearance.applyEffect(RenderAppearance::Effect::PlayerRender, patch);
    Json playerStatus = object();
    appearance.appendEffectStatus(*playerStatus, RenderAppearance::Effect::PlayerRender);
    assert(integerField(playerStatus.get(), "scalePercent") == 175);
    assert(cJSON_GetObjectItemCaseSensitive(playerStatus.get(), "glowPercent")->valuedouble == 80.0);
    assert(std::string(stringField(playerStatus.get(), "color")) == "#FF5CD6");

    // Partial request without style fields is a clean no-op (keeps legacy configurePlayerRenderLayers working).
    Json legacyOnly = parse(R"({"fill":0.3,"wave":0.2,"haloRadius":2.0})");
    const RenderAppearance::EffectPatch emptyPatch = RenderAppearance::parseEffect(*legacyOnly);
    assert(!emptyPatch.scale && !emptyPatch.glow && !emptyPatch.color);
    appearance.applyEffect(RenderAppearance::Effect::PlayerRender, emptyPatch);
    assert(appearance.scalePercent("playerRender") == 175);

    for (const char* bad : {R"({"scalePercent":10})", R"({"scalePercent":100.5})", R"({"glowPercent":250})", R"({"color":"#GG0000"})"}) {
        Json badJson = parse(bad);
        bool badRejected = false;
        try { (void)RenderAppearance::parseEffect(*badJson); }
        catch (const Error& error) { badRejected = error.code == "invalid_argument"; }
        assert(badRejected);
    }
    return 0;
}
