// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/field_capture.h"
#include "platform/ble_scan.h"
#include "platform/nmap_scan.h"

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
    std::string pattern = "/tmp/artex-pocket-scans-XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    if (::mkdtemp(buffer.data()) == nullptr) {
        return {};
    }
    return std::string(buffer.data());
}

} // namespace

TEST(parse_btmgmt_find_merges_by_mac) {
    const std::string text = read_fixture("btmgmt.txt");
    CHECK(!text.empty());

    const std::vector<model::BleObservation> devices = platform::parse_btmgmt_find(text);
    CHECK_EQ(devices.size(), static_cast<std::size_t>(3));
    if (devices.size() != 3) {
        return;
    }

    CHECK_EQ(devices[0].mac, std::string("00:1a:7d:da:71:13"));
    CHECK_EQ(devices[0].name, std::string("Living Room Speaker"));
    CHECK_EQ(devices[0].flags, std::string("0x0000"));
    CHECK_EQ(devices[0].rssi, -55);

    CHECK_EQ(devices[1].mac, std::string("5c:f3:70:aa:bb:cc"));
    CHECK_EQ(devices[1].name, std::string("")); // unnamed device
    CHECK_EQ(devices[1].rssi, -82);

    CHECK_EQ(devices[2].mac, std::string("a4:c1:38:12:34:56"));
    CHECK_EQ(devices[2].name, std::string("Tile Mate"));
    CHECK_EQ(devices[2].flags, std::string("0x0004")); // tracker advert flags
    CHECK_EQ(devices[2].rssi, -61);                    // latest non-zero RSSI wins
}

TEST(export_ble_csv_writes_one_row_per_device) {
    const std::string text = read_fixture("btmgmt.txt");
    CHECK(!text.empty());
    const std::string root = make_temp_dir();
    CHECK(!root.empty());

    std::string error;
    const std::string path = root + "/ble.csv";
    CHECK(platform::export_ble_csv(path, platform::parse_btmgmt_find(text), &error));
    CHECK_EQ(read_file(path),
             std::string("mac,name,flags,rssi\n"
                         "00:1a:7d:da:71:13,Living Room Speaker,0x0000,-55\n"
                         "5c:f3:70:aa:bb:cc,,0x0000,-82\n"
                         "a4:c1:38:12:34:56,Tile Mate,0x0004,-61\n"));

    std::filesystem::remove_all(root);
}

TEST(parse_nmap_xml_reports_open_ports_only) {
    const std::string xml = read_fixture("nmap.xml");
    CHECK(!xml.empty());

    const std::vector<model::NmapHost> hosts = platform::parse_nmap_xml(xml);
    CHECK_EQ(hosts.size(), static_cast<std::size_t>(2)); // the down host is skipped
    if (hosts.size() != 2) {
        return;
    }

    CHECK_EQ(hosts[0].addr, std::string("192.168.4.20"));
    CHECK_EQ(hosts[0].hostnames.size(), static_cast<std::size_t>(2));
    if (hosts[0].hostnames.size() == 2) {
        CHECK_EQ(hosts[0].hostnames[0], std::string("router.lan"));
        CHECK_EQ(hosts[0].hostnames[1], std::string("printer.example.lan"));
    }
    CHECK_EQ(hosts[0].open_ports.size(), static_cast<std::size_t>(2)); // 443 was closed
    if (hosts[0].open_ports.size() == 2) {
        CHECK_EQ(hosts[0].open_ports[0].port, 22);
        CHECK_EQ(hosts[0].open_ports[0].proto, std::string("tcp"));
        CHECK_EQ(hosts[0].open_ports[0].service, std::string("ssh"));
        CHECK_EQ(hosts[0].open_ports[1].port, 80);
        CHECK_EQ(hosts[0].open_ports[1].service, std::string("http"));
    }

    CHECK_EQ(hosts[1].addr, std::string("192.168.4.34"));
    CHECK(hosts[1].hostnames.empty());
    CHECK_EQ(hosts[1].open_ports.size(), static_cast<std::size_t>(2));
    if (hosts[1].open_ports.size() == 2) {
        CHECK_EQ(hosts[1].open_ports[0].port, 8080);
        CHECK_EQ(hosts[1].open_ports[0].proto, std::string("tcp"));
        CHECK_EQ(hosts[1].open_ports[0].service, std::string("http-proxy"));
        CHECK_EQ(hosts[1].open_ports[1].port, 53);
        CHECK_EQ(hosts[1].open_ports[1].proto, std::string("udp"));
        CHECK_EQ(hosts[1].open_ports[1].service, std::string("domain"));
    }
}

