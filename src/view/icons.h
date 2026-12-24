// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
namespace view {
enum class Icon : uint8_t { None, Dashboard, Tasks, Shield, Findings, Traffic, Chat, Report, Cpu, Sparkle, System, Field, Gear, Wifi, Monitor, Probe, Ble, Nmap, Capture, Sync, Retarget, Scope, Lock, Bell, Warning, Trash, Play, Stop, Refresh, Search, Filter, Plus, Minus, Check, Close, ChevronRight, ChevronDown, ChevronUp, Attach, Tool, User, Bot, Folder, Download, Upload, Clock, Eye, Copy, Edit, Info, Pulse, Layers, Tree, File, List, Palette, Power, Key, Link, Send, ChatText, ShieldWarn, Heartbeat, ChartLine, ChartBar, Code, Dots, Question, Command, Seal, XCircle, WarnCircle, SignOut };
const char* glyph(Icon icon);
} // namespace view
