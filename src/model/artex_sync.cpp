// SPDX-License-Identifier: AGPL-3.0-only
#include "model/artex_sync.h"

#include "cJSON.h"
#include "mask.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>

namespace model {
namespace {

void set_error(std::string* error, const std::string& text) {
    if (error != nullptr) {
        *error = text;
    }
}

std::string lower(std::string value) {
    for (char& c : value) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return value;
}

bool all_digits(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c)) != 0;
    });
}

bool is_http_port(const OpenPort& port) {
    if (port.port == 80 || port.port == 443 || port.port == 8080 || port.port == 8443) {
        return true;
    }
    const std::string service = lower(port.service);
    return service == "http" || service == "https";
}

// Last two labels of a hostname; empty for a single label or an address.
std::string root_domain(const std::string& hostname) {
    std::string name = hostname;
    while (!name.empty() && name.back() == '.') {
        name.pop_back();
    }
    if (name.empty() || all_digits(name.substr(name.find_last_of('.') + 1))) {
        return {};
    }
    std::size_t labels = 1;
    for (char c : name) {
        if (c == '.') {
            ++labels;
        }
    }
    if (labels < 2) {
        return {};
    }
    // Last two labels only: api.lab.example.com -> example.com.
    const std::size_t last_dot = name.rfind('.');
    const std::size_t prev_dot = last_dot == std::string::npos || last_dot == 0
                                     ? std::string::npos
                                     : name.rfind('.', last_dot - 1);
    return prev_dot == std::string::npos ? name : name.substr(prev_dot + 1);
}

std::string print_compact(cJSON* value) {
    char* text = cJSON_PrintUnformatted(value);
    std::string out = text != nullptr ? text : "";
    if (text != nullptr) {
        cJSON_free(text);
    }
    return out;
}

void mask_secret_headers(cJSON* exchange, const char* field) {
    cJSON* headers = cJSON_GetObjectItemCaseSensitive(exchange, field);
    if (headers == nullptr) {
        return;
    }
    if (cJSON_IsString(headers)) {
        // Raw header text: replace with the line-masked version.
        cJSON* replacement =
            cJSON_CreateString(mask_headers(headers->valuestring ? headers->valuestring : "").c_str());
        if (replacement != nullptr) {
            cJSON_ReplaceItemInObjectCaseSensitive(exchange, field, replacement);
        }
        return;
    }
    mask_header_json(headers);
}

} // namespace