TEST(parse_nmap_hosts_merges_grepable_lines) {
    const std::string grepable =
        "# Nmap 7.80 scan initiated Mon Oct 23 12:00:00 2023 as: nmap -oG - 192.168.4.0/24\n"
        "Host: 192.168.4.20 (router.lan)\tStatus: Up\n"
        "Host: 192.168.4.20 (router.lan)\tPorts: 22/open/tcp//ssh///, 80/open/tcp//http///, "
        "443/closed/tcp//https///\tIgnored State: closed (997)\n"
        "Host: 192.168.4.34\tStatus: Up\n"
        "Host: 192.168.4.99\tStatus: Down\n";

    const std::vector<model::NmapHost> hosts = platform::parse_nmap_hosts(grepable);
    CHECK_EQ(hosts.size(), static_cast<std::size_t>(2));
    if (hosts.size() != 2) {
        return;
    }

    CHECK_EQ(hosts[0].addr, std::string("192.168.4.20"));
    CHECK_EQ(hosts[0].hostnames.size(), static_cast<std::size_t>(1));
    if (!hosts[0].hostnames.empty()) {
        CHECK_EQ(hosts[0].hostnames[0], std::string("router.lan"));
    }
    CHECK_EQ(hosts[0].open_ports.size(), static_cast<std::size_t>(2));
    if (hosts[0].open_ports.size() == 2) {
        CHECK_EQ(hosts[0].open_ports[0].port, 22);
        CHECK_EQ(hosts[0].open_ports[0].proto, std::string("tcp"));
        CHECK_EQ(hosts[0].open_ports[0].service, std::string("ssh"));
        CHECK_EQ(hosts[0].open_ports[1].port, 80);
        CHECK_EQ(hosts[0].open_ports[1].service, std::string("http"));
    }

    CHECK_EQ(hosts[1].addr, std::string("192.168.4.34"));
    CHECK(hosts[1].open_ports.empty());
}

TEST(valid_nmap_target_accepts_hosts_and_rejects_metacharacters) {
    CHECK(platform::valid_nmap_target("192.168.4.20"));
    CHECK(platform::valid_nmap_target("192.168.4.0/24"));
    CHECK(platform::valid_nmap_target("192.168.4.20/32"));
    CHECK(platform::valid_nmap_target("10.0.0.1-50"));
    CHECK(platform::valid_nmap_target("router.lan"));
    CHECK(platform::valid_nmap_target("printer.example.lan"));
    CHECK(platform::valid_nmap_target("fe80::1"));

    CHECK_FALSE(platform::valid_nmap_target(""));
    CHECK_FALSE(platform::valid_nmap_target("-oX"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.20; reboot"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.20 && ls"));
    CHECK_FALSE(platform::valid_nmap_target("$(whoami)"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.20`id`"));
    CHECK_FALSE(platform::valid_nmap_target("host|name"));
    CHECK_FALSE(platform::valid_nmap_target("a b"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.256"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.0/33"));
    CHECK_FALSE(platform::valid_nmap_target("192.168.4.0/24/8"));
    CHECK_FALSE(platform::valid_nmap_target("10.0.0.1-300"));
    CHECK_FALSE(platform::valid_nmap_target(".."));
}

TEST(run_nmap_refuses_invalid_target_and_preset) {
    std::string error;
    CHECK(platform::run_nmap("192.168.4.20; reboot", "top100", &error).empty());
    CHECK(!error.empty());
    error.clear();
    CHECK(platform::run_nmap("192.168.4.20", "everything", &error).empty());
    CHECK(error.find("preset") != std::string::npos);
}

TEST(export_nmap_csv_lists_open_ports) {
    const std::string xml = read_fixture("nmap.xml");
    CHECK(!xml.empty());
    const std::string root = make_temp_dir();
    CHECK(!root.empty());

    std::string error;
    const std::string path = root + "/nmap.csv";
    CHECK(platform::export_nmap_csv(path, platform::parse_nmap_xml(xml), &error));
    CHECK_EQ(read_file(path),
             std::string("addr,hostname,port,proto,service\n"
                         "192.168.4.20,router.lan,22,tcp,ssh\n"
                         "192.168.4.20,router.lan,80,tcp,http\n"
                         "192.168.4.34,,8080,tcp,http-proxy\n"
                         "192.168.4.34,,53,udp,domain\n"));

    std::filesystem::remove_all(root);
}
