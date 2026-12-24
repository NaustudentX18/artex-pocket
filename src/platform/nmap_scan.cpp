// SPDX-License-Identifier: AGPL-3.0-only
#include "platform/nmap_scan.h"

#include "platform/capture_store.h"
#include "platform/process_runner.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace platform {
namespace {

bool all_digits(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c)) != 0;
    });
}

bool is_ipv4(const std::string& text) {
    int parts = 0;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t dot = text.find('.', pos);
        const std::string part =
            dot == std::string::npos ? text.substr(pos) : text.substr(pos, dot - pos);
        if (part.empty() || part.size() > 3 || !all_digits(part)) {
            return false;
        }
        if (std::atoi(part.c_str()) > 255) {
            return false;
        }
        ++parts;
        if (dot == std::string::npos) {
            break;
        }
        pos = dot + 1;
    }
    return parts == 4;
}

bool is_ipv6(const std::string& text) {
    if (text.size() < 2 || text.size() > 45 || text.find(':') == std::string::npos) {
        return false;
    }
    if (text.find(":::") != std::string::npos) {
        return false;
    }
    for (char c : text) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isxdigit(uc) == 0 && c != ':' && c != '.') {
            return false;
        }
    }
    return true;
}

bool is_hostname(const std::string& text) {
    if (text.empty() || text.size() > 253 || text.front() == '.' || text.back() == '.') {
        return false;
    }
    // A numeric last label is a malformed address, never a hostname.
    if (all_digits(text.substr(text.find_last_of('.') + 1))) {
        return false;
    }
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t dot = text.find('.', pos);
        const std::string label =
            dot == std::string::npos ? text.substr(pos) : text.substr(pos, dot - pos);
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') {
            return false;
        }
        for (char c : label) {
            const unsigned char uc = static_cast<unsigned char>(c);
            if (std::isalnum(uc) == 0 && c != '-') {
                return false;
            }
        }
        if (dot == std::string::npos) {
            break;
        }
        pos = dot + 1;
    }
    return true;
}

// Value of `name="..."` inside one XML tag; empty when absent.
std::string tag_attr(const std::string& tag, const char* name) {
    const std::string needle = std::string(name) + "=\"";
    const std::size_t start = tag.find(needle);
    if (start == std::string::npos) {
        return {};
    }
    const std::size_t value_start = start + needle.size();
    const std::size_t end = tag.find('"', value_start);
    if (end == std::string::npos) {
        return {};
    }
    return tag.substr(value_start, end - value_start);
}

// The whole element (up to the closing '>') that starts at `open`.
std::string element_at(const std::string& text, std::size_t open) {
    const std::size_t end = text.find('>', open);
    return end == std::string::npos ? text.substr(open) : text.substr(open, end - open + 1);
}

std::string trim_text(const std::string& text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

std::string one_line(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
}

std::string join_argv(const std::vector<std::string>& argv) {
    std::string text;
    for (const auto& arg : argv) {
        text += (text.empty() ? "" : " ") + arg;
    }
    return text;
}

} // namespace

bool valid_nmap_target(const std::string& target) {
    if (target.empty() || target.size() > 255 || target.front() == '-') {
        return false;
    }
    for (char c : target) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) == 0 && c != '.' && c != '-' && c != '/' && c != ':') {
            return false;
        }
    }

    const std::size_t slash = target.find('/');
    if (slash != std::string::npos) {
        if (target.find('/', slash + 1) != std::string::npos) {
            return false;
        }
        const std::string address = target.substr(0, slash);
        const std::string prefix = target.substr(slash + 1);
        if (!is_ipv4(address) || prefix.empty() || prefix.size() > 2 || !all_digits(prefix)) {
            return false;
        }
        return std::atoi(prefix.c_str()) <= 32;
    }
    if (target.find(':') != std::string::npos) {
        return is_ipv6(target);
    }
    if (is_ipv4(target)) {
        return true;
    }
    const std::size_t dash = target.find('-');
    if (dash != std::string::npos) {
        const std::string left = target.substr(0, dash);
        const std::string right = target.substr(dash + 1);
        if (!is_ipv4(left) || right.empty() || right.size() > 3 || !all_digits(right)) {
            return false;
        }
        return std::atoi(right.c_str()) <= 255;
    }
    return is_hostname(target);
}

