#include <any>
#include <sstream>

#define private   public
#define protected public
#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/Monitor.hpp>
#include <hyprland/src/managers/animation/DesktopAnimationManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#undef private
#undef protected

#include <hyprland/src/layout/LayoutManager.hpp>
#include <hyprutils/math/Region.hpp>
#include <hyprutils/utils/ScopeGuard.hpp>
#include <GLES3/gl3.h>
#include <drm_fourcc.h>

#include "src/layout/target/Target.hpp"

#include "../globals.hpp"
#include "../types.hpp"
#include "layout_base.hpp"

HTLayoutBase::HTLayoutBase(VIEWID new_view_id) : view_id(new_view_id) {
    ;
}

HTLayoutBase::~HTLayoutBase() {
    // Release any cached FBOs while we still have a valid GL context. Without
    // makeEGLCurrent the underlying GL resources would leak.
    if (!workspace_images.empty())
        release_all_images();
}

void HTLayoutBase::on_move_swipe(Vector2D delta) {
    ;
}

WORKSPACEID HTLayoutBase::on_move_swipe_end() {
    return WORKSPACE_INVALID;
}

WORKSPACEID HTLayoutBase::get_ws_id_in_direction(int x, int y, std::string& direction) {
    if (direction == "up") {
        y--;
    } else if (direction == "down") {
        y++;
    } else if (direction == "right") {
        x++;
    } else if (direction == "left") {
        x--;
    } else {
        return WORKSPACE_INVALID;
    }
    return get_ws_id_from_xy(x, y);
}

bool HTLayoutBase::on_mouse_axis(double delta) {
    return false;
}

bool HTLayoutBase::should_manage_mouse() {
    return true;
}

bool HTLayoutBase::should_render_window(PHLWINDOW window) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr || window == nullptr)
        return false;

    return ((should_render_window_t)(should_render_window_hook->m_original))(
        g_pHyprRenderer.get(),
        window,
        monitor
    );
}

float HTLayoutBase::drag_window_scale() {
    return 1.f;
}

void HTLayoutBase::init_position() {
    ;
}

void HTLayoutBase::build_overview_layout(HTViewStage stage) {
    ;
}

PHLMONITOR HTLayoutBase::get_monitor() {
    const auto par_view = ht_manager->get_view_from_id(view_id);
    if (par_view == nullptr)
        return nullptr;
    return par_view->get_monitor();
}

WORKSPACEID HTLayoutBase::get_ws_id_from_global(Vector2D pos) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return WORKSPACE_INVALID;

    if (!monitor->logicalBox().containsPoint(pos))
        return WORKSPACE_INVALID;

    Vector2D relative_pos = (pos - monitor->m_position) * monitor->m_scale;
    for (const auto& [id, layout] : overview_layout)
        if (layout.box.containsPoint(relative_pos))
            return id;

    return WORKSPACE_INVALID;
}

WORKSPACEID HTLayoutBase::get_ws_id_from_xy(int x, int y) {
    for (const auto& [id, layout] : overview_layout)
        if (layout.x == x && layout.y == y)
            return id;

    return WORKSPACE_INVALID;
}

CBox HTLayoutBase::get_global_window_box(PHLWINDOW window, WORKSPACEID workspace_id) {
    if (window == nullptr)
        return {};

    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return {};

    const PHLWORKSPACE workspace = g_pCompositor->getWorkspaceByID(workspace_id);
    if (workspace == nullptr || workspace->m_monitor != monitor)
        return {};

    const CBox ws_window_box = window->getWindowMainSurfaceBox();

    const Vector2D top_left =
        local_ws_unscaled_to_global(ws_window_box.pos() - monitor->m_position, workspace->m_id);
    const Vector2D bottom_right = local_ws_unscaled_to_global(
        ws_window_box.pos() + ws_window_box.size() - monitor->m_position,
        workspace->m_id
    );

    return {top_left, bottom_right - top_left};
}

CBox HTLayoutBase::get_global_ws_box(WORKSPACEID workspace_id) {
    const CBox scaled_ws_box = overview_layout[workspace_id].box;
    const Vector2D top_left = local_ws_scaled_to_global(scaled_ws_box.pos(), workspace_id);
    const Vector2D bottom_right =
        local_ws_scaled_to_global(scaled_ws_box.pos() + scaled_ws_box.size(), workspace_id);
    return {top_left, bottom_right - top_left};
}

