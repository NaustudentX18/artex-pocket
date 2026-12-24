// SPDX-License-Identifier: AGPL-3.0-only
#include "icons.h"
namespace view {
const char* glyph(Icon icon) {
    switch (icon) {
        case Icon::Dashboard: return "\xEE\x91\xA4";
        case Icon::Tasks: return "\xEE\xAB\x9C";
        case Icon::Shield: return "\xEE\x90\x8C";
        case Icon::Findings: return "\xEE\x97\xB4";
        case Icon::Traffic: return "\xEE\x82\xA0";
        case Icon::Chat: return "\xEE\x86\x80";
        case Icon::Report: return "\xEE\x88\xBA";
        case Icon::Cpu: return "\xEE\x98\x90";
        case Icon::Sparkle: return "\xEE\x9A\xA2";
        case Icon::System: return "\xEE\xAB\xA8";
        case Icon::Field: return "\xEE\x87\x96";
        case Icon::Gear: return "\xEE\x89\xB0";
        case Icon::Wifi: return "\xEE\x93\xAA";
        case Icon::Monitor: return "\xEE\x96\x8C";
        case Icon::Probe: return "\xEE\xAE\xB6";
        case Icon::Ble: return "\xEE\x83\x9A";
        case Icon::Nmap: return "\xEE\x91\xBC";
        case Icon::Capture: return "\xEE\x84\x8E";
        case Icon::Sync: return "\xEE\x86\xAE";
        case Icon::Retarget: return "\xEE\x82\x94";
        case Icon::Scope: return "\xEE\x87\x90";
        case Icon::Lock: return "\xEE\x8B\xBA";
        case Icon::Bell: return "\xEE\x83\x8E";
        case Icon::Warning: return "\xEE\x93\xA0";
        case Icon::Trash: return "\xEE\x92\xA6";
        case Icon::Play: return "\xEE\x8F\x90";
        case Icon::Stop: return "\xEE\x91\xAC";
        case Icon::Refresh: return "\xEE\x82\x94";
        case Icon::Search: return "\xEE\x8C\x8C";
        case Icon::Filter: return "\xEE\x89\xA6";
        case Icon::Plus: return "\xEE\x8F\x94";
        case Icon::Minus: return "\xEE\x8C\xAA";
        case Icon::Check: return "\xEE\x86\x82";
        case Icon::Close: return "\xEE\x93\xB6";
        case Icon::ChevronRight: return "\xEE\x84\xBA";
        case Icon::ChevronDown: return "\xEE\x84\xB6";
        case Icon::ChevronUp: return "\xEE\x84\xBC";
        case Icon::Attach: return "\xEE\x8E\x9A";
        case Icon::Tool: return "\xEE\x97\x94";
        case Icon::User: return "\xEE\x93\x82";
        case Icon::Bot: return "\xEE\x9D\xA2";
        case Icon::Folder: return "\xEE\x89\x8A";
        case Icon::Download: return "\xEE\x88\x8C";
        case Icon::Upload: return "\xEE\x93\x80";
        case Icon::Clock: return "\xEE\x86\x9A";
        case Icon::Eye: return "\xEE\x88\xA0";
        case Icon::Copy: return "\xEE\x87\x8A";
        case Icon::Edit: return "\xEE\x8E\xB4";
        case Icon::Info: return "\xEE\x8B\x8E";
        case Icon::Pulse: return "\xEE\x80\x80";
        case Icon::Layers: return "\xEE\x91\xA6";
        case Icon::Tree: return "\xEE\x99\xBC";
        case Icon::File: return "\xEE\x88\xB0";
        case Icon::List: return "\xEE\x8B\xB2";
        case Icon::Palette: return "\xEE\x9B\x88";
        case Icon::Power: return "\xEE\x8F\x9A";
        case Icon::Key: return "\xEE\x8B\x96";
        case Icon::Link: return "\xEE\x8B\xA2";
        case Icon::Send: return "\xEE\x8E\x98";
        case Icon::ChatText: return "\xEE\x85\xB8";
        case Icon::ShieldWarn: return "\xEE\x90\x92";
        case Icon::Heartbeat: return "\xEE\x8A\xAC";
        case Icon::ChartLine: return "\xEE\x85\x94";
        case Icon::ChartBar: return "\xEE\x85\x90";
        case Icon::Code: return "\xEE\x86\xBC";
        case Icon::Dots: return "\xEE\x87\xBE";
        case Icon::Question: return "\xEE\x8F\xA8";
        case Icon::Command: return "\xEE\x87\x84";
        case Icon::Seal: return "\xEE\x98\x86";
        case Icon::XCircle: return "\xEE\x93\xB8";
        case Icon::WarnCircle: return "\xEE\x93\xA2";
        case Icon::SignOut: return "\xEE\x90\xAA";
        case Icon::None:
        default: return "";
    }
}
} // namespace view
