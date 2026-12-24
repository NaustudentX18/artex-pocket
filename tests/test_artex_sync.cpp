// SPDX-License-Identifier: AGPL-3.0-only
#include "test_support.h"

#include "model/artex_sync.h"
#include "model/field_capture.h"

#include <string>
#include <vector>

namespace {

model::OpenPort port(int number, const std::string& proto, const std::string& service) {
    model::OpenPort open_port;
    open_port.port = number;
    open_port.proto = proto;
    open_port.service = service;
    return open_port;
}

model::NmapHost host(const std::string& addr, const std::vector<std::string>& hostnames,
                     const std::vector<model::OpenPort>& ports) {
    model::NmapHost result;
    result.addr = addr;
    result.hostnames = hostnames;
    result.open_ports = ports;
    return result;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

} // namespace

TEST(build_assets_body_matches_artex_asset_shapes) {
    const std::vector<model::NmapHost> hosts{
        host("192.168.4.20", {"router.lan"}, {port(22, "tcp", "ssh"), port(80, "tcp", "http")})};

    std::string error;
    const std::string body = model::build_assets_body("42", {}, hosts, &error);
    CHECK_EQ(error, std::string(""));
    CHECK_EQ(body,
             std::string(R"({"task_id":42,"assets":[)"
                         R"({"type":"ip","ip":"192.168.4.20","bound_domains":["router.lan"],)"
                         R"("open_ports":[{"port":22,"service":"ssh"},{"port":80,"service":"http"}]},)"
                         R"({"type":"service","ip":"192.168.4.20","port":22,"service_name":"ssh"},)"
                         R"({"type":"service","url":"http://192.168.4.20:80/","service_ip":"192.168.4.20","technologies":[]},)"
                         R"({"type":"root_domain","domain":"router.lan"}]})"));

    CHECK_EQ(model::sync_summary(body),
             std::string("4 assets: 1 ip, 2 service, 1 root_domain; 2 open ports"));
}

TEST(build_assets_body_dedupes_hosts_ports_and_domains) {
    const model::NmapHost duplicated =
        host("10.0.0.5", {"printer.example.lan", "printer.example.lan"},
             {port(443, "tcp", "https"), port(22, "tcp", "ssh"), port(22, "tcp", "ssh")});
    const std::vector<model::NmapHost> hosts{duplicated, duplicated,
                                             host("", {"ghost.lan"}, {port(80, "tcp", "http")})};

    std::string error;
    const std::string body = model::build_assets_body("task-7", {}, hosts, &error);
    CHECK_EQ(body,
             std::string(R"({"task_id":"task-7","assets":[)"
                         R"({"type":"ip","ip":"10.0.0.5","bound_domains":["printer.example.lan"],)"
                         R"("open_ports":[{"port":443,"service":"https"},{"port":22,"service":"ssh"}]},)"
                         R"({"type":"service","url":"https://10.0.0.5:443/","service_ip":"10.0.0.5","technologies":[]},)"
                         R"({"type":"service","ip":"10.0.0.5","port":22,"service_name":"ssh"},)"
                         R"({"type":"root_domain","domain":"example.lan"}]})"));
}

TEST(build_assets_body_errors_when_nothing_to_send) {
    std::string error;
    CHECK(model::build_assets_body("42", {}, {}, &error).empty());
    CHECK(!error.empty());

    error.clear();
    model::WifiObservation ap;
    ap.bssid = "00:11:22:33:44:55";
    ap.ssid = "CoffeeHouse Guest";
    CHECK(model::build_assets_body("42", {ap}, {}, &error).empty());
    CHECK(!error.empty()); // Wi-Fi rows are not ARTEX assets

    error.clear();
    CHECK(model::build_assets_body("", {}, {host("10.0.0.1", {}, {})}, &error).empty());
    CHECK(!error.empty());

    error.clear();
    // A reachable host with no open port is still an IP asset.
    CHECK_EQ(model::build_assets_body("42", {}, {host("10.0.0.1", {}, {})}, &error),
             std::string(R"({"task_id":42,"assets":[{"type":"ip","ip":"10.0.0.1",)"
                         R"("bound_domains":[],"open_ports":[]}]})"));
    CHECK_EQ(error, std::string(""));
}

TEST(build_scope_body_enforces_the_kind_whitelist) {
    std::string error;
    CHECK_EQ(model::build_scope_body("ip", "192.168.4.20", "ARTEX Pocket field capture", &error),
             std::string(R"({"kind":"ip","value":"192.168.4.20","reason":"ARTEX Pocket field capture"})"));
    CHECK_EQ(model::build_scope_body("cidr", "192.168.4.0/24", "lab sweep", &error),
             std::string(R"({"kind":"cidr","value":"192.168.4.0/24","reason":"lab sweep"})"));
    CHECK_EQ(model::build_scope_body("root_domain", "example.lan", "", &error),
             std::string(R"({"kind":"root_domain","value":"example.lan","reason":"ARTEX Pocket field capture"})"));
    for (const char* kind : {"ip", "root_domain", "subdomain", "cidr", "company"}) {
        CHECK(!model::build_scope_body(kind, "value", "", &error).empty());
    }

    error.clear();
    CHECK(model::build_scope_body("port", "80", "", &error).empty());
    CHECK(error.find("port") != std::string::npos);

    error.clear();
    CHECK(model::build_scope_body("ip", "", "", &error).empty());
    CHECK(!error.empty());
}

TEST(build_traffic_ingest_body_masks_secrets_and_validates) {
    const std::string exchange =
        R"({"method":"GET","url":"http://192.168.4.20/","status":200,)"
        R"("requestHeaders":{"Authorization":"Bearer super-secret","Accept":"*/*"},)"
        R"("requestBody":"","responseHeaders":{"Set-Cookie":"session=abc"},"responseBody":"ok"})";

    std::string error;
    const std::string body = model::build_traffic_ingest_body({exchange}, &error);
    CHECK_EQ(error, std::string(""));
    CHECK(contains(body, R"("exchanges":[)"));
    CHECK(contains(body, R"("method":"GET")"));
    CHECK(contains(body, R"("url":"http://192.168.4.20/")"));
    CHECK(contains(body, R"("status":200)"));
    CHECK(contains(body, R"("Authorization":"***")"));
    CHECK(contains(body, R"("Set-Cookie":"***")"));
    CHECK(contains(body, R"("Accept":"*/*")"));
    CHECK(!contains(body, "super-secret"));
    CHECK(!contains(body, "session=abc"));

    error.clear();
    CHECK(model::build_traffic_ingest_body({}, &error).empty());
    CHECK(!error.empty());

    error.clear();
    CHECK(model::build_traffic_ingest_body({R"({"url":"http://a/"})"}, &error).empty());
    CHECK(error.find("method") != std::string::npos);

    error.clear();
    CHECK(model::build_traffic_ingest_body({R"({"method":"GET"})"}, &error).empty());
    CHECK(error.find("url") != std::string::npos);

    error.clear();
    CHECK(model::build_traffic_ingest_body({R"({"method":"","url":"http://a/"})"}, &error).empty());
    CHECK(!error.empty());

    error.clear();
    CHECK(model::build_traffic_ingest_body({"[1,2]"}, &error).empty());
    CHECK(!error.empty());

    error.clear();
    CHECK(model::build_traffic_ingest_body({"not json"}, &error).empty());
    CHECK(!error.empty());
}

TEST(build_traffic_ingest_body_caps_at_32_mib) {
    const std::string huge(33u * 1024u * 1024u, 'x');
    const std::string exchange =
        R"({"method":"GET","url":"http://192.168.4.20/","responseBody":")" + huge + R"("})";

    std::string error;
    CHECK(model::build_traffic_ingest_body({exchange}, &error).empty());
    CHECK(error.find("32 MiB") != std::string::npos);
}

TEST(sync_summary_counts_assets_and_ports) {
    CHECK_EQ(model::sync_summary("not json"),
             std::string("0 assets: 0 ip, 0 service, 0 root_domain; 0 open ports"));
    CHECK_EQ(model::sync_summary(R"({"assets":[{"type":"ip","open_ports":[{"port":80}]}]})"),
             std::string("1 assets: 1 ip, 0 service, 0 root_domain; 1 open ports"));
}

TEST(build_assets_body_root_domain_uses_last_two_labels) {
    const std::vector<model::NmapHost> hosts{
        host("10.0.0.9", {"api.lab.example.com"}, {port(443, "tcp", "https")})};
    std::string error;
    const std::string body = model::build_assets_body("42", {}, hosts, &error);
    CHECK_EQ(error, std::string(""));
    CHECK(body.find(R"({"type":"root_domain","domain":"example.com"})") != std::string::npos);
    CHECK(body.find(R"("domain":"lab.example.com")") == std::string::npos);
}

TEST(build_traffic_ingest_body_masks_x_api_key_and_string_headers) {
    const std::string exchange =
        R"({"method":"GET","url":"http://10.0.0.5/","status":200,)"
        R"("requestHeaders":{"Host":"10.0.0.5","X-API-Key":"key123","Authorization":"Bearer tok"},)"
        R"("requestBody":"","responseHeaders":"Set-Cookie: sid=abc\r\nContent-Type: text/plain\r\n",)"
        R"("responseBody":"ok"})";
    std::string error;
    const std::string body = model::build_traffic_ingest_body({exchange}, &error);
    CHECK_EQ(error, std::string(""));
    CHECK(body.find("key123") == std::string::npos);
    CHECK(body.find("tok") == std::string::npos);
    CHECK(body.find("sid=abc") == std::string::npos);
    CHECK(body.find("text/plain") != std::string::npos);
}