Vector2D HTLayoutBase::global_to_local_ws_unscaled(Vector2D pos, WORKSPACEID workspace_id) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return {};

    CBox workspace_box = overview_layout[workspace_id].box;
    if (workspace_box.empty())
        return {};
    pos -= monitor->m_position;
    pos *= monitor->m_scale;
    pos -= workspace_box.pos();
    pos /= monitor->m_scale;
    pos /= workspace_box.w / monitor->m_transformedSize.x;
    return pos;
}

Vector2D HTLayoutBase::global_to_local_ws_scaled(Vector2D pos, WORKSPACEID workspace_id) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return {};

    pos = global_to_local_ws_unscaled(pos, workspace_id);
    pos *= monitor->m_scale;
    return pos;
}

Vector2D HTLayoutBase::local_ws_unscaled_to_global(Vector2D pos, WORKSPACEID workspace_id) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return {};

    CBox workspace_box = overview_layout[workspace_id].box;
    if (workspace_box.empty())
        return {};
    pos *= workspace_box.w / monitor->m_transformedSize.x;
    pos *= monitor->m_scale;
    pos += workspace_box.pos();
    pos /= monitor->m_scale;
    pos += monitor->m_position;
    return pos;
}

Vector2D HTLayoutBase::local_ws_scaled_to_global(Vector2D pos, WORKSPACEID workspace_id) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return {};

    pos /= monitor->m_scale;
    return local_ws_unscaled_to_global(pos, workspace_id);
}

// ---------------------------------------------------------------------------
// FBO cache (Phase 1)
//
// Each cell in overview_layout owns an offscreen framebuffer sized to the
// monitor's pixel size. refresh_image() opens a fake render pass targeting the
// FBO, temporarily swaps the monitor's active workspace, and calls the original
// renderWorkspace through the existing hook so Hyprland's normal per-window
// rendering path executes against the cell's workspace.
//
// Phase 1: only populated/freed. Not yet consumed by the render path.
// ---------------------------------------------------------------------------

static uint32_t ht_drm_format_for_monitor(PHLMONITOR monitor) {
    // Match hyprexpo: prefer the monitor's alpha-capable format when available,
    // fall back to ABGR8888.
    const auto alphaFormat =
        NFormatUtils::alphaFormat(monitor->m_output->state->state().drmFormat);
    return alphaFormat == 0 ? DRM_FORMAT_ABGR8888 : alphaFormat;
}

static bool ht_ensure_fbo(
    HTLayoutBase::HTWorkspaceImage& image,
    PHLMONITOR monitor
) {
    const Vector2D wanted = monitor->m_pixelSize;
    if (!image.fb)
        image.fb = g_pHyprRenderer->createFB("ht_workspace");
    if (!image.fb)
        return false;
    if (image.fb->m_size != wanted) {
        image.fb->release();
        if (!image.fb->alloc((int)wanted.x, (int)wanted.y, ht_drm_format_for_monitor(monitor)))
            return false;
        image.last_size = wanted;
    }
    // Required: shadow/CM shader reads currentFB->imageDescription() unconditionally.
    // Without this, Hyprland segfaults in renderRoundedShadow.
    // See Hyprland's own makeSnapshot pattern (src/render/Renderer.cpp).
    image.fb->setImageDescription(monitor->workBufferImageDescription());
    return true;
}

static void refresh_image_impl(
    HTLayoutBase&     layout,
    WORKSPACEID       ws_id,
    PHLMONITOR        monitor,
    HTLayoutBase::HTWorkspaceImage& image
);

void HTLayoutBase::refresh_image(WORKSPACEID ws_id) {
    const PHLMONITOR monitor = get_monitor();
    if (monitor == nullptr)
        return;

    auto it = workspace_images.find(ws_id);
    if (it == workspace_images.end())
        it = workspace_images.emplace(ws_id, HTWorkspaceImage {}).first;

    HTWorkspaceImage& image = it->second;

    try {
        refresh_image_impl(*this, ws_id, monitor, image);
    } catch (const std::exception& e) {
        Log::logger->log(Log::ERR, "[Hyprtasking] refresh_image ws {} threw: {}", ws_id, e.what());
        // Make sure the recursion guard isn't left set on an unexpected throw
        // path. The CScopeGuard inside refresh_image_impl SHOULD have unwound it
        // already, but defensively reset.
        ht_refreshing_image = false;
    } catch (...) {
        Log::logger->log(Log::ERR, "[Hyprtasking] refresh_image ws {} threw unknown", ws_id);
        ht_refreshing_image = false;
    }
}

