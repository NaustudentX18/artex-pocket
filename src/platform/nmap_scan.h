// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "model/field_capture.h"

#include <string>
#include <vector>

namespace platform {

// Accepts an IPv4 address, an IPv4 CIDR, an IPv4 last-octet range
// (a.b.c.d-e), an IPv6 address or a hostname. Anything else - including
// whitespace, quotes, semicolons and leading dashes - is refused, so a target
// can never smuggle a shell metacharacter into a command line.
bool valid_nmap_target(const std::string& target);

// Parses `nmap -oX -` XML. Hosts that are down are skipped; only ports whose
// state is "open" are reported. Hosts keep document order.
std::vector<model::NmapHost> parse_nmap_xml(const std::string& xml);

// Parses `nmap -oG -` (grepable) output; lines for the same address merge.
std::vector<model::NmapHost> parse_nmap_hosts(const std::string& grepable);

// Runs nmap as root against `target`. `preset` is "top100", "full" or
// "pingscan". Empty + error for an invalid target or preset, or when nmap
// cannot run or exits non-zero.
std::vector<model::NmapHost> run_nmap(const std::string& target, const std::string& preset,
                                      std::string* error);

// CSV with header addr,hostname,port,proto,service: one row per open port,
// plus one row with empty port columns for a host without open ports.
bool export_nmap_csv(const std::string& path, const std::vector<model::NmapHost>& hosts,
                     std::string* error);

} // namespace platform
