// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <string>
#include <vector>

namespace platform {

// One channel of a wireless PHY, parsed from `iw phy <phy> info`.
struct HopChannel {
    int channel{0};
    int freq_mhz{0};
    char band{'?'}; // '2' = 2.4 GHz, '5' = 5 GHz, '6' = 6 GHz
    bool disabled{false};
};

// Parses the "Frequencies:" sections of `iw phy <phy> info`. Entries are
// kept in output order, duplicates of the same frequency and channel dropped.
std::vector<HopChannel> parse_iw_phy_channels(const std::string& text);

// Channel order for the hopper: disabled channels are skipped and the
// 2.4/5/6 GHz bands are interleaved. Channel numbers are unique in the plan;
// when a 6 GHz number collides with a lower band, the lower band wins because
// `iw ... set channel` takes a number.
std::vector<int> make_hop_plan(const std::vector<HopChannel>& channels);

// Kernel interface names: 1..15 chars of [A-Za-z0-9._-], never leading '-'.
bool valid_interface_name(const std::string& iface);

// Picks the adapter that may enter monitor mode. `usb_wireless` must be the
// list from usb_wireless_interfaces(): ONLY a USB wireless adapter may be put
// in monitor mode, never the onboard radio (wlan0). The default-route uplink
// is never a candidate. Empty + error when there is no such interface,
// including when the uplink cannot be determined.
std::string select_monitor_interface(const std::vector<std::string>& usb_wireless,
                                     const std::string& default_iface, std::string* error);

// `iw dev <iface> set type monitor` + `ip link set <iface> up` (as root).
bool monitor_start(const std::string& iface, std::string* error);

// Restores managed mode: link down, `set type managed`, link up (as root).
bool monitor_stop(const std::string& iface, std::string* error);

// /bin/sh script that hops `iface` over `channels` in a loop. Empty when the
// interface name is unsafe or no channel is usable.
std::string channel_hop_script(const std::string& iface, const std::vector<int>& channels);

} // namespace platform