std::vector<model::NmapHost> parse_nmap_xml(const std::string& xml) {
    std::vector<model::NmapHost> hosts;

    std::size_t pos = 0;
    while (true) {
        const std::size_t open = xml.find("<host", pos);
        if (open == std::string::npos) {
            break;
        }
        const char after = open + 5 < xml.size() ? xml[open + 5] : '\0';
        if (after != ' ' && after != '>' && after != '\t' && after != '\n' && after != '\r') {
            pos = open + 5; // <hostnames>, <hostname ...>
            continue;
        }
        const std::size_t close = xml.find("</host>", open);
        const std::string block =
            xml.substr(open, close == std::string::npos ? std::string::npos : close - open);
        pos = close == std::string::npos ? xml.size() : close + 7;

        const std::size_t status_at = block.find("<status");
        if (status_at != std::string::npos &&
            tag_attr(element_at(block, status_at), "state") == "down") {
            continue;
        }

        model::NmapHost host;
        std::size_t search = 0;
        while (true) {
            const std::size_t address_at = block.find("<address", search);
            if (address_at == std::string::npos) {
                break;
            }
            const std::string tag = element_at(block, address_at);
            search = address_at + 8;
            const std::string type = tag_attr(tag, "addrtype");
            const std::string addr = tag_attr(tag, "addr");
            if (addr.empty() || type == "mac") {
                continue;
            }
            if (host.addr.empty() || type == "ipv4") {
                host.addr = addr;
            }
        }
        if (host.addr.empty()) {
            continue;
        }

        search = 0;
        while (true) {
            const std::size_t hostname_at = block.find("<hostname", search);
            if (hostname_at == std::string::npos) {
                break;
            }
            const std::string name = tag_attr(element_at(block, hostname_at), "name");
            search = hostname_at + 9;
            if (!name.empty() &&
                std::find(host.hostnames.begin(), host.hostnames.end(), name) == host.hostnames.end()) {
                host.hostnames.push_back(name);
            }
        }

        search = 0;
        while (true) {
            const std::size_t port_at = block.find("<port ", search);
            if (port_at == std::string::npos) {
                break;
            }
            const std::size_t port_close = block.find("</port>", port_at);
            const std::size_t next_port = block.find("<port ", port_at + 6);
            std::size_t port_end = port_close == std::string::npos ? block.size() : port_close;
            if (next_port != std::string::npos && next_port < port_end) {
                port_end = next_port;
            }
            const std::string port_block = block.substr(port_at, port_end - port_at);
            search = port_at + 6;

            const std::string port_id = tag_attr(element_at(port_block, 0), "portid");
            if (port_id.empty() || !all_digits(port_id)) {
                continue;
            }
            const std::size_t state_at = port_block.find("<state");
            if (state_at == std::string::npos ||
                tag_attr(element_at(port_block, state_at), "state") != "open") {
                continue;
            }
            model::OpenPort port;
            port.port = std::atoi(port_id.c_str());
            port.proto = tag_attr(element_at(port_block, 0), "protocol");
            const std::size_t service_at = port_block.find("<service");
            if (service_at != std::string::npos) {
                port.service = tag_attr(element_at(port_block, service_at), "name");
            }
            const bool duplicate =
                std::any_of(host.open_ports.begin(), host.open_ports.end(),
                            [&port](const model::OpenPort& other) {
                                return other.port == port.port && other.proto == port.proto;
                            });
            if (!duplicate) {
                host.open_ports.push_back(port);
            }
        }

        hosts.push_back(host);
    }
    return hosts;
}

