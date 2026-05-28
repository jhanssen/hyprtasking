#pragma once

#include <hyprland/src/SharedDefs.hpp>
#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/AnimatedVariable.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprutils/math/Box.hpp>
#include <unordered_map>

#include "../types.hpp"

enum HTViewStage {
    HT_VIEW_ANIMATING,
    HT_VIEW_OPENED,
    HT_VIEW_CLOSED,
};

class HTLayoutBase {
  protected:
    // Same as monitor_id of the parent view
    VIEWID view_id;

  public:
    using CallbackFun = Hyprutils::Animation::CBaseAnimatedVariable::CallbackFun;

    HTLayoutBase(VIEWID new_view_id);
    virtual ~HTLayoutBase() = default;

    VIEWID get_view_id() const { return view_id; }

    virtual std::string layout_name() = 0;

    int layer = 0;
    struct HTWorkspace {
        int x;
        int y;
        CBox box;
    };

    // Cached offscreen render of a workspace for the overview. Allocated lazily
    // at monitor pixel size and refreshed on damage. See src/render/fbo_cache.cpp.
    struct HTWorkspaceImage {
        SP<Render::IFramebuffer> fb;
        Vector2D                 last_size;
        bool                     dirty = true;
    };

    virtual CBox calculate_ws_box(int x, int y, HTViewStage stage) = 0;
    std::unordered_map<WORKSPACEID, HTWorkspace> overview_layout;

    // Per-workspace FBOs. Phase 1: populated and freed but not yet consumed
    // by the render path.
    std::unordered_map<WORKSPACEID, HTWorkspaceImage> workspace_images;

    // Allocate/refresh all FBOs needed for the current overview_layout, and
    // render their workspace contents into them. Safe to call from outside a
    // render pass (opens its own fake passes).
    void refresh_all_images();
    void refresh_image(WORKSPACEID ws_id);
    // Release all FBOs (call on hide/teardown).
    void release_all_images();

    // Mark every cell's cached image as needing a refresh. Cheap; the actual
    // refresh happens on the next render.pre callback.
    void mark_all_dirty();
    // Refresh any cells whose dirty flag is set. Called from render.pre.
    void redraw_dirty();

    // Skip-empty predicate used by build_overview_layout. Returns false if
    // plugin:hyprtasking:skip_empty is set and the workspace has no windows.
    // The currently-active workspace on this view's monitor is always shown.
    bool should_include_workspace(WORKSPACEID ws_id) const;

    // Reconcile workspace_images with overview_layout: new cells get a fresh
    // dirty image (will be drawn on next render.pre), removed cells get their
    // FBOs released. Call after build_overview_layout.
    void reconcile_images();

    // Warp the show/hide animations to perc (from closed to open)
    virtual void close_open_lerp(float perc) = 0;
    virtual void on_show(CallbackFun on_complete = nullptr) = 0;
    virtual void on_hide(CallbackFun on_complete = nullptr) = 0;
    virtual void
    on_move(WORKSPACEID old_id, WORKSPACEID new_id, CallbackFun on_complete = nullptr) = 0;
    virtual void on_move_swipe(Vector2D delta);
    // Returns the workspace id that the swipe should snap to
    virtual WORKSPACEID on_move_swipe_end();

    // Get the workspace up/down left/right relative to the workspace at (x, y)
    virtual WORKSPACEID get_ws_id_in_direction(int x, int y, std::string& direction);

    // Return true if should cancel
    virtual bool on_mouse_axis(double delta);

    // Should return true if when active, hyprtasking should manage the mouse button actions
    // (warping to appropriate position and smoothing the drag window, if it exists)
    virtual bool should_manage_mouse();
    // Called assuming that at least one overview is active (not nec on this monitor)
    virtual bool should_render_window(PHLWINDOW window);
    // The scale the drag window should be rendered at (about the mouse cursor)
    virtual float drag_window_scale();
    // Only to be called when closed, init/reset the position in case of config/monitor change
    virtual void init_position();
    // Populate overview_layout as if the overview was at a given stage
    virtual void build_overview_layout(HTViewStage stage);
    // Render the overview. Subclasses must implement (push their cells, borders,
    // dragged window etc. into g_pHyprRenderer->m_renderPass).
    virtual void render() = 0;

    PHLMONITOR get_monitor();
    WORKSPACEID get_ws_id_from_global(Vector2D pos);
    WORKSPACEID get_ws_id_from_xy(int x, int y);
    std::pair<int, int> get_current_ws_xy();
    CBox get_global_window_box(PHLWINDOW window, WORKSPACEID workspace_id);
    CBox get_global_ws_box(WORKSPACEID workspace_id);

    Vector2D global_to_local_ws_scaled(Vector2D pos, WORKSPACEID workspace_id);
    Vector2D global_to_local_ws_unscaled(Vector2D pos, WORKSPACEID workspace_id);
    Vector2D local_ws_scaled_to_global(Vector2D pos, WORKSPACEID workspace_id);
    Vector2D local_ws_unscaled_to_global(Vector2D pos, WORKSPACEID workspace_id);
};
