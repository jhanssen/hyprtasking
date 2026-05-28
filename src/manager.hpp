#pragma once

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/AnimatedVariable.hpp>
#include <hyprland/src/devices/IPointer.hpp>
#include <optional>

#include "overview.hpp"

class CWLSurfaceResource;

class HTManager {
  public:
    HTManager();

    std::vector<PHTVIEW> views;

    PHTVIEW get_view_from_monitor(PHLMONITOR pMonitor);
    PHTVIEW get_view_from_cursor();
    PHTVIEW get_view_from_id(VIEWID view_id);

    PHLWINDOW get_window_from_cursor(bool return_focused = true);

    void reset();

    void show_all_views();
    void hide_all_views();
    void show_cursor_view();

    void refresh_all_grid_caches();
    void remove_view_for_monitor_id(MONITORID mid);

    bool start_window_drag();
    bool end_window_drag();
    bool exit_to_workspace();
    bool on_mouse_move();
    bool on_mouse_axis(double delta);

    // ---- Pointer event passthrough into thumbnails (Phase 9) ----
    //
    // When the overview is active and the cursor is inside a thumbnail's
    // content area, we redirect pointer focus and motion/button/axis events
    // to the underlying surface inside that thumbnail's workspace, using
    // workspace-local coordinates. The cursor itself stays at its real screen
    // position. Returns true if the event was consumed (caller should cancel).
    bool redirect_pointer_motion(const Vector2D& screen_pos, uint32_t time_ms);
    bool redirect_pointer_button(const IPointer::SButtonEvent& e);
    bool redirect_pointer_axis(const IPointer::SAxisEvent& e);

    // Forget any cached translated pointer focus (call on overview hide).
    void clear_translated_focus();

    // If overview is active and screen_pos is inside a thumbnail, return the
    // virtual screen position (i.e. what Hyprland should think the cursor is
    // pointing at, in real workspace coordinates). nullopt means "leave alone".
    std::optional<Vector2D> translate_cursor_for_input(const Vector2D& screen_pos);

  private:
    struct TranslatedFocus {
        bool                       active = false;
        WP<CWLSurfaceResource>     surface;
        // Most recent surface-local coord, used as a fallback if motion hasn't
        // updated between events.
        Vector2D                   last_local {};
    };
    TranslatedFocus translated_focus;

  public:

    enum swipe_state_t {
        HT_SWIPE_OPEN,
        HT_SWIPE_MOVE,
        HT_SWIPE_NONE,
    };

    swipe_state_t swipe_state;
    float swipe_amt;
    void swipe_start();
    bool swipe_update(IPointer::SSwipeUpdateEvent e);
    bool swipe_end();

    bool has_active_view();
    bool cursor_view_active();
};
