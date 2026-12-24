// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/field_capture.h"
#include "model/wifi_packet.h"
#include "platform/wifi_monitor.h"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string read_fixture(const char* name) {
    const std::string candidates[] = {std::string("tests/fixtures/") + name,
                                      std::string("fixtures/") + name,
                                      std::string("../tests/fixtures/") + name};
    for (const auto& path : candidates) {
        std::ifstream in(path, std::ios::binary);
        if (in.is_open()) {
            std::ostringstream out;
            out << in.rdbuf();
            return out.str();
        }
    }
    return {};
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t newline = text.find('\n', pos);
        if (newline == std::string::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, newline - pos));
        pos = newline + 1;
    }
    return lines;
}

const platform::HopChannel* find_by_freq(const std::vector<platform::HopChannel>& channels,
                                         int freq_mhz) {
    for (const auto& channel : channels) {
        if (channel.freq_mhz == freq_mhz) {
            return &channel;
        }
    }
    return nullptr;
}

} // namespace

TEST(parse_iw_phy_channels_marks_disabled_and_bands) {
    const std::string text = read_fixture("iw_phy.txt");
    CHECK(!text.empty());

    const std::vector<platform::HopChannel> channels = platform::parse_iw_phy_channels(text);
    CHECK_EQ(channels.size(), static_cast<std::size_t>(12));
    if (channels.empty()) {
        return;
    }

    CHECK_EQ(channels[0].channel, 1);
    CHECK_EQ(channels[0].freq_mhz, 2412);
    CHECK_EQ(channels[0].band, '2');
    CHECK(!channels[0].disabled);

    const platform::HopChannel* disabled_24 = find_by_freq(channels, 2484);
    CHECK(disabled_24 != nullptr);
    if (disabled_24 != nullptr) {
        CHECK_EQ(disabled_24->channel, 14);
        CHECK(disabled_24->disabled);
    }

    const platform::HopChannel* five = find_by_freq(channels, 5180);
    CHECK(five != nullptr);
    if (five != nullptr) {
        CHECK_EQ(five->channel, 36);
        CHECK_EQ(five->band, '5');
        CHECK(!five->disabled);
    }

    const platform::HopChannel* disabled_five = find_by_freq(channels, 5825);
    CHECK(disabled_five != nullptr);
    if (disabled_five != nullptr) {
        CHECK_EQ(disabled_five->channel, 165);
        CHECK(disabled_five->disabled);
    }

    const platform::HopChannel* six = find_by_freq(channels, 5955);
    CHECK(six != nullptr);
    if (six != nullptr) {
        CHECK_EQ(six->channel, 1);
        CHECK_EQ(six->band, '6');
    }
}

TEST(make_hop_plan_interleaves_bands_and_skips_disabled) {
    const std::string text = read_fixture("iw_phy.txt");
    CHECK(!text.empty());

    const std::vector<int> plan =
        platform::make_hop_plan(platform::parse_iw_phy_channels(text));
    const std::vector<int> expected{1, 36, 2, 40, 45, 3, 149, 6, 11};
    CHECK(plan == expected);
    if (plan != expected) {
        std::string got;
        for (int channel : plan) {
            got += std::to_string(channel) + " ";
        }
        test_report_failure(__FILE__, __LINE__, "hop plan was: " + got);
    }
}

TEST(select_monitor_interface_refuses_the_uplink) {
    std::string error;
    CHECK_EQ(platform::select_monitor_interface({"wlan0", "wlan1"}, "wlan0", &error),
             std::string("wlan1"));
    CHECK_EQ(error, std::string(""));

    error.clear();
    CHECK(platform::select_monitor_interface({"wlan0"}, "wlan0", &error).empty());
    CHECK(!error.empty());

    error.clear();
    CHECK(platform::select_monitor_interface({"wlan0", "wlan1"}, "", &error).empty());
    CHECK(!error.empty());

    error.clear();
    CHECK(platform::select_monitor_interface({}, "wlan0", &error).empty());
    CHECK(!error.empty());

    // Only the USB adapter list is a candidate: with an ethernet uplink the
    // onboard wlan0 must still be refused when it is not USB.
    error.clear();
    CHECK(platform::select_monitor_interface({"wlan1"}, "eno2", &error) == std::string("wlan1"));
    error.clear();
    CHECK(platform::select_monitor_interface({}, "eno2", &error).empty());
    CHECK(error.find("USB") != std::string::npos);
    // Invalid names are never candidates.
    CHECK(platform::select_monitor_interface({"-x", "wlan1"}, "eno2", &error) == std::string("wlan1"));
}

TEST(channel_hop_script_validates_inputs) {
    const std::string script = platform::channel_hop_script("wlan1", {1, 6, 11});
    CHECK(script.find("IFACE='wlan1'") != std::string::npos);
    CHECK(script.find("set channel 1") != std::string::npos);
    CHECK(script.find("set channel 6") != std::string::npos);
    CHECK(script.find("set channel 11") != std::string::npos);
    CHECK(script.find("while true") != std::string::npos);

    CHECK(platform::channel_hop_script("wlan1; rm -rf /", {1}).empty());
    CHECK(platform::channel_hop_script("-o", {1}).empty());
    CHECK(platform::channel_hop_script("wlan1", {}).empty());
    CHECK(platform::channel_hop_script("wlan1", {0, -3}).empty());
}

