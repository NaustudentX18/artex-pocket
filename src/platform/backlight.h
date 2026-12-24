// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

namespace platform {

// Writes `percent` (0..100) to the first writable
// /sys/class/backlight/*/brightness, scaled by max_brightness. Returns false
// when the device has no backlight node or the write is not permitted (the
// setting then only persists, it does not fail the caller).
bool set_backlight_percent(int percent);

} // namespace platform
