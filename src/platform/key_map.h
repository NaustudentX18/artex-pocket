#pragma once

#include <cstdint>

namespace platform {

// Same values as LVGL's lv_key_t. linux_input.cpp static_asserts that.
constexpr uint32_t kNavUp = 17;
constexpr uint32_t kNavDown = 18;
constexpr uint32_t kNavRight = 19;
constexpr uint32_t kNavLeft = 20;
constexpr uint32_t kNavEsc = 27;
constexpr uint32_t kNavDel = 127;
constexpr uint32_t kNavBackspace = 8;
constexpr uint32_t kNavEnter = 10;

// text_entry: F/X/Z/C are letters. Otherwise they are arrows.
// matrix: the built-in tca8418 keypad, whose symbol layer uses the codes in
// the Cardputer keyboard map (26 is '!', not '[').
uint32_t map_shell_key(uint16_t code, bool text_entry, bool shift, bool matrix);

void set_text_entry_active(bool active);
bool text_entry_active();

// Records the last press for the composer footer. mapped == 0 means dropped.
void note_key(uint16_t code, uint32_t mapped);
const char* last_key_debug();

}  // namespace platform
