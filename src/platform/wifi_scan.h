// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace platform {

// Parses the stdout of `iw dev <if> scan`. Blocks are keyed by their
// "BSS <mac>(...)" line; a block without a valid BSSID, frequency or signal is
// malformed and skipped. A hidden network yields an empty ssid. Results are
// sorted by RSSI (strongest first, then BSSID).
std::vector<model::WifiObservation> parse_iw_scan(const std::string& text);

// Runs `iw dev <iface> scan` (never monitor mode) and parses it. Empty +
// error when iface is not a valid kernel name, iw cannot run, or exits non-zero.
std::vector<model::WifiObservation> scan_wifi(const std::string& iface, bool as_root = true,
                                              std::string* error = nullptr);

// CSV with header bssid,ssid,security,channel,freq_mhz,rssi_dbm.
bool export_wifi_csv(const std::string& path, const std::vector<model::WifiObservation>& rows,
                     std::string* error = nullptr);

// Wireless interface names from /sys/class/net/*/wireless, sorted.
std::vector<std::string> wireless_interfaces();

// The subset of wireless_interfaces() whose device sits on the USB bus
// (/sys/class/net/<if>/device resolves under /sys/.../usb). Only these may
// enter monitor mode; the onboard radio is never a monitor candidate.
std::vector<std::string> usb_wireless_interfaces();

// Interface of the default (lowest metric, up) IPv4 route, from
// /proc/net/route; empty when there is none.
std::string default_route_interface();

} // namespace platform
