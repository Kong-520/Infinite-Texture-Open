#include "render/WorldBatch.h"
#include "services/HeartTrail.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <cassert>
#include <iostream>

using namespace infinite;
using namespace infinite::render;
using View = game::CameraSnapshot::View;

namespace {
using Pixel = std::array<uint8_t, 4>;
constexpr int side = 320;
constexpr WorldBatch::Viewport viewport{20, 32, 240, 160};
constexpr int centerX = viewport[0] + viewport[2] / 2;
constexpr int centerY = viewport[1] + viewport[3] / 2;
constexpr View identity{{}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
constexpr Primitive fill{{-0.75, -0.75, -0.5, 0.75, -0.75, -0.5, 0, 0.75, -0.5}, 0xff204060, 1, true};
constexpr Primitive stroke{{-0.75, 0, 0, 0.75, 0, 0}, 0x8000ff00, 6, false};

GLint state(GLenum key) {
    GLint value;
    glGetIntegerv(key, &value);
    return value;
}

void clear(float depth) {
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_RASTERIZER_DISCARD);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClearDepthf(depth);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearDepthf(1);
}

void pixel(int dx, int dy, Pixel expected) {
    Pixel actual{};
    glReadPixels(centerX + dx, centerY + dy, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, actual.data());
    assert(glGetError() == GL_NO_ERROR);
    assert(actual == expected);
}

void checkState(WorldBatch& batch) {
    clear(0.5f);
    GLuint vao, buffer, sampler, texture, framebuffer;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &buffer);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glGenSamplers(1, &sampler);
    glBindSampler(0, sampler);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glActiveTexture(GL_TEXTURE3);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    glDepthFunc(GL_NEVER);
    glEnable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_RASTERIZER_DISCARD);
    glDisable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT);
    glBlendFuncSeparate(GL_ONE, GL_SRC_COLOR, GL_ZERO, GL_DST_ALPHA);
    glColorMask(GL_TRUE, GL_FALSE, GL_TRUE, GL_FALSE);
    assert(glGetError() == GL_NO_ERROR);
    batch.drawGeometry(identity, {fill, stroke}, viewport);
    assert(glGetError() == GL_NO_ERROR);
    assert(state(GL_CURRENT_PROGRAM) == 0 && state(GL_DRAW_FRAMEBUFFER_BINDING) == 0);
    assert(state(GL_VERTEX_ARRAY_BINDING) == GLint(vao) && state(GL_ARRAY_BUFFER_BINDING) == GLint(buffer));
    assert(state(GL_READ_FRAMEBUFFER_BINDING) == GLint(framebuffer));
    assert(state(GL_ACTIVE_TEXTURE) == GL_TEXTURE3);
    glActiveTexture(GL_TEXTURE0);
    assert(state(GL_SAMPLER_BINDING) == GLint(sampler) && state(GL_TEXTURE_BINDING_2D) == GLint(texture));
    assert(state(GL_DEPTH_FUNC) == GL_NEVER && state(GL_DEPTH_WRITEMASK) == GL_TRUE);
    assert(glIsEnabled(GL_CULL_FACE) && glIsEnabled(GL_SCISSOR_TEST) && glIsEnabled(GL_RASTERIZER_DISCARD));
    assert(!glIsEnabled(GL_BLEND) && !glIsEnabled(GL_DEPTH_TEST));
    assert(state(GL_BLEND_EQUATION_RGB) == GL_FUNC_SUBTRACT && state(GL_BLEND_EQUATION_ALPHA) == GL_FUNC_REVERSE_SUBTRACT);
    assert(state(GL_BLEND_SRC_RGB) == GL_ONE && state(GL_BLEND_DST_RGB) == GL_SRC_COLOR);
    assert(state(GL_BLEND_SRC_ALPHA) == GL_ZERO && state(GL_BLEND_DST_ALPHA) == GL_DST_ALPHA);
    GLboolean mask[4];
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    assert(mask[0] && !mask[1] && mask[2] && !mask[3]);
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteSamplers(1, &sampler);
    glDeleteTextures(1, &texture);
    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &vao);
    // The farther green line must still blend over the nearer triangle at equal scene depth.
    pixel(0, 0, {16, 160, 48, 255});
    pixel(0, 4, {32, 64, 96, 255});
}

