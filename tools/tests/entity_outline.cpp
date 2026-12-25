#include "game/ActorModelCapture.h"
#include "game/EntityOutline.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace infinite;
using namespace infinite::game;

namespace {

bool approx(float a, float b) {
    return std::fabs(a - b) < 1e-4f;
}

std::array<float, 16> identityMatrix() {
    return {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
}

std::array<float, 16> translateMatrix(float tx, float ty, float tz) {
    std::array<float, 16> m = identityMatrix();
    m[12] = tx;
    m[13] = ty;
    m[14] = tz;
    return m;
}

void writeField(std::vector<unsigned char>& buffer, size_t offset, const void* src, size_t bytes) {
    assert(offset + bytes <= buffer.size());
    std::memcpy(buffer.data() + offset, src, bytes);
}

void testEntityOutlineState() {
    EntityOutline outline;
    const Json initial = outline.status(true);
    assert(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "enabled")));
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "ready")));
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(initial.get(), "throughWalls")));
    assert(integerField(initial.get(), "lineWidth") == 2);
    assert(integerField(initial.get(), "glowPercent") == 100);
    assert(stringField(initial.get(), "color") == "#FFFFFF");
    assert(integerField(initial.get(), "entities") == 0);
    assert(integerField(initial.get(), "triangles") == 0);

    bool rejectedUnavailable = false;
    try { outline.setEnabled(false, true); }
    catch (const Error& error) { rejectedUnavailable = (error.code == "feature_unavailable"); }
    assert(rejectedUnavailable);

    outline.setEnabled(true, true);
    assert(outline.enabled());
    outline.recordStats(3, 144);
    const Json activeStatus = outline.status(true);
    assert(integerField(activeStatus.get(), "entities") == 3);
    assert(integerField(activeStatus.get(), "triangles") == 144);

    outline.leave();
    const Json left = outline.status(true);
    assert(outline.enabled());
    assert(integerField(left.get(), "entities") == 0);
    assert(integerField(left.get(), "triangles") == 0);

    outline.recordStats(2, 96);
    outline.reset(false);
    assert(outline.enabled());
    assert(integerField(outline.status(true).get(), "entities") == 0);

    outline.recordStats(2, 96);
    outline.reset(true);
    assert(!outline.enabled());
    assert(integerField(outline.status(true).get(), "triangles") == 0);

    const Json schema = EntityOutline::schema();
    assert(cJSON_IsArray(schema.get()) && cJSON_GetArraySize(schema.get()) == 4);

    Json cfg = parse(R"({"throughWalls":false,"lineWidth":4,"glowPercent":150,"color":"#ff8800"})");
    const Json updated = outline.configure(true, *cfg);
    assert(!outline.throughWalls());
    assert(integerField(updated.get(), "lineWidth") == 4);
    assert(integerField(updated.get(), "glowPercent") == 150);
    assert(stringField(updated.get(), "color") == "#FF8800");
    const EntityOutline::Style style = outline.style();
    assert(style.color == 0xffff8800U && style.lineWidth == 4.0f && approx(style.glow, 1.5f) && !style.throughWalls);

    outline.setEnabled(true, true);
    outline.failed(Error("render_outline", "gpu_error"));
    assert(!outline.enabled());
    assert(stringField(outline.status(true).get(), "reason") == "gpu_error");

    for (const char* bad : {R"({"lineWidth":0})", R"({"lineWidth":6})", R"({"glowPercent":-1})", R"({"glowPercent":201})", R"({"color":"36C8FF"})", R"({"color":"#ZZZZZZ"})"}) {
        Json badJson = parse(bad);
        bool rejected = false;
        try { outline.configure(true, *badJson); }
        catch (const Error& error) { rejected = (error.code == "invalid_argument"); }
        assert(rejected);
    }
}

void testActorModelGeometry() {
    // Column-major matrix multiplication: translate(10, 20, 30) * translate(1, 2, 3) = translate(11, 22, 33).
    const std::array<float, 16> a = translateMatrix(10.0f, 20.0f, 30.0f);
    const std::array<float, 16> b = translateMatrix(1.0f, 2.0f, 3.0f);
    const std::array<float, 16> ab = ActorModelCapture::multiplyColumnMajor(a.data(), b.data());
    assert(approx(ab[12], 11.0f) && approx(ab[13], 22.0f) && approx(ab[14], 33.0f) && approx(ab[15], 1.0f));

    // Active bone matrix detection skips zeroed and non-finite matrices.
    const std::array<float, 16> zero{};
    assert(!ActorModelCapture::activeBoneMatrix(zero.data()));
    std::array<float, 16> nanMat = identityMatrix();
    nanMat[5] = std::numeric_limits<float>::quiet_NaN();
    assert(!ActorModelCapture::activeBoneMatrix(nanMat.data()));
    assert(ActorModelCapture::activeBoneMatrix(ab.data()));

    // Synthetic 3.10.5 ModelPart containing 1 cube (1 quad) and 1 indexed poly quad.
    std::vector<unsigned char> quad(0x68, 0);
    const float qv[4][3] = {
        {0.0f, 0.0f, 0.0f},
        {1.0f, 0.0f, 0.0f},
        {1.0f, 2.0f, 0.0f},
        {0.0f, 2.0f, 0.0f}
    };
    const size_t qOffsets[4] = {0x00, 0x14, 0x28, 0x3c};
    for (size_t i = 0; i < 4; ++i) {
        writeField(quad, qOffsets[i], qv[i], sizeof(qv[i]));
    }

    std::vector<unsigned char> cube(0x118, 0);
    const unsigned char* quadBegin = quad.data();
    const unsigned char* quadEnd = quad.data() + quad.size();
    writeField(cube, 0x30, &quadBegin, sizeof(quadBegin));
    writeField(cube, 0x38, &quadEnd, sizeof(quadEnd));

    std::vector<unsigned char> polyPos(4 * 0x0c, 0);
    const float pv[4][3] = {
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, 2.0f},
        {0.0f, 3.0f, 2.0f},
        {0.0f, 3.0f, 1.0f}
    };
    for (size_t i = 0; i < 4; ++i) {
        writeField(polyPos, i * 0x0c, pv[i], sizeof(pv[i]));
    }

    std::vector<unsigned char> polyQuad(0x30, 0);
    const uint32_t indices[4] = {0, 1, 2, 3};
    const size_t pOffsets[4] = {0x00, 0x0c, 0x18, 0x24};
    for (size_t i = 0; i < 4; ++i) {
        writeField(polyQuad, pOffsets[i], &indices[i], sizeof(uint32_t));
    }

    std::vector<unsigned char> bone(0x1b0, 0);
    const unsigned char* cubeBegin = cube.data();
    const unsigned char* cubeEnd = cube.data() + cube.size();
    const unsigned char* posBegin = polyPos.data();
    const unsigned char* posEnd = polyPos.data() + polyPos.size();
    const unsigned char* polyBegin = polyQuad.data();
    const unsigned char* polyEnd = polyQuad.data() + polyQuad.size();
    const float uvScale = 1.0f;
    writeField(bone, 0xc8, &cubeBegin, sizeof(cubeBegin));
    writeField(bone, 0xd0, &cubeEnd, sizeof(cubeEnd));
    writeField(bone, 0xf8, &posBegin, sizeof(posBegin));
    writeField(bone, 0x100, &posEnd, sizeof(posEnd));
    writeField(bone, 0x158, &polyBegin, sizeof(polyBegin));
    writeField(bone, 0x160, &polyEnd, sizeof(polyEnd));
    writeField(bone, 0x198, &uvScale, sizeof(uvScale));
    writeField(bone, 0x19c, &uvScale, sizeof(uvScale));

    std::vector<render::ModelTriangle> tris;
    ActorModelCapture::appendBoneGeometry(bone.data(), ab, 7, tris, 1024, nullptr, 0, 42u);
    assert(tris.size() == 4);
    assert(tris[0].entityId == 7 && tris[3].entityId == 7 && tris[0].skinTexture == 42u);
    assert(approx(tris[0].a[0], 11.0f) && approx(tris[0].a[1], 22.0f) && approx(tris[0].a[2], 33.0f));
    assert(approx(tris[0].c[0], 12.0f) && approx(tris[0].c[1], 24.0f) && approx(tris[0].c[2], 33.0f));
    assert(approx(tris[2].b[0], 11.0f) && approx(tris[2].b[1], 22.0f) && approx(tris[2].b[2], 35.0f));

    // Triangle limit enforcement.
    std::vector<render::ModelTriangle> capped;
    ActorModelCapture::appendBoneGeometry(bone.data(), ab, 3, capped, 2);
    assert(capped.size() == 2);
}

} // namespace

int main() {
    testEntityOutlineState();
    testActorModelGeometry();
}
