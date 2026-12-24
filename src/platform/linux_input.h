/*
 * SPDX-FileCopyrightText: 2026 NaustudentX18 (Threat Matrix, MIT); adapted for ARTEX Pocket
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "lvgl.h"

#include <cstdint>

namespace platform {

constexpr uint32_t kSpecialKeyBase = 0x200000U;
constexpr uint32_t kKeyPrintScreen = kSpecialKeyBase | 18U;
constexpr uint32_t kKeyHelp = kSpecialKeyBase | 19U;
constexpr uint32_t kKeyExport = kSpecialKeyBase | 20U;

using KeyReleaseListener = void (*)(uint32_t key, const char* key_name, void* user_data);
using GlobalKeyListener = bool (*)(uint32_t key, const char* key_name, bool long_pressed, void* user_data);

// Maps a Linux evdev key code to the LVGL key the shell works with.
// Outside text-entry fields the bare F / X / Z / C keys act as Up / Down /
// Left / Right, so menus are drivable without holding Fn. Returns 0 for codes
// the shell does not use. Pure and unit-tested; returns 0 off Linux.
uint32_t map_key_code(uint16_t linux_key_code, bool text_entry_focused);

void init_key_input(lv_display_t* display);

// Points every keypad input device at the given focus group. The shell calls
// this whenever the visible screen changes, so keys can only reach the screen
// that is on the panel.
void set_active_group(lv_group_t* group);
void attach_key_router(lv_indev_t* indev);
void set_key_release_listener(KeyReleaseListener listener, void* user_data);
void clear_key_release_listener(KeyReleaseListener listener, void* user_data);
void set_global_key_listener(GlobalKeyListener listener, void* user_data);
void clear_global_key_listener(GlobalKeyListener listener, void* user_data);
const char* describe_key(uint32_t key);

} // namespace platform