static void refresh_image_impl(
    HTLayoutBase&     /*layout*/,
    WORKSPACEID       ws_id,
    PHLMONITOR        monitor,
    HTLayoutBase::HTWorkspaceImage& image
) {

    Render::GL::g_pHyprOpenGL->makeEGLCurrent();

    if (!ht_ensure_fbo(image, monitor)) {
        Log::logger->log(Log::ERR, "[Hyprtasking] ensure_fbo failed for ws {}", ws_id);
        return;
    }

    const PHLWORKSPACE workspace = g_pCompositor->getWorkspaceByID(ws_id);

    // Save state we are about to mutate.
    const PHLWORKSPACE saved_active         = monitor->m_activeWorkspace;
    const PHLWORKSPACE saved_special        = monitor->m_activeSpecialWorkspace;
    const bool         saved_active_visible = saved_active ? saved_active->m_visible : false;

    // Recursion guard: while set, our hooks pass through to original. This is
    // critical because renderWorkspace and friends below will fire our hooks
    // recursively otherwise.
    const bool saved_refreshing = ht_refreshing_image;
    ht_refreshing_image         = true;

    CScopeGuard restore([&] {
        // Restore everything we touched, in any exit path.
        if (saved_active) {
            monitor->m_activeWorkspace = saved_active;
            saved_active->m_visible    = saved_active_visible;
        }
        monitor->m_activeSpecialWorkspace = saved_special;
        ht_refreshing_image               = saved_refreshing;
    });

    // Note: we intentionally do NOT set m_bBlockSurfaceFeedback. Hyprexpo
    // blocks feedback to avoid feedback loops, but the cost is that clients
    // (kitty, GTK3 emacs, anything that gates timers on frame callbacks) stop
    // responding to input and stop animating. Letting clients receive their
    // normal frame callbacks fixes that; in practice the loop is naturally
    // bounded by Hyprland's display refresh rate.

    if (saved_special)
        monitor->m_activeSpecialWorkspace.reset();
    if (saved_active)
        saved_active->m_visible = false;

    const CBox monbox {0, 0, monitor->m_pixelSize.x, monitor->m_pixelSize.y};
    CRegion    fakeDamage {0, 0, INT16_MAX, INT16_MAX};
    // Use the same begin form as hyprexpo (full overload with explicit
    // RENDER_MODE_FULL_FAKE) rather than the beginFullFakeRender shortcut, in
    // case they dispatch through different internal setup paths.
    const bool began = g_pHyprRenderer
                           ->beginRender(monitor, fakeDamage, Render::RENDER_MODE_FULL_FAKE,
                                         nullptr, image.fb);
    if (!began) {
        Log::logger->log(Log::ERR, "[Hyprtasking] beginRender failed for ws {}", ws_id);
        return;
    }

    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (workspace) {
        monitor->m_activeWorkspace = workspace;
        workspace->m_visible       = true;
        g_pDesktopAnimationManager->startAnimation(
            workspace, CDesktopAnimationManager::ANIMATION_TYPE_IN, true, true
        );

        // Call the public renderWorkspace directly. Our hook short-circuits to
        // the original when ht_refreshing_image is set, so this is equivalent
        // to calling render_workspace_hook->m_original but doesn't depend on
        // the hook being installed.
        g_pHyprRenderer->renderWorkspace(monitor, workspace, Time::steadyNow(), monbox);

        workspace->m_visible = false;
        g_pDesktopAnimationManager->startAnimation(
            workspace, CDesktopAnimationManager::ANIMATION_TYPE_OUT, false, true
        );
    } else {
        // No workspace for this id — render with null workspace renders layers only.
        g_pHyprRenderer->renderWorkspace(monitor, workspace, Time::steadyNow(), monbox);
    }

    g_pHyprRenderer->m_renderData.blockScreenShader = true;
    g_pHyprRenderer->endRender();

    image.dirty = false;
}