TEST(monitor_start_stop_refuse_unsafe_interface_names) {
    std::string error;
    CHECK(!platform::monitor_start("wlan1; reboot", &error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!platform::monitor_stop("-o", &error));
    CHECK(!error.empty());
}

TEST(tcpdump_lines_classify_frames_and_count) {
    const std::string text = read_fixture("tcpdump_lines.txt");
    CHECK(!text.empty());
    const std::vector<std::string> lines = split_lines(text);
    CHECK(lines.size() > 10);

    model::PacketSummary summary;
    for (const auto& line : lines) {
        model::add_to_summary(summary, model::parse_tcpdump_80211_line(line));
    }

    CHECK_EQ(summary.total, 11LL);
    CHECK_EQ(summary.mgmt, 8LL);
    CHECK_EQ(summary.data, 1LL);
    CHECK_EQ(summary.ctrl, 2LL);
    CHECK_EQ(summary.probe_req, 3LL);
    CHECK_EQ(summary.beacon, 2LL);
    CHECK_EQ(summary.deauth, 1LL);
    CHECK_EQ(summary.assoc, 2LL);

    const model::ParsedPacket beacon = model::parse_tcpdump_80211_line(lines[1]);
    CHECK(beacon.ok);
    CHECK_EQ(beacon.type, std::string("mgmt"));
    CHECK_EQ(beacon.subtype, std::string("Beacon"));
    CHECK_EQ(beacon.ssid, std::string("CoffeeHouse Guest"));
    CHECK_EQ(beacon.bssid, std::string("aa:bb:cc:00:00:01"));
    CHECK_EQ(beacon.src, std::string("aa:bb:cc:00:00:01"));
    CHECK_EQ(beacon.dst, std::string("ff:ff:ff:ff:ff:ff"));
    CHECK_EQ(beacon.channel, 1);
    CHECK_EQ(beacon.rssi_dbm, -45);
    CHECK(beacon.beacon);
    CHECK(!beacon.probe_request);

    const model::ParsedPacket five_ghz = model::parse_tcpdump_80211_line(lines[4]);
    CHECK(five_ghz.ok);
    CHECK_EQ(five_ghz.channel, 36);
    CHECK_EQ(five_ghz.subtype, std::string("DeAuth"));
    CHECK(five_ghz.deauth);

    // An SSID full of frame keywords must not reclassify the frame.
    const model::ParsedPacket keyword_ssid = model::parse_tcpdump_80211_line(lines[9]);
    CHECK(keyword_ssid.ok);
    CHECK_EQ(keyword_ssid.type, std::string("mgmt"));
    CHECK_EQ(keyword_ssid.subtype, std::string("Beacon"));
    CHECK_EQ(keyword_ssid.ssid, std::string("Public Auth Data"));

    const model::ParsedPacket banner = model::parse_tcpdump_80211_line(lines[0]);
    CHECK(!banner.ok);
    const model::ParsedPacket trailer = model::parse_tcpdump_80211_line(lines[12]);
    CHECK(!trailer.ok);
}

TEST(probe_rows_dedupe_by_source_and_ssid) {
    const std::string text = read_fixture("tcpdump_lines.txt");
    CHECK(!text.empty());

    const std::vector<model::ProbeObservation> rows = model::probe_rows_from_text(text);
    CHECK_EQ(rows.size(), static_cast<std::size_t>(2));
    if (rows.size() != 2) {
        return;
    }
    CHECK_EQ(rows[0].ssid, std::string("LabNet-5G"));
    CHECK_EQ(rows[0].src, std::string("de:ad:be:ef:00:01"));
    CHECK_EQ(rows[0].bssid, std::string("ff:ff:ff:ff:ff:ff"));
    CHECK_EQ(rows[0].rssi_dbm, -52);

    CHECK_EQ(rows[1].ssid, std::string(""));
    CHECK_EQ(rows[1].src, std::string("de:ad:be:ef:00:02"));
    CHECK_EQ(rows[1].rssi_dbm, -60);
}

TEST(tcpdump_device_format_without_space_before_dBm) {
    // Real FogoPuter tcpdump -nn -l -e output writes "-84dBm signal" (no space).
    const std::string line =
        "14:40:17.085965 1.0 Mb/s 2412 MHz 11b -84dBm signal BSSID:32:23:51:51:ba:a2 "
        "DA:ff:ff:ff:ff:ff:ff SA:32:23:51:51:ba:a2 Beacon () [1.0* 2.0 5.5] ESS CH: 1, PRIVACY";
    const model::ParsedPacket packet = model::parse_tcpdump_80211_line(line);
    CHECK(packet.ok);
    CHECK_EQ(packet.type, std::string("mgmt"));
    CHECK_EQ(packet.subtype, std::string("Beacon"));
    CHECK(packet.beacon);
    CHECK_EQ(packet.rssi_dbm, -84);
    CHECK_EQ(packet.channel, 1);
    CHECK_EQ(packet.bssid, std::string("32:23:51:51:ba:a2"));
    model::PacketSummary summary;
    model::add_to_summary(summary, packet);
    CHECK_EQ(summary.total, 1);
    CHECK_EQ(summary.beacon, 1);
    CHECK_EQ(summary.mgmt, 1);
}
