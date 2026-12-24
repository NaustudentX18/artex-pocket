// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace platform {

// Parses `btmgmt find` output: "hci0 dev_found: <mac> type <type> rssi <n>
// flags 0x...." lines plus the "name <text>" tails btmgmt prints for named
// devices. Devices are merged by MAC (lower-cased), the latest non-zero RSSI
// and the first non-empty name win, and the result is sorted by MAC.
std::vector<model::BleObservation> parse_btmgmt_find(const std::string& text);

// Runs `btmgmt find` as root and parses whatever it printed before the
// timeout; btmgmt keeps discovering until it is stopped, so the timeout is the
// normal end of a scan. Empty + error when btmgmt cannot run or fails early.
std::vector<model::BleObservation> scan_ble(int timeout_ms = 8000, std::string* error = nullptr);

// CSV with header mac,name,flags,rssi.
bool export_ble_csv(const std::string& path, const std::vector<model::BleObservation>& rows,
                    std::string* error = nullptr);

} // namespace platform