void HTLayoutBase::refresh_all_images() {
    // overview_layout must already be populated by the caller.
    for (const auto& [ws_id, _] : overview_layout)
        refresh_image(ws_id);

    // Restore the originally-active workspace's animation to "fully in". Each
    // refresh_image call drove an ANIMATION_TYPE_OUT on its target cell, and
    // we don't undo that per-cell because the cells aren't supposed to be
    // visible in Hyprland's normal flow. But the *currently active* workspace
    // *is* expected to be visible immediately after the overview closes (and
    // also if the user right-clicks to switch to a different workspace and
    // Hyprland starts animating from this one). Without this, the active
    // workspace stays at alpha=0 / off-screen until something else kicks it.
    const PHLMONITOR monitor = get_monitor();
    if (monitor && monitor->m_activeWorkspace) {
        monitor->m_activeWorkspace->m_visible = true;
        g_pDesktopAnimationManager->startAnimation(
            monitor->m_activeWorkspace,
            CDesktopAnimationManager::ANIMATION_TYPE_IN,
            true, true
        );
    }
}

void HTLayoutBase::release_all_images() {
    Render::GL::g_pHyprOpenGL->makeEGLCurrent();
    for (auto& [_, image] : workspace_images) {
        if (image.fb)
            image.fb->release();
    }
    workspace_images.clear();
}

bool HTLayoutBase::should_include_workspace(WORKSPACEID ws_id) const {
    static const auto PSKIP = CConfigValue<Config::INTEGER>("plugin:hyprtasking:skip_empty");
    if (!*PSKIP)
        return true;

    // Always show the currently active workspace, even if empty.
    const auto par_view = ht_manager->get_view_from_id(view_id);
    if (par_view) {
        const auto monitor = par_view->get_monitor();
        if (monitor && monitor->m_activeWorkspace && monitor->m_activeWorkspace->m_id == ws_id)
            return true;
    }

    // During a drag, show every configured slot (even ones whose workspace
    // doesn't exist yet) so the user has somewhere to drop. Hyprland reaps
    // empty workspaces immediately when their last window leaves; without
    // this branch, the source workspace would disappear out from under the
    // drag. The end_window_drag path already calls createNewWorkspace when
    // dropping on a nonexistent workspace ID.
    if (g_layoutManager->dragController()->target())
        return true;

    const auto ws = g_pCompositor->getWorkspaceByID(ws_id);
    if (!ws)
        return false;
    return ws->getWindows() > 0;
}

void HTLayoutBase::reconcile_images() {
    // Drop FBOs for workspaces no longer in the layout.
    for (auto it = workspace_images.begin(); it != workspace_images.end();) {
        if (overview_layout.find(it->first) == overview_layout.end()) {
            if (it->second.fb)
                it->second.fb->release();
            it = workspace_images.erase(it);
        } else {
            ++it;
        }
    }
    // Add (dirty) entries for new cells. The actual FBO allocation + render
    // happens lazily inside refresh_image on the next redraw_dirty pass.
    for (const auto& [ws_id, _] : overview_layout) {
        if (workspace_images.find(ws_id) == workspace_images.end())
            workspace_images[ws_id] = HTWorkspaceImage {.dirty = true};
    }
}

void HTLayoutBase::mark_all_dirty() {
    for (auto& [_, image] : workspace_images)
        image.dirty = true;
}

void HTLayoutBase::redraw_dirty() {
    bool any_redrawn = false;
    for (auto& [ws_id, image] : workspace_images) {
        if (!image.dirty)
            continue;
        refresh_image(ws_id);
        any_redrawn = true;
    }
    if (any_redrawn) {
        // After per-cell refresh, the active workspace's animation may have
        // been left in an OUT state by refresh_image. Same restore step that
        // refresh_all_images does at the end.
        const PHLMONITOR monitor = get_monitor();
        if (monitor && monitor->m_activeWorkspace) {
            monitor->m_activeWorkspace->m_visible = true;
            g_pDesktopAnimationManager->startAnimation(
                monitor->m_activeWorkspace,
                CDesktopAnimationManager::ANIMATION_TYPE_IN,
                true, true
            );
        }
    }
}