std::string build_assets_body(const std::string& task_id, const std::vector<WifiObservation>& wifi_rows,
                              const std::vector<NmapHost>& nmap_hosts, std::string* error) {
    // Wi-Fi observations carry no ARTEX asset type; only nmap hosts do.
    (void)wifi_rows;

    if (task_id.empty()) {
        set_error(error, "task id is required");
        return {};
    }

    cJSON* assets = cJSON_CreateArray();
    std::set<std::string> keys;
    const auto add_asset = [&assets, &keys](cJSON* asset, const std::string& key) {
        if (!keys.insert(key).second) {
            cJSON_Delete(asset);
            return;
        }
        cJSON_AddItemToArray(assets, asset);
    };

    std::set<std::string> seen_hosts;
    for (const auto& host : nmap_hosts) {
        if (host.addr.empty() || !seen_hosts.insert(host.addr).second) {
            continue;
        }

        std::vector<OpenPort> ports;
        std::set<std::string> port_keys;
        for (const auto& port : host.open_ports) {
            if (port.port <= 0) {
                continue;
            }
            const std::string key = std::to_string(port.port) + "/" + port.proto;
            if (port_keys.insert(key).second) {
                ports.push_back(port);
            }
        }

        std::vector<std::string> hostnames;
        std::set<std::string> hostname_keys;
        for (const auto& name : host.hostnames) {
            if (!name.empty() && hostname_keys.insert(name).second) {
                hostnames.push_back(name);
            }
        }

        cJSON* ip_asset = cJSON_CreateObject();
        cJSON_AddStringToObject(ip_asset, "type", "ip");
        cJSON_AddStringToObject(ip_asset, "ip", host.addr.c_str());
        cJSON* bound_domains = cJSON_CreateArray();
        for (const auto& name : hostnames) {
            cJSON_AddItemToArray(bound_domains, cJSON_CreateString(name.c_str()));
        }
        cJSON_AddItemToObject(ip_asset, "bound_domains", bound_domains);
        cJSON* open_ports = cJSON_CreateArray();
        for (const auto& port : ports) {
            cJSON* entry = cJSON_CreateObject();
            cJSON_AddNumberToObject(entry, "port", port.port);
            cJSON_AddStringToObject(entry, "service", port.service.c_str());
            cJSON_AddItemToArray(open_ports, entry);
        }
        cJSON_AddItemToObject(ip_asset, "open_ports", open_ports);
        add_asset(ip_asset, "ip:" + host.addr);

        for (const auto& port : ports) {
            cJSON* service_asset = cJSON_CreateObject();
            cJSON_AddStringToObject(service_asset, "type", "service");
            if (is_http_port(port)) {
                const std::string scheme = (port.port == 443 || port.port == 8443) ? "https" : "http";
                const std::string url =
                    scheme + "://" + host.addr + ":" + std::to_string(port.port) + "/";
                cJSON_AddStringToObject(service_asset, "url", url.c_str());
                cJSON_AddStringToObject(service_asset, "service_ip", host.addr.c_str());
                cJSON_AddItemToObject(service_asset, "technologies", cJSON_CreateArray());
                add_asset(service_asset, "http:" + url);
            }
            else {
                cJSON_AddStringToObject(service_asset, "ip", host.addr.c_str());
                cJSON_AddNumberToObject(service_asset, "port", port.port);
                cJSON_AddStringToObject(service_asset, "service_name", port.service.c_str());
                add_asset(service_asset, "other:" + host.addr + ":" + std::to_string(port.port) + ":" +
                                             port.service);
            }
        }

        for (const auto& name : hostnames) {
            const std::string domain = root_domain(name);
            if (domain.empty()) {
                continue;
            }
            cJSON* domain_asset = cJSON_CreateObject();
            cJSON_AddStringToObject(domain_asset, "type", "root_domain");
            cJSON_AddStringToObject(domain_asset, "domain", domain.c_str());
            add_asset(domain_asset, "root:" + domain);
        }
    }

    if (cJSON_GetArraySize(assets) == 0) {
        cJSON_Delete(assets);
        set_error(error, "no assets to sync");
        return {};
    }

    cJSON* body = cJSON_CreateObject();
    if (all_digits(task_id)) {
        cJSON_AddNumberToObject(body, "task_id", std::strtod(task_id.c_str(), nullptr));
    }
    else {
        cJSON_AddStringToObject(body, "task_id", task_id.c_str());
    }
    cJSON_AddItemToObject(body, "assets", assets);
    const std::string text = print_compact(body);
    cJSON_Delete(body);
    if (text.empty()) {
        set_error(error, "cannot serialize assets body");
    }
    return text;
}

std::string build_scope_body(const std::string& kind, const std::string& value,
                             const std::string& reason, std::string* error) {
    static const char* const kKinds[] = {"ip", "root_domain", "subdomain", "cidr", "company"};
    const bool known = std::any_of(std::begin(kKinds), std::end(kKinds),
                                   [&kind](const char* candidate) { return kind == candidate; });
    if (!known) {
        set_error(error, "unsupported scope kind: " + kind);
        return {};
    }
    if (value.empty()) {
        set_error(error, "scope value is required");
        return {};
    }

    cJSON* body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "kind", kind.c_str());
    cJSON_AddStringToObject(body, "value", value.c_str());
    cJSON_AddStringToObject(body, "reason",
                            reason.empty() ? "ARTEX Pocket field capture" : reason.c_str());
    const std::string text = print_compact(body);
    cJSON_Delete(body);
    if (text.empty()) {
        set_error(error, "cannot serialize scope body");
    }
    return text;
}

