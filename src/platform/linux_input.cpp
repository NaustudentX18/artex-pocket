/*
 * SPDX-FileCopyrightText: 2026 NaustudentX18 (Threat Matrix, MIT); adapted for ARTEX Pocket
 *
 * SPDX-License-Identifier: MIT
 */

#include "linux_input.h"

#include "key_map.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#if defined(__linux__)
#include <linux/input.h>
#endif

#if !USE_DESKTOP
#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>
#endif

#ifndef APP_KEY_INPUT_DEVICE
#define APP_KEY_INPUT_DEVICE ""
#endif

namespace platform {
namespace {

uint32_t pressed_key = 0;
uint32_t press_started_at = 0;
bool long_press_sent = false;
lv_timer_t* long_press_timer = nullptr;
// Every key currently held. Long-press tracking follows the first key of a
// hold; a key pressed while that one is held still acts on its own press but
// must not restart or cancel the tracked long press.
constexpr std::size_t kMaxHeldKeys = 8;
uint32_t held_keys[kMaxHeldKeys]{};
std::size_t held_key_count = 0;
KeyReleaseListener key_release_listener = nullptr;
void* key_release_listener_user_data = nullptr;
GlobalKeyListener global_key_listener = nullptr;
void* global_key_listener_user_data = nullptr;

constexpr uint32_t kLongPressMs = 700;
lv_group_t* active_keypad_group = nullptr;

#if !USE_DESKTOP
std::vector<std::string> opened_keypad_paths;
lv_display_t* input_display = nullptr;
lv_timer_t* keypad_rescan_timer = nullptr;

struct EvdevKeypad {
    int fd{-1};
    lv_indev_state_t state{LV_INDEV_STATE_RELEASED};
    uint32_t key{0};
    bool router_event_pending{false};
    uint32_t router_key{0};
    bool router_pressed{false};
    bool resynchronising{false};
    bool matrix{false};
    bool shift{false};
};

static_assert(kNavUp == LV_KEY_UP, "nav up");
static_assert(kNavDown == LV_KEY_DOWN, "nav down");
static_assert(kNavLeft == LV_KEY_LEFT, "nav left");
static_assert(kNavRight == LV_KEY_RIGHT, "nav right");
static_assert(kNavEsc == LV_KEY_ESC, "nav esc");
static_assert(kNavEnter == LV_KEY_ENTER, "nav enter");
static_assert(kNavBackspace == LV_KEY_BACKSPACE, "nav backspace");
static_assert(kNavDel == LV_KEY_DEL, "nav delete");
#endif

bool emit_global_key(uint32_t key, bool long_pressed) {
    return global_key_listener &&
           global_key_listener(key, describe_key(key), long_pressed, global_key_listener_user_data);
}

void long_press_timer_cb(lv_timer_t*) {
    if (!pressed_key || long_press_sent || lv_tick_elaps(press_started_at) < kLongPressMs) {
        return;
    }

    long_press_sent = true;
    emit_global_key(pressed_key, true);
}

void ensure_long_press_timer() {
    if (!long_press_timer) {
        long_press_timer = lv_timer_create(long_press_timer_cb, 40, nullptr);
    }
    if (long_press_timer) {
        lv_timer_resume(long_press_timer);
        lv_timer_reset(long_press_timer);
    }
}

// Esc carries two actions: a short press goes back one level and a long press
// exits the app. Its short action therefore waits for the release, so a long
// press cannot also pop a screen or close a modal on its way out. Every other
// key acts on the press.
bool short_action_waits_for_release(uint32_t key) {
    return key == LV_KEY_ESC;
}

bool held_contains(uint32_t key) {
    for (std::size_t index = 0; index < held_key_count; ++index) {
        if (held_keys[index] == key) {
            return true;
        }
    }
    return false;
}

void held_add(uint32_t key) {
    if (held_key_count < kMaxHeldKeys && !held_contains(key)) {
        held_keys[held_key_count++] = key;
    }
}

void held_remove(uint32_t key) {
    for (std::size_t index = 0; index < held_key_count; ++index) {
        if (held_keys[index] == key) {
            held_keys[index] = held_keys[held_key_count - 1];
            --held_key_count;
            return;
        }
    }
}

// Drops the tracked press without acting on it. Used when the input stream
// reports lost events, where the real key state is unknown.
void cancel_tracked_key() {
    pressed_key = 0;
    long_press_sent = false;
    held_key_count = 0;
    if (long_press_timer) {
        lv_timer_pause(long_press_timer);
    }
}

void route_key_state(uint32_t key, bool pressed) {
    if (pressed) {
        // ESC is the back/exit contract. If another key's release was lost
        // (SYN_DROPPED, a slow frame), its press would otherwise stay tracked
        // and ESC would never become the tracked key. Starting an ESC press is
        // therefore allowed to replace a different tracked key.
        if (key == LV_KEY_ESC && pressed_key != 0 && pressed_key != LV_KEY_ESC) {
            held_key_count = 0;
            if (long_press_timer) {
                lv_timer_pause(long_press_timer);
            }
        }
        held_add(key);
        if (pressed_key == 0 || (key == LV_KEY_ESC && pressed_key != LV_KEY_ESC)) {
            pressed_key = key;
            press_started_at = lv_tick_get();
            long_press_sent = false;
            ensure_long_press_timer();
        }
        if (!short_action_waits_for_release(key)) {
            emit_global_key(key, false);
        }
        return;
    }

    held_remove(key);
    if (key_release_listener) {
        key_release_listener(key, describe_key(key), key_release_listener_user_data);
    }

    // A release of any other key leaves the tracked press alone. Stopping the
    // timer only when the tracked key itself is released is what keeps a
    // hurried two-key sequence from leaving a long press armed with nothing
    // held.
    if (key != pressed_key) {
        return;
    }

    if (short_action_waits_for_release(key) && !long_press_sent) {
        emit_global_key(key, false);
    }
    pressed_key = 0;
    if (long_press_timer) {
        lv_timer_pause(long_press_timer);
    }
}

void key_event_cb(lv_event_t* event) {
    LV_UNUSED(event);

    auto* indev = lv_indev_active();
    if (!indev) {
        return;
    }

#if !USE_DESKTOP
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    if (keypad) {
        // LVGL emits LV_EVENT_KEY on every poll, even when evdev had no new event.
        if (!keypad->router_event_pending) {
            return;
        }

        keypad->router_event_pending = false;
        route_key_state(keypad->router_key, keypad->router_pressed);
        return;
    }
#endif

    const auto key = lv_indev_get_key(indev);
    const bool pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;
    route_key_state(key, pressed);
}

#if !USE_DESKTOP
bool text_entry_focused(lv_indev_t* indev) {
    lv_group_t* group = lv_indev_get_group(indev);
    if (!group) {
        group = lv_group_get_default();
    }
    lv_obj_t* focused = group ? lv_group_get_focused(group) : nullptr;
    // lv_obj_has_class walks the class chain, so a screen that subclasses
    // lv_textarea still counts as text entry.
    return focused && lv_obj_is_valid(focused) && lv_obj_has_class(focused, &lv_textarea_class);
}

void evdev_read_cb(lv_indev_t* indev, lv_indev_data_t* data) {
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    data->continue_reading = false;
    if (!keypad) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    input_event input{};
    while (read(keypad->fd, &input, sizeof(input)) == sizeof(input)) {
        if (input.type == EV_SYN) {
            if (input.code == SYN_DROPPED) {
                // Events were lost: discard until the next SYN_REPORT and drop
                // any half-tracked press so a stuck key cannot survive.
                cancel_tracked_key();
                keypad->resynchronising = true;
                keypad->state = LV_INDEV_STATE_RELEASED;
                keypad->router_event_pending = true;
                keypad->router_key = keypad->key;
                keypad->router_pressed = false;
                continue;
            }
            if (input.code == SYN_REPORT) {
                keypad->resynchronising = false;
            }
            continue;
        }

        if (keypad->resynchronising || input.type != EV_KEY) {
            continue;
        }

        // value 2 is auto-repeat; the shell tracks press and release itself.
        if (input.value == 2) {
            continue;
        }

        if (input.code == KEY_LEFTSHIFT || input.code == KEY_RIGHTSHIFT) {
            keypad->shift = input.value != 0;
            continue;
        }
        const bool typing = text_entry_focused(indev) || text_entry_active();
        const auto key = map_shell_key(input.code, typing, keypad->shift, keypad->matrix);
        if (input.value) note_key(input.code, key);
        if (!key) {
            continue;
        }

        keypad->key = key;
        keypad->state = input.value ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        keypad->router_event_pending = true;
        keypad->router_key = key;
        keypad->router_pressed = keypad->state == LV_INDEV_STATE_PRESSED;
        data->continue_reading = true;
        break;
    }

    data->key = keypad->key;
    data->state = keypad->state;
}

void evdev_delete_cb(lv_event_t* event) {
    auto* indev = static_cast<lv_indev_t*>(lv_event_get_target(event));
    auto* keypad = static_cast<EvdevKeypad*>(lv_indev_get_driver_data(indev));
    if (!keypad) {
        return;
    }

    if (keypad->fd >= 0) {
        close(keypad->fd);
    }
    delete keypad;
}

lv_indev_t* create_keypad_from_fd(int fd, bool matrix) {
    auto* keypad = new EvdevKeypad;
    keypad->fd = fd;
    keypad->matrix = matrix;

    auto* indev = lv_indev_create();
    if (!indev) {
        delete keypad;
        close(fd);
        return nullptr;
    }

    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, evdev_read_cb);
    lv_indev_set_driver_data(indev, keypad);
    lv_indev_add_event_cb(indev, evdev_delete_cb, LV_EVENT_DELETE, nullptr);
    attach_key_router(indev);
    return indev;
}

bool has_shell_keys(int fd) {
    unsigned long key_bits[(KEY_MAX / (sizeof(unsigned long) * 8)) + 1] = {};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) {
        return false;
    }