std::vector<model::NmapHost> parse_nmap_hosts(const std::string& grepable) {
    std::vector<model::NmapHost> hosts;
    std::map<std::string, std::size_t> index_of;

    std::size_t pos = 0;
    while (pos <= grepable.size()) {
        const std::size_t newline = grepable.find('\n', pos);
        const bool is_last = newline == std::string::npos;
        const std::string line = is_last ? grepable.substr(pos) : grepable.substr(pos, newline - pos);

        const std::size_t report = line.find("Host: ");
        if (report != std::string::npos) {
            std::string rest = line.substr(report + 6);
            const std::size_t space = rest.find_first_of(" \t");
            const std::string addr = space == std::string::npos ? rest : rest.substr(0, space);
            // A host nmap could not reach is reported, never scanned.
            if (!addr.empty() && line.find("Status: Down") == std::string::npos) {
                std::size_t index = 0;
                const auto existing = index_of.find(addr);
                if (existing == index_of.end()) {
                    index = hosts.size();
                    index_of[addr] = index;
                    model::NmapHost host;
                    host.addr = addr;
                    hosts.push_back(host);
                }
                else {
                    index = existing->second;
                }
                model::NmapHost& host = hosts[index];

                const std::size_t open_paren = rest.find('(');
                const std::size_t close_paren = rest.find(')', open_paren == std::string::npos ? 0
                                                                                            : open_paren);
                if (open_paren != std::string::npos && close_paren != std::string::npos &&
                    close_paren > open_paren + 1) {
                    const std::string name = rest.substr(open_paren + 1, close_paren - open_paren - 1);
                    if (std::find(host.hostnames.begin(), host.hostnames.end(), name) ==
                        host.hostnames.end()) {
                        host.hostnames.push_back(name);
                    }
                }

                const std::size_t ports_at = line.find("Ports:");
                if (ports_at != std::string::npos) {
                    std::string ports = line.substr(ports_at + 6);
                    const std::size_t tab = ports.find('\t');
                    if (tab != std::string::npos) {
                        ports = ports.substr(0, tab);
                    }
                    std::size_t entry_pos = 0;
                    while (entry_pos <= ports.size()) {
                        const std::size_t comma = ports.find(',', entry_pos);
                        const std::string entry = trim_text(ports.substr(
                            entry_pos, comma == std::string::npos ? std::string::npos : comma - entry_pos));
                        entry_pos = comma == std::string::npos ? ports.size() + 1 : comma + 1;

                        std::vector<std::string> fields;
                        std::size_t field_pos = 0;
                        while (true) {
                            const std::size_t slash = entry.find('/', field_pos);
                            if (slash == std::string::npos) {
                                fields.push_back(entry.substr(field_pos));
                                break;
                            }
                            fields.push_back(entry.substr(field_pos, slash - field_pos));
                            field_pos = slash + 1;
                        }
                        if (fields.size() < 5 || !all_digits(fields[0]) || fields[1] != "open") {
                            continue;
                        }
                        model::OpenPort port;
                        port.port = std::atoi(fields[0].c_str());
                        port.proto = fields[2];
                        port.service = fields[4];
                        const bool duplicate = std::any_of(
                            host.open_ports.begin(), host.open_ports.end(),
                            [&port](const model::OpenPort& other) {
                                return other.port == port.port && other.proto == port.proto;
                            });
                        if (!duplicate) {
                            host.open_ports.push_back(port);
                        }
                    }
                }
            }
        }

        if (is_last) {
            break;
        }
        pos = newline + 1;
    }
    return hosts;
}

std::vector<model::NmapHost> run_nmap(const std::string& target, const std::string& preset,
                                      std::string* error) {
    if (!valid_nmap_target(target)) {
        if (error != nullptr) {
            *error = "invalid nmap target: " + target;
        }
        return {};
    }
    std::vector<std::string> argv{"nmap", "-oX", "-", "-T4"};
    if (preset == "top100") {
        argv.push_back("--top-ports");
        argv.push_back("100");
    }
    else if (preset == "full") {
        argv.push_back("-p-");
    }
    else if (preset == "pingscan") {
        argv.push_back("-sn");
    }
    else {
        if (error != nullptr) {
            *error = "unknown nmap preset: " + preset;
        }
        return {};
    }
    argv.push_back(target);

    const ProcessResult result = run_process(argv, 600000, true);
    if (!result.started || result.timed_out) {
        if (error != nullptr) {
            *error = result.error.empty() ? "nmap did not run" : result.error;
        }
        return {};
    }
    if (result.exit_code != 0) {
        if (error != nullptr) {
            const std::string detail = one_line(result.output);
            *error = join_argv(argv) + " failed" + (detail.empty() ? "" : ": " + detail);
        }
        return {};
    }
    return parse_nmap_xml(result.output);
}

bool export_nmap_csv(const std::string& path, const std::vector<model::NmapHost>& hosts,
                     std::string* error) {
    std::vector<std::vector<std::string>> rows;
    for (const auto& host : hosts) {
        const std::string hostname = host.hostnames.empty() ? std::string() : host.hostnames.front();
        if (host.open_ports.empty()) {
            rows.push_back({host.addr, hostname, "", "", ""});
            continue;
        }
        for (const auto& port : host.open_ports) {
            rows.push_back({host.addr, hostname, std::to_string(port.port), port.proto, port.service});
        }
    }
    return write_csv_file(path, {"addr", "hostname", "port", "proto", "service"}, rows, error);
}

} // namespace platform
