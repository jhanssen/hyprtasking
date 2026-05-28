// Phase 0 sanity test: allocate an FBO, render into it, free it.
// Not part of the long-term design — verifies the 0.55 APIs we plan to use.

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/helpers/Format.hpp>
#include <hyprland/src/helpers/Monitor.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/types.hpp>
#include <hyprutils/math/Region.hpp>

#include <GLES3/gl3.h>
#include <drm_fourcc.h>

#include <format>
#include <string>

#include "fbo_test.hpp"

std::string ht_fbo_test() {
    using namespace Render;

    const auto MONITOR = Desktop::focusState()->monitor();
    if (!MONITOR)
        return "no focused monitor";

    GL::g_pHyprOpenGL->makeEGLCurrent();

    auto fb = g_pHyprRenderer->createFB("ht_fbo_test");
    if (!fb)
        return "createFB returned null";

    const int w = (int)MONITOR->m_pixelSize.x;
    const int h = (int)MONITOR->m_pixelSize.y;
    const uint32_t drmFormat = DRM_FORMAT_ABGR8888;

    if (!fb->alloc(w, h, drmFormat))
        return std::format("fb->alloc({}, {}, 0x{:x}) failed", w, h, drmFormat);

    const bool allocated = fb->isAllocated();
    const int  actualW   = (int)fb->m_size.x;
    const int  actualH   = (int)fb->m_size.y;

    CRegion fakeDamage{0, 0, INT16_MAX, INT16_MAX};
    const bool began = g_pHyprRenderer->beginFullFakeRender(MONITOR, fakeDamage, fb);
    if (!began) {
        fb->release();
        return "beginFullFakeRender failed";
    }

    glClearColor(0.2f, 0.4f, 0.8f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    g_pHyprRenderer->endRender();

    auto tex = fb->getTexture();
    const bool texValid = (bool)tex;

    fb->release();
    fb.reset();

    return std::format(
        "ok: monitor={} pixelSize={}x{} fbAlloc={}x{} isAllocated={} tex={}",
        MONITOR->m_name,
        (int)MONITOR->m_pixelSize.x,
        (int)MONITOR->m_pixelSize.y,
        actualW,
        actualH,
        allocated,
        texValid
    );
}
