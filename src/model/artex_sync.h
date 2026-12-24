// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace model {

// Largest traffic ingest body ARTEX accepts.
constexpr std::size_t kMaxTrafficBodyBytes = 32u * 1024u * 1024u;

// `POST /api/assets` body: {"task_id":<id>,"assets":[...]}.
//   {"type":"ip","ip":..,"bound_domains":[..],"open_ports":[{"port":..,"service":..}]}
//   {"type":"service","url":..,"service_ip":..,"technologies":[]}   (HTTP ports)
//   {"type":"service","ip":..,"port":..,"service_name":..}          (other ports)
//   {"type":"root_domain","domain":..}                              (hostnames)
// Assets are deduplicated; `task_id` is a JSON number when it is numeric and
// a string otherwise. Wi-Fi observations have no ARTEX asset type, so they
// contribute nothing; the parameter keeps the full capture in one call.
// Empty + error when there is no task id or no asset to send.
std::string build_assets_body(const std::string& task_id, const std::vector<WifiObservation>& wifi_rows,
                              const std::vector<NmapHost>& nmap_hosts, std::string* error = nullptr);

// `POST /api/tasks/{id}/scope` body: {"kind":..,"value":..,"reason":..}.
// `kind` must be ip, root_domain, subdomain, cidr or company. Empty + error
// for any other kind or an empty value.
std::string build_scope_body(const std::string& kind, const std::string& value,
                             const std::string& reason = "ARTEX Pocket field capture",
                             std::string* error = nullptr);

// `POST /api/traffic/ingest` body: {"exchanges":[...]} built from the given
// JSON objects (ARTEX `traffic.ExternalExchange` shape). Every exchange needs a
// non-empty `method` and `url`; Authorization/Cookie style headers are masked
// before the body leaves the device. Empty + error for an invalid exchange, an
// empty list or a body above kMaxTrafficBodyBytes.
std::string build_traffic_ingest_body(const std::vector<std::string>& exchange_json_objects,
                                      std::string* error = nullptr);

// "N assets: X ip, Y service, Z root_domain; M open ports" for an assets body.
std::string sync_summary(const std::string& assets_body);

} // namespace model