    auto has_key = [&](int code) {
        const auto bits_per_word = static_cast<int>(sizeof(unsigned long) * 8);
        return (key_bits[code / bits_per_word] & (1UL << (code % bits_per_word))) != 0;
    };

    return has_key(KEY_ESC) || has_key(KEY_ENTER) || has_key(KEY_UP) || has_key(KEY_DOWN) ||
           has_key(KEY_LEFT) || has_key(KEY_RIGHT) || has_key(KEY_F) || has_key(KEY_X) || has_key(KEY_Z) ||
           has_key(KEY_C);
}

lv_indev_t* try_create_keypad(const char* path) {
    if (!path || path[0] == '\0') {
        return nullptr;
    }

    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        LV_LOG_WARN("failed to open input device %s: %s", path, strerror(errno));
        return nullptr;
    }

    if (!has_shell_keys(fd)) {
        close(fd);
        return nullptr;
    }

    char name[128] = {};
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
    const bool matrix = std::strstr(name, "tca8418") != nullptr;
    LV_LOG_INFO("using evdev key input %s", path);
    return create_keypad_from_fd(fd, matrix);
}

void bind_to_default_group(lv_indev_t* indev) {
    if (!indev) {
        return;
    }
    if (active_keypad_group) {
        lv_indev_set_group(indev, active_keypad_group);
        return;
    }
    if (!lv_group_get_default()) {
        lv_group_set_default(lv_group_create());
    }
    lv_indev_set_group(indev, lv_group_get_default());
}

