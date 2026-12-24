// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/field_capture.h"
#include "platform/wifi_scan.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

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

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string make_temp_dir() {
    std::string pattern = "/tmp/artex-pocket-wifi-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        return {};
    }
    return std::string(buffer.data());
}

} // namespace

TEST(parse_iw_scan_fixture_sorts_and_labels) {
    const std::string text = read_fixture("iw_scan.txt");
    CHECK(!text.empty());

    const std::vector<model::WifiObservation> rows = platform::parse_iw_scan(text);
    CHECK_EQ(rows.size(), static_cast<std::size_t>(6));
    if (rows.size() != 6) {
        return;
    }

    CHECK_EQ(rows[0].bssid, std::string("00:11:22:33:44:55"));
    CHECK_EQ(rows[0].ssid, std::string("CoffeeHouse Guest"));
    CHECK_EQ(rows[0].security, std::string("open"));
    CHECK_EQ(rows[0].channel, 1);
    CHECK_EQ(rows[0].freq_mhz, 2412);
    CHECK_EQ(rows[0].rssi_dbm, -42);

    CHECK_EQ(rows[1].ssid, std::string("LabNet-5G"));
    CHECK_EQ(rows[1].security, std::string("WPA2"));
    CHECK_EQ(rows[1].channel, 36);
    CHECK_EQ(rows[1].freq_mhz, 5180);
    CHECK_EQ(rows[1].rssi_dbm, -55);

    CHECK_EQ(rows[2].ssid, std::string("")); // hidden network
    CHECK_EQ(rows[2].security, std::string("WPA2"));
    CHECK_EQ(rows[2].channel, 3);
    CHECK_EQ(rows[2].freq_mhz, 2422);
    CHECK_EQ(rows[2].rssi_dbm, -60);

    CHECK_EQ(rows[3].ssid, std::string("SecureMesh"));
    CHECK_EQ(rows[3].security, std::string("WPA3"));
    CHECK_EQ(rows[3].channel, 149);
    CHECK_EQ(rows[3].freq_mhz, 5745);

    CHECK_EQ(rows[4].ssid, std::string("PrinterSetup"));
    CHECK_EQ(rows[4].security, std::string("WPS"));
    CHECK_EQ(rows[4].channel, 6);
    CHECK_EQ(rows[4].freq_mhz, 2437);

    CHECK_EQ(rows[5].ssid, std::string("OldRouter"));
    CHECK_EQ(rows[5].security, std::string("WEP"));
    CHECK_EQ(rows[5].channel, 11);
    CHECK_EQ(rows[5].freq_mhz, 2462);
    CHECK_EQ(rows[5].rssi_dbm, -80);

    for (const auto& row : rows) {
        CHECK(row.ssid != "MalformedBlock"); // block header was not a MAC
        CHECK(row.ssid != "NoSignalReported"); // block had no signal
    }
}

TEST(export_wifi_csv_escapes_and_writes_header) {
    const std::string root = make_temp_dir();
    CHECK(!root.empty());

    std::vector<model::WifiObservation> rows;
    model::WifiObservation first;
    first.bssid = "00:11:22:33:44:55";
    first.ssid = "CoffeeHouse Guest";
    first.security = "open";
    first.channel = 1;
    first.freq_mhz = 2412;
    first.rssi_dbm = -42;
    rows.push_back(first);

    model::WifiObservation second;
    second.bssid = "00:11:22:33:44:66";
    second.ssid = "Guest, \"Free\"";
    second.security = "WPA2";
    second.channel = 36;
    second.freq_mhz = 5180;
    second.rssi_dbm = -55;
    rows.push_back(second);

    std::string error;
    const std::string path = root + "/scan.csv";
    CHECK(platform::export_wifi_csv(path, rows, &error));
    CHECK_EQ(read_file(path),
             std::string("bssid,ssid,security,channel,freq_mhz,rssi_dbm\n"
                         "00:11:22:33:44:55,CoffeeHouse Guest,open,1,2412,-42\n"
                         "00:11:22:33:44:66,\"Guest, \"\"Free\"\"\",WPA2,36,5180,-55\n"));

    std::filesystem::remove_all(root);
}

TEST(wireless_interfaces_are_sorted_and_default_route_is_a_name) {
    const std::vector<std::string> interfaces = platform::wireless_interfaces();
    CHECK(std::is_sorted(interfaces.begin(), interfaces.end()));
    for (const auto& iface : interfaces) {
        CHECK(!iface.empty());
        CHECK(iface.find(' ') == std::string::npos);
    }

    const std::string uplink = platform::default_route_interface();
    CHECK(uplink.find(' ') == std::string::npos);
    CHECK(uplink.find('\t') == std::string::npos);
}
