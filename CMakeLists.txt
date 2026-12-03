cmake_minimum_required(VERSION 3.20)
project(Bruma VERSION 0.3.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(cmake/BrumaWarnings.cmake)

# Layered static libraries. Dependency direction is one-way:
#   core <- platform <- gfx <- ui <- shell <- app
# A layer that links the wrong target fails to build, which keeps the
# boundary honest without conventions.

add_library(bruma_core STATIC
    src/core/battery.cpp
    src/core/calendar.cpp
    src/core/clipboard_history.cpp
    src/core/island_notice.cpp
    src/core/timers.cpp
    src/core/weather.cpp
    src/platform/timers.cpp
    src/platform/weather.cpp
    src/core/media.cpp
    src/core/lyrics.cpp
    src/core/cover.cpp
    src/core/marquee.cpp
    src/core/privacy.cpp
    src/core/wallpaper.cpp
    src/core/spectrum.cpp
    src/core/spotify.cpp
    src/core/hotkey.cpp
    src/core/chord_text.cpp
    src/core/folder_verb.cpp
    src/core/setup_wizard.cpp
    src/core/color_pick.cpp
    src/core/guard_policy.cpp
    src/core/taskbar_state.cpp
    src/core/dock_model.cpp
    src/core/calc.cpp
    src/core/snip_geometry.cpp
    src/core/snip_naming.cpp
    src/core/app_meta.cpp
    src/core/spotlight_match.cpp
    src/core/wox_match.cpp
    src/core/version.cpp
    src/core/release_info.cpp
    src/core/usage_log.cpp
    src/core/names.cpp
    src/core/desktops.cpp
    src/core/window_menu.cpp
    src/core/bluetooth_device.cpp
    src/core/bluetooth_panel.cpp
    src/core/bluetooth_refresh.cpp
    src/core/brightness.cpp
    src/core/power_action.cpp
    src/core/settings.cpp
    src/core/settings_schema.cpp
    src/core/system_icons.cpp
    src/core/tour.cpp
    src/core/theme_mode.cpp
    src/core/i18n.cpp
    src/core/lang/registry.cpp
    src/core/lang/es.cpp
    src/core/lang/fr.cpp
    src/core/lang/de.cpp
    src/core/lang/pt_br.cpp
    src/core/lang/it.cpp
    src/core/lang/ja.cpp
    src/core/lang/zh_hans.cpp
    src/core/lang/ko.cpp
    src/core/lang/ru.cpp
    src/core/tray_registry.cpp
    src/core/tray_glyph.cpp
    src/core/tray_choice.cpp
    src/core/link_state.cpp
    src/core/log.cpp
    src/core/notification.cpp
    src/core/ordinal.cpp
    src/core/fs_list.cpp
    src/core/nav_history.cpp
    src/core/selection.cpp
    src/core/text_edit.cpp
    src/core/explorer_tabs.cpp
    src/core/explorer_commands.cpp
    src/core/explorer_session.cpp
    src/core/explorer_pins.cpp
    src/core/explorer_choose.cpp
    src/core/file_plan.cpp
    src/core/undo_stack.cpp
    src/core/paths.cpp
    src/core/wifi_connection.cpp
    src/core/wifi_network.cpp
)

add_library(bruma_platform STATIC
    src/platform/appbar.cpp
    src/platform/appearance.cpp
    src/platform/audio.cpp
    src/platform/bluetooth.cpp
    src/platform/display.cpp
    src/platform/focus.cpp
    src/platform/desktops.cpp
    src/platform/window_actions.cpp
    src/platform/foreground_app.cpp
    src/platform/user_account.cpp
    src/platform/clipboard.cpp
    src/platform/http.cpp
    src/platform/lyrics.cpp
    src/platform/mic_privacy.cpp
    src/platform/wallpaper.cpp
    src/platform/audio_spectrum.cpp
    src/platform/input_language.cpp
    src/platform/hotkeys.cpp
    src/platform/app_index.cpp
    src/platform/app_names.cpp
    src/platform/app_icons.cpp
    src/platform/update_check.cpp
    src/platform/startup_task.cpp
    src/platform/report.cpp
    src/platform/package_fetch.cpp
    src/platform/guard_launch.cpp
    src/platform/screen_capture.cpp
    src/platform/image_output.cpp
    src/platform/spotify.cpp
    src/platform/app_icon.cpp
    src/platform/media.cpp
    src/platform/network.cpp
    src/platform/app_launch.cpp
    src/platform/battery.cpp
    src/platform/brightness.cpp
    src/platform/power.cpp
    src/platform/settings_store.cpp
    src/platform/tray.cpp
    src/platform/tray_icon.cpp
    src/platform/notifications.cpp
    src/platform/toast_suppressor.cpp
    src/platform/windows_taskbar.cpp
    src/platform/open_windows.cpp
    src/platform/work_area.cpp
    src/platform/radio.cpp
    src/platform/fs_enumerate.cpp
    src/platform/fs_watch.cpp
    src/platform/known_folders.cpp
    src/platform/file_icons.cpp
    src/platform/file_ops.cpp
    src/platform/text_file.cpp
    src/platform/ui_language.cpp
    src/platform/folder_handoff.cpp
    src/platform/folder_verb.cpp
    src/platform/shell_window.cpp
    src/platform/dialog_hook.cpp
    src/platform/file_clipboard.cpp
    src/platform/file_drag.cpp
    src/platform/shell_menu.cpp
    src/platform/recycle_bin.cpp
)

add_library(bruma_gfx STATIC
    src/gfx/device.cpp
    src/gfx/surface.cpp
    src/gfx/carousel.cpp
)

add_library(bruma_ui STATIC
    src/ui/bluetooth_panel_layout.cpp
    src/ui/list_layout.cpp
    src/ui/explorer_layout.cpp
    src/ui/control_center_layout.cpp
    src/ui/layout.cpp
    src/ui/notification_list_layout.cpp
    src/ui/volume_panel_layout.cpp
    src/ui/power_panel_layout.cpp
    src/ui/account_panel_layout.cpp
    src/ui/media_panel_layout.cpp
    src/ui/transport_icons.cpp
    src/ui/island_layout.cpp
    src/ui/dock_layout.cpp
    src/ui/preview_layout.cpp
    src/ui/glass.cpp
    src/ui/theme.cpp
    src/ui/menu_layout.cpp
    src/ui/clipboard_layout.cpp
    src/ui/wallpaper_layout.cpp
    src/ui/timer_layout.cpp
    src/ui/weather_layout.cpp
    src/ui/banner_sky.cpp
    src/ui/battery_icon.cpp
    src/ui/battery_panel_layout.cpp
    src/ui/calendar_layout.cpp
    src/ui/tray_panel_layout.cpp
    src/ui/primitives.cpp
)

add_library(bruma_shell STATIC
    src/shell/bar/bar.cpp
    src/shell/bluetooth_panel.cpp
    src/shell/control_center.cpp
    src/shell/network_panel.cpp
    src/shell/toast_banner.cpp
    src/shell/tooltip.cpp
    src/shell/power_panel.cpp
    src/shell/dock.cpp
    src/shell/dock_preview.cpp
    src/shell/popup_menu.cpp
    src/shell/settings_window.cpp
    src/shell/tour_window.cpp
    src/shell/input_panel.cpp
    src/shell/color_picker.cpp
    src/shell/snip_tool.cpp
    src/shell/spotlight.cpp
    src/shell/explorer.cpp
    src/shell/battery_panel.cpp
    src/shell/calendar_panel.cpp
    src/shell/app_menu_panel.cpp
    src/shell/account_panel.cpp
    src/shell/island_panel.cpp
    src/shell/lyrics_view.cpp
    src/shell/media_page.cpp
    src/shell/clipboard_page.cpp
    src/shell/wallpaper_page.cpp
    src/shell/panel_motion.cpp
    src/shell/weather_page.cpp
    src/shell/timer_page.cpp
    src/shell/tray_images.cpp
    src/shell/tray_panel.cpp
    src/shell/volume_popover.cpp
)

add_executable(Bruma WIN32
    src/app/main.cpp
    src/app/bruma.rc
)

# Waits for Bruma to end and puts the notification banners back if it was killed.
add_executable(BrumaGuard WIN32
    src/app/guard_main.cpp
)
add_dependencies(Bruma BrumaGuard)

# Installs, updates and removes Bruma for the current user (see src/setup/main.cpp).
add_executable(BrumaSetup WIN32
    src/setup/main.cpp
    src/setup/wizard_ui.cpp
    src/setup/setup.rc
)

# Replaces the system's Open and Save dialogs with Bruma's explorer, for the programs the user lists
# (see src/dialog/dialog.cpp). 64-bit only: a 32-bit program keeps the system dialog.
add_library(BrumaDialog SHARED
    src/dialog/dialog.cpp
)
add_dependencies(Bruma BrumaDialog)

# The version, from project(Bruma VERSION ...), for every exe that reports or compares it.
configure_file(cmake/bruma_version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/bruma_version.h" @ONLY)

foreach(target bruma_core bruma_platform bruma_gfx bruma_ui bruma_shell Bruma BrumaGuard BrumaSetup BrumaDialog)
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(${target} PRIVATE bruma_warnings)
endforeach()

target_link_libraries(bruma_core PRIVATE shell32 ole32)
target_link_libraries(bruma_platform PUBLIC bruma_core PRIVATE user32 shell32 advapi32 wlanapi iphlpapi
                                                      windowsapp dxva2 wbemuuid oleaut32 ole32 powrprof version secur32 winhttp wtsapi32 windowscodecs propsys shlwapi bcrypt crypt32 ws2_32 dwmapi dbghelp)
target_link_libraries(bruma_gfx PUBLIC bruma_core PRIVATE d3d11 dxgi dcomp d2d1 dwrite)
target_link_libraries(bruma_ui PUBLIC bruma_core bruma_gfx PRIVATE d2d1 dwrite)
target_link_libraries(bruma_shell PUBLIC bruma_ui bruma_platform PRIVATE user32 dwmapi)
target_link_libraries(Bruma PRIVATE bruma_shell bruma_platform bruma_gfx bruma_ui bruma_core
                                      user32 shell32 winmm)
target_link_libraries(BrumaDialog PRIVATE bruma_platform bruma_core user32 shell32 ole32 shlwapi uuid)
target_link_libraries(BrumaGuard PRIVATE bruma_platform bruma_core user32)
target_link_libraries(BrumaSetup PRIVATE bruma_ui bruma_platform bruma_core user32 shell32 ole32 advapi32 comctl32 uuid d2d1 dwrite windowscodecs dwmapi)

# Tests: pure logic only (layouts, models, link state, the panel host). No GPU, no
# windows.
enable_testing()
add_executable(bruma_tests
    tests/test_main.cpp
    tests/battery_tests.cpp
    tests/calendar_tests.cpp
    tests/names_tests.cpp
    tests/desktops_tests.cpp
    tests/window_menu_tests.cpp
    tests/account_panel_layout_tests.cpp
    tests/media_panel_layout_tests.cpp
    tests/transport_icons_tests.cpp
    tests/island_layout_tests.cpp
    tests/clipboard_layout_tests.cpp
    tests/banner_sky_tests.cpp
    tests/clipboard_history_tests.cpp
    tests/island_notice_tests.cpp
    tests/timers_tests.cpp
    tests/weather_tests.cpp
    tests/timer_layout_tests.cpp
    tests/weather_layout_tests.cpp
    tests/media_tests.cpp
    tests/lyrics_tests.cpp
    tests/cover_tests.cpp
    tests/marquee_tests.cpp
    tests/privacy_tests.cpp
    tests/wallpaper_tests.cpp
    tests/spectrum_tests.cpp
    tests/spotify_tests.cpp
    tests/hotkey_tests.cpp
    tests/chord_text_tests.cpp
    tests/folder_verb_tests.cpp
    tests/setup_wizard_tests.cpp
    tests/color_pick_tests.cpp
    tests/guard_policy_tests.cpp
    tests/taskbar_state_tests.cpp
    tests/dock_model_tests.cpp
    tests/dock_layout_tests.cpp
    tests/preview_layout_tests.cpp
    tests/menu_layout_tests.cpp
    tests/snip_tests.cpp
    tests/spotlight_tests.cpp
    tests/explorer_tests.cpp
    tests/i18n_tests.cpp
    tests/settings_schema_tests.cpp
    tests/system_icons_tests.cpp
    tests/tour_tests.cpp
    tests/theme_mode_tests.cpp
    tests/i18n_source_tests.cpp
    tests/update_tests.cpp
    tests/calendar_layout_tests.cpp
    tests/battery_icon_tests.cpp
    tests/battery_panel_layout_tests.cpp
    tests/bluetooth_device_tests.cpp
    tests/bluetooth_panel_layout_tests.cpp
    tests/bluetooth_panel_tests.cpp
    tests/bluetooth_refresh_tests.cpp
    tests/brightness_tests.cpp
    tests/volume_panel_layout_tests.cpp
    tests/power_tests.cpp
    tests/settings_tests.cpp
    tests/tray_registry_tests.cpp
    tests/tray_glyph_tests.cpp
    tests/tray_choice_tests.cpp
    tests/tray_panel_layout_tests.cpp
    tests/control_center_layout_tests.cpp
    tests/layout_tests.cpp
    tests/link_state_tests.cpp
    tests/notification_list_layout_tests.cpp
    tests/notification_tests.cpp
    tests/panel_host_tests.cpp
    tests/wifi_connection_tests.cpp
    tests/wifi_order_tests.cpp
)
target_link_libraries(bruma_tests PRIVATE bruma_ui bruma_platform bruma_warnings)
target_compile_definitions(bruma_tests PRIVATE BRUMA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME layout COMMAND bruma_tests)

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Bruma)

# A developer tool, not part of the shell: it drives platform::Bluetooth exactly as
# the bar does and prints timings, so a scan, a pairing and a removal can be
# measured without a mouse and without the GPU stack. No window, no D2D.
add_executable(notif_probe tools/notif_probe.cpp)
target_compile_definitions(notif_probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(notif_probe PRIVATE windowsapp bruma_warnings)

add_executable(bt_probe tools/bt_probe.cpp)
target_compile_definitions(bt_probe PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(bt_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(bt_probe PRIVATE bruma_platform bruma_core bruma_warnings)