void discover_keypads(lv_display_t* display) {
    const char* configured_device = APP_KEY_INPUT_DEVICE;
    if (configured_device[0] != '\0') {
        const std::string configured(configured_device);
        if (std::find(opened_keypad_paths.begin(), opened_keypad_paths.end(), configured) ==
            opened_keypad_paths.end()) {
            auto* indev = try_create_keypad(configured_device);
            if (indev) {
                opened_keypad_paths.push_back(configured);
                lv_indev_set_display(indev, display);
                bind_to_default_group(indev);
            }
        }
        return;
    }

    auto* dir = opendir("/dev/input");
    if (!dir) {
        return;
    }

    while (auto* entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) {
            continue;
        }

        std::string path = "/dev/input/";
        path += entry->d_name;
        if (std::find(opened_keypad_paths.begin(), opened_keypad_paths.end(), path) !=
            opened_keypad_paths.end()) {
            continue;
        }
        auto* indev = try_create_keypad(path.c_str());
        if (indev) {
            opened_keypad_paths.push_back(path);
            lv_indev_set_display(indev, display);
            bind_to_default_group(indev);
        }
    }

    closedir(dir);
}

void keypad_rescan_cb(lv_timer_t*) {
    if (input_display != nullptr) {
        discover_keypads(input_display);
    }
}
#endif

} // namespace

