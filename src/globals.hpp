#pragma once

#include <hyprland/src/plugins/HookSystem.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/view/View.hpp>

#include "manager.hpp"

inline constexpr auto LOG = Hyprutils::CLI::LOG_DEBUG;
inline constexpr auto ERR = Hyprutils::CLI::LOG_ERR;

inline HANDLE PHANDLE = nullptr;

inline CFunctionHook* render_workspace_hook = nullptr;
inline CFunctionHook* should_render_window_hook = nullptr;
inline void* render_window = nullptr;

// CMonitor::addDamage hooks (CBox + pixman_region32 overloads). Used to mark
// per-cell FBOs dirty when a window damages itself.
inline CFunctionHook* add_damage_box_hook    = nullptr;
inline CFunctionHook* add_damage_pixman_hook = nullptr;

// CInputManager::mouseMoveUnified hook — substitutes the cursor position with
// a thumbnail-translated position when overview is active, so Hyprland's
// pointer-focus resolver picks the surface beneath the thumbnail.
inline CFunctionHook* mouse_move_unified_hook = nullptr;

inline std::unique_ptr<HTManager> ht_manager;

// True while we are populating a workspace FBO. Hooks must short-circuit to
// the original implementation while this is set, otherwise they recurse into
// the overview render path.
inline bool ht_refreshing_image = false;

// True while we are intentionally damaging the monitor on behalf of the
// overview (e.g. to trigger a redraw of the composited screen). Stops our
// own addDamage hooks from interpreting that as workspace-content damage.
inline bool ht_blocking_damage  = false;

// True while the plugin is internally warping the cursor (e.g. during drop
// cleanup in end_window_drag). Stops Phase 9's mouseMoveUnified hook from
// treating the warp as a real hover, which would otherwise switch workspaces
// to whatever thumbnail the warped position lands in.
inline bool ht_internal_warp    = false;

template<typename... Args>
inline void fail_exit(const std::format_string<Args...>& fmt, Args... args) {
    std::string err_string =
        "[Hyprtasking] " + std::vformat(fmt.get(), std::make_format_args(args...));

    HyprlandAPI::addNotification(PHANDLE, err_string, CHyprColor {1.0, 0.2, 0.2, 1.0}, 5000);
    throw std::runtime_error(err_string);
}