std::string build_traffic_ingest_body(const std::vector<std::string>& exchange_json_objects,
                                      std::string* error) {
    cJSON* exchanges = cJSON_CreateArray();
    for (std::size_t i = 0; i < exchange_json_objects.size(); ++i) {
        const std::string& text = exchange_json_objects[i];
        const std::string position = "exchange " + std::to_string(i);
        cJSON* exchange = cJSON_ParseWithLengthOpts(text.c_str(), text.size() + 1, nullptr, 1);
        if (exchange == nullptr || !cJSON_IsObject(exchange)) {
            cJSON_Delete(exchange);
            cJSON_Delete(exchanges);
            set_error(error, position + " is not a JSON object");
            return {};
        }
        const cJSON* method = cJSON_GetObjectItemCaseSensitive(exchange, "method");
        const cJSON* url = cJSON_GetObjectItemCaseSensitive(exchange, "url");
        if (!cJSON_IsString(method) || method->valuestring == nullptr ||
            method->valuestring[0] == '\0') {
            cJSON_Delete(exchange);
            cJSON_Delete(exchanges);
            set_error(error, position + " has no method");
            return {};
        }
        if (!cJSON_IsString(url) || url->valuestring == nullptr || url->valuestring[0] == '\0') {
            cJSON_Delete(exchange);
            cJSON_Delete(exchanges);
            set_error(error, position + " has no url");
            return {};
        }
        mask_secret_headers(exchange, "requestHeaders");
        mask_secret_headers(exchange, "responseHeaders");
        cJSON_AddItemToArray(exchanges, exchange);
    }

    if (cJSON_GetArraySize(exchanges) == 0) {
        cJSON_Delete(exchanges);
        set_error(error, "no exchanges to ingest");
        return {};
    }

    cJSON* body = cJSON_CreateObject();
    cJSON_AddItemToObject(body, "exchanges", exchanges);
    const std::string text = print_compact(body);
    cJSON_Delete(body);
    if (text.empty()) {
        set_error(error, "cannot serialize traffic ingest body");
        return {};
    }
    if (text.size() > kMaxTrafficBodyBytes) {
        set_error(error, "traffic ingest body exceeds 32 MiB");
        return {};
    }
    return text;
}

std::string sync_summary(const std::string& assets_body) {
    int ip_count = 0;
    int service_count = 0;
    int domain_count = 0;
    int other_count = 0;
    int open_ports = 0;

    cJSON* root =
        cJSON_ParseWithLengthOpts(assets_body.c_str(), assets_body.size() + 1, nullptr, 1);
    if (root != nullptr) {
        const cJSON* assets = cJSON_GetObjectItemCaseSensitive(root, "assets");
        for (const cJSON* asset = cJSON_IsArray(assets) ? assets->child : nullptr; asset != nullptr;
             asset = asset->next) {
            const cJSON* type = cJSON_GetObjectItemCaseSensitive(asset, "type");
            const std::string kind =
                cJSON_IsString(type) && type->valuestring != nullptr ? type->valuestring : "";
            if (kind == "ip") {
                ++ip_count;
                const cJSON* ports = cJSON_GetObjectItemCaseSensitive(asset, "open_ports");
                if (cJSON_IsArray(ports)) {
                    open_ports += cJSON_GetArraySize(ports);
                }
            }
            else if (kind == "service") {
                ++service_count;
            }
            else if (kind == "root_domain" || kind == "subdomain") {
                ++domain_count;
            }
            else if (!kind.empty()) {
                ++other_count;
            }
        }
        cJSON_Delete(root);
    }

    const int total = ip_count + service_count + domain_count + other_count;
    std::string summary = std::to_string(total) + " assets: " + std::to_string(ip_count) + " ip, " +
                          std::to_string(service_count) + " service, " +
                          std::to_string(domain_count) + " root_domain";
    if (other_count != 0) {
        summary += ", " + std::to_string(other_count) + " other";
    }
    summary += "; " + std::to_string(open_ports) + " open ports";
    return summary;
}

} // namespace model