void checkTargets(WorldBatch& batch) {
    GLuint target;
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    GLuint colors[2];
    glGenRenderbuffers(2, colors);
    constexpr GLenum attachments[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    for (size_t index = 0; index < std::size(attachments); ++index) {
        glBindRenderbuffer(GL_RENDERBUFFER, colors[index]);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, side, side);
        glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, attachments[index], GL_RENDERBUFFER, colors[index]);
    }
    assert(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    const auto reject = [&](GLsizei outputs, const char* code) {
        glDrawBuffers(outputs, attachments);
        try {
            batch.drawGeometry(identity, {fill}, viewport);
            assert(false);
        } catch (const Error& error) {
            assert(error.code == code);
        }
        assert(state(GL_DRAW_FRAMEBUFFER_BINDING) == GLint(target));
        assert(state(GL_RENDERBUFFER_BINDING) == GLint(colors[1]));
        assert(glGetError() == GL_NO_ERROR);
    };
    reject(2, "render_target");
    reject(1, "render_depth");
    glDeleteRenderbuffers(2, colors);
    glDeleteFramebuffers(1, &target);
}

void checkDepthAndClipping(WorldBatch& batch) {
    clear(0.5f);
    batch.drawGeometry(identity, {stroke, fill}, viewport);
    pixel(0, 0, {32, 64, 96, 255});
    clear(0.5f);
    Primitive behind = stroke;
    behind.points[2] = 0.00005;
    behind.points[5] = 0.00005;
    batch.drawGeometry(identity, {behind}, viewport);
    pixel(0, 0, {});
    clear(0.1f);
    batch.drawGeometry(identity, {fill}, viewport);
    pixel(0, 0, {});
    clear(1);
    Primitive crossing = stroke;
    crossing.points[2] = -2;
    batch.drawGeometry(identity, {crossing}, viewport);
    pixel(-20, 0, {});
    pixel(20, 0, {0, 128, 0, 128});
    clear(1);
    const View perspective{{}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, -1, 0, 0, -0.2f, 0}};
    const Primitive inFront{{-0.2, 0, 1, 0.5, 0, -1}, 0xffff00ff, 4, false};
    batch.drawGeometry(perspective, {inFront}, viewport);
    pixel(-20, 0, {});
    pixel(80, 0, {255, 0, 255, 255});
    clear(1);
    batch.drawGeometry(identity, {}, viewport);
    pixel(0, 0, {});
}

void checkPrecision(WorldBatch& batch) {
    constexpr double world = 25000000.0;
    View view = identity;
    view.eye = {world, -world, world};
    const Primitive line{{world - 0.5, -world, world, world + 0.5, -world, world}, 0xff112233, 6, false};
    clear(1);
    batch.drawGeometry(view, {line}, viewport);
    for (int row = -3; row < 3; ++row) pixel(0, row, {17, 34, 51, 255});
    pixel(0, -4, {});
    pixel(0, 3, {});
    pixel(59, 0, {17, 34, 51, 255});
    pixel(60, 0, {});
    assert(WorldBatch::viewport() == viewport);
}

void checkNightSky(WorldBatch& batch) {
    constexpr View perspective{{}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, -1, 0, 0, -0.2f, 0}};
    const auto coverage = [] {
        std::vector<Pixel> pixels(viewport[2] * viewport[3]);
        glReadPixels(viewport[0], viewport[1], viewport[2], viewport[3], GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        size_t visible = 0;
        for (const Pixel& sample : pixels) {
            assert(sample[3] == 0);
            if (sample[0] || sample[1] || sample[2]) ++visible;
        }
        return visible;
    };
    clear(1);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_GREATER);
    glDisable(GL_BLEND);
    batch.drawNightSky(perspective, 1, 1.0f, 0);
    assert(!glIsEnabled(GL_DEPTH_TEST) && !glIsEnabled(GL_BLEND));
    assert(state(GL_DEPTH_FUNC) == GL_GREATER && state(GL_DEPTH_WRITEMASK) == GL_TRUE);
    assert(state(GL_CURRENT_PROGRAM) == 0 && state(GL_VERTEX_ARRAY_BINDING) == 0);
    assert(coverage() > 0);
    pixel(0, -20, {});
    clear(0.5f);
    batch.drawNightSky(perspective, 1, 1.0f, 0);
    assert(coverage() == 0);
    clear(1);
    batch.drawNightSky(perspective, 1, 0.0f, 0);
    assert(coverage() == 0);
}