uint32_t map_key_code(uint16_t linux_key_code, bool text_entry_focused) {
#if defined(__linux__)
    return map_shell_key(linux_key_code, text_entry_focused || text_entry_active(), false, false);
#else
    LV_UNUSED(linux_key_code);
    LV_UNUSED(text_entry_focused);
    return 0;
#endif
}

void init_key_input(lv_display_t* display) {
#if !USE_DESKTOP
    input_display = display;
    discover_keypads(display);
    // Hotplug: the WebUI keypad and a re-plugged USB keyboard create new evdev
    // nodes at runtime; rescan so they are picked up without restarting.
    if (keypad_rescan_timer == nullptr) {
        keypad_rescan_timer = lv_timer_create(keypad_rescan_cb, 1500, nullptr);
    }
#else
    LV_UNUSED(display);
#endif
}

void set_active_group(lv_group_t* group) {
    active_keypad_group = group;
    // lv_indev_set_group only applies to keypad and encoder devices, so a
    // pointer device is left alone.
    for (lv_indev_t* indev = lv_indev_get_next(nullptr); indev != nullptr; indev = lv_indev_get_next(indev)) {
        lv_indev_set_group(indev, group);
    }
}

void attach_key_router(lv_indev_t* indev) {
    if (!indev || lv_indev_get_type(indev) != LV_INDEV_TYPE_KEYPAD) {
        return;
    }

    lv_indev_add_event_cb(indev, key_event_cb, LV_EVENT_KEY, nullptr);
}

void set_key_release_listener(KeyReleaseListener listener, void* user_data) {
    key_release_listener = listener;
    key_release_listener_user_data = user_data;
}

void clear_key_release_listener(KeyReleaseListener listener, void* user_data) {
    if (key_release_listener == listener && key_release_listener_user_data == user_data) {
        key_release_listener = nullptr;
        key_release_listener_user_data = nullptr;
    }
}

void set_global_key_listener(GlobalKeyListener listener, void* user_data) {
    global_key_listener = listener;
    global_key_listener_user_data = user_data;
}

void clear_global_key_listener(GlobalKeyListener listener, void* user_data) {
    if (global_key_listener == listener && global_key_listener_user_data == user_data) {
        global_key_listener = nullptr;
        global_key_listener_user_data = nullptr;
    }
}

const char* describe_key(uint32_t key) {
    switch (key) {
    case LV_KEY_ESC:
        return "Esc";
    case LV_KEY_ENTER:
        return "Enter";
    case LV_KEY_BACKSPACE:
        return "Backspace";
    case LV_KEY_DEL:
        return "Delete";
    case LV_KEY_UP:
        return "Up";
    case LV_KEY_DOWN:
        return "Down";
    case LV_KEY_LEFT:
        return "Left";
    case LV_KEY_RIGHT:
        return "Right";
    case LV_KEY_HOME:
        return "Home";
    case LV_KEY_END:
        return "End";
    case LV_KEY_PREV:
        return "PageUp";
    case LV_KEY_NEXT:
        return "PageDown";
    case kKeyPrintScreen:
        return "PrintScreen";
    case kKeyHelp:
        return "Help";
    default:
        break;
    }

    static char buffer[24];
    if (key >= 32 && key <= 126) {
        std::snprintf(buffer, sizeof(buffer), "%c", static_cast<char>(key));
    }
    else {
        std::snprintf(buffer, sizeof(buffer), "Key_%u", key);
    }
    return buffer;
}

} // namespace platform