void checkHeartTrail(WorldBatch& batch) {
    using namespace std::chrono_literals;
    HeartTrail trail;
    trail.setEnabled(true);
    const HeartTrail::Clock::time_point now = HeartTrail::Clock::now();
    constexpr uint64_t world = 1, elsewhere = 2;
    const int player = 1, replacement = 2;
    trail.observe(world, &player, {0, 0, 0}, now);
    trail.observe(world, &player, {0, 1, 0}, now + 30ms);
    std::vector<Primitive> triangles;
    trail.append(world, identity.matrix, now + 30ms, triangles);
    assert(triangles.size() == 10);
    assert(triangles.front().points[1] > 0.15 && triangles.front().points[1] < 0.17);
    assert(triangles.front().color >> 24 < 255);

    const int x = static_cast<int>(triangles.front().points[0] * viewport[2] / 2);
    const int y = static_cast<int>(triangles.front().points[1] * viewport[3] / 2);
    Pixel sample{};
    clear(1);
    batch.drawGeometry(identity, triangles, viewport);
    glReadPixels(centerX + x, centerY + y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, sample.data());
    assert(glGetError() == GL_NO_ERROR);
    assert(sample[0] > 200 && sample[3] > 200);
    clear(0.1f);
    batch.drawGeometry(identity, triangles, viewport);
    pixel(x, y, {});

    trail.observe(world, &player, {0, 1, 0}, now + 50ms);
    triangles.clear();
    trail.append(world, identity.matrix, now + 50ms, triangles);
    assert(triangles.size() == 20);
    triangles.clear();
    trail.append(elsewhere, identity.matrix, now + 50ms, triangles);
    assert(triangles.empty());
    trail.observe(world, &replacement, {0, 2, 0}, now + 60ms);
    trail.append(world, identity.matrix, now + 60ms, triangles);
    assert(triangles.size() == 10 && triangles.front().points[1] == 2.15);
    triangles.clear();
    trail.append(world, identity.matrix, now + 1860ms, triangles);
    assert(triangles.empty());
    trail.leave();
    trail.append(world, identity.matrix, now + 60ms, triangles);
    assert(triangles.empty());
}

void checkGrid(WorldBatch& batch) {
    const View top{{8, 8, 8}, {0.025, 0, 0, 0, 0.009, 0.003, 0.025, 0, 0, 0.025, 0, 0, 0, 0, 0, 1}};
    const View wall{{8, 8, 8}, {0.025, 0, 0, 0, 0, 0.025, 0, 0, 0, 0, 0.025, 0, 0, 0, 0, 1}};
    const auto coverage = [&](ChunkGrid::Mode mode, const View& view, float depth) {
        clear(depth);
        const ChunkGrid::Frame grid{{0, 0, 0}, 1, 1, ChunkGrid::Clock::now(), mode};
        batch.draw(view, grid, *WorldBatch::viewport());
        std::vector<Pixel> pixels(side * side);
        glReadPixels(0, 0, side, side, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        assert(glGetError() == GL_NO_ERROR);
        size_t count = 0;
        for (const Pixel& value : pixels) {
            if (value[3]) ++count;
        }
        return count;
    };
    assert(coverage(ChunkGrid::Mode::Surface, top, 1) == 0);
    assert(coverage(ChunkGrid::Mode::Surface, wall, 0.5f) == 0);
    const size_t ground = coverage(ChunkGrid::Mode::Surface, top, 0.5f);
    assert(ground > 0);
    assert(coverage(ChunkGrid::Mode::Wire, wall, 1) > 0);
    assert(coverage(ChunkGrid::Mode::Both, top, 0.5f) > ground);
    glViewport(0, 0, side, side);
    assert(coverage(ChunkGrid::Mode::Surface, top, 0.5f) > ground);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
}
}

int main() {
    assert(!WorldBatch::viewport());
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24,
        EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint count;
    assert(eglChooseConfig(display, attributes, &config, 1, &count) && count == 1);
    const EGLint dimensions[] = {EGL_WIDTH, side, EGL_HEIGHT, side, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(display, config, dimensions);
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(display, surface, surface, context));
    std::cout << glGetString(GL_VERSION) << "\n";
    glViewport(0, 0, 0, 0);
    assert(!WorldBatch::viewport());
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    assert(WorldBatch::viewport() == viewport);
    WorldBatch batch;
    checkState(batch);
    checkTargets(batch);
    checkDepthAndClipping(batch);
    checkGrid(batch);
    checkPrecision(batch);
    checkNightSky(batch);
    checkHeartTrail(batch);
    EGLContext next = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(display, surface, surface, next));
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    checkPrecision(batch);
    checkGrid(batch);
    checkNightSky(batch);
    assert(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    eglDestroyContext(display, context);
    eglDestroyContext(display, next);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    std::cout << "PASS world geometry, clipping, alpha, depth, grid, night sky, heart trail, GL state and context switch\n";
}
