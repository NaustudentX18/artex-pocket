// SPDX-License-Identifier: AGPL-3.0-only
#include "ui.h"

#include "chrome.h"
#include "icons.h"
#include "plots.h"
#include "theme.h"
#include "widgets/risk_gauge.h"
#include "widgets/tab_strip.h"

#include "app/i18n.h"
#include "model/approval_actions.h"
#include "model/artex_sync.h"
#include "model/chat_util.h"
#include "model/findings_util.h"
#include "model/json_util.h"
#include "model/mask.h"
#include <cJSON.h>
#include "model/task_actions.h"
#include "model/task_workspace.h"
#include "model/ui_format.h"
#include "model/wifi_packet.h"
#include "platform/ble_scan.h"
#include "platform/capture_store.h"
#include "platform/chunk_upload.h"
#include "platform/nmap_scan.h"
#include "platform/key_map.h"
#include "platform/paths.h"
#include "platform/process_runner.h"
#include "platform/wifi_monitor.h"
#include "platform/wifi_scan.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include <fcntl.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace view {
namespace {

constexpr uint32_t kBg = 0x070B10;
constexpr uint32_t kSurface = 0x0E141B;
constexpr uint32_t kText = 0xE8F1F5;
constexpr uint32_t kMuted = 0x8CA0AE;
constexpr uint32_t kAccent = 0x3FE0D0;
constexpr uint32_t kWarn = 0xFFC857;
constexpr uint32_t kErr = 0xFF6B6B;
constexpr uint32_t kSelected = 0x1B2631;
constexpr uint32_t kViolet = 0xB69CFF;
constexpr uint32_t kOrange = 0xFF9F5A;


const lv_font_t* font10() { return theme::font_body(); }
const lv_font_t* font12() { return theme::font_heading(); }
const lv_font_t* font14() { return theme::font_title(); }

std::string ui_tr(const viewmodel::AppViewModel& vm, const char* key) {
    return app::tr(vm.settings().language, key);
}

lv_obj_t* make_label(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t color,
                     int x, int y, int w) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text.c_str());
    lv_obj_set_width(label, w);
    lv_obj_set_pos(label, x, y);
    return label;
}

// Traffic list rows carry their HTTP status class as the row accent:
// 2xx green, 3xx cyan, 4xx amber, 5xx red, anything else muted.
uint32_t traffic_status_accent(const std::string& status) {
    const auto& p = theme::palette();
    switch (std::atoi(status.c_str()) / 100) {
        case 2: return p.green;
        case 3: return p.cyan;
        case 4: return p.amber;
        case 5: return p.red;
        default: return p.muted;
    }
}

// Left stripe so an unselected row still shows its accent colour
// (chrome::card_row only paints the bar on the selected row).
void add_accent_stripe(lv_obj_t* row, uint32_t hex, int h) {
    lv_obj_t* bar = lv_obj_create(row);
    lv_obj_remove_style_all(bar);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_size(bar, 2, h);
    lv_obj_set_style_bg_color(bar, lv_color_hex(hex), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
}

std::string short_text(const std::string& s, size_t n) {
    if (s.size() <= n) {
        return s;
    }
    size_t cut = n;
    // The budget is bytes, but a cut inside a multi-byte sequence leaves a
    // dangling continuation byte that the CJK fonts draw as a .notdef box.
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    return s.substr(0, cut) + "..";
}
// The generic list renderer clips every label to 42 characters, and a card that
// also carries a trail gives the label 312 - 26 - 52 px (chrome::card_row).
bool row_label_fits(const std::string& text) {
    if (text.size() > 42) {
        return false;
    }
    lv_point_t size{};
    lv_text_get_size(&size, text.c_str(), theme::font_body(), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x <= 312 - 26 - 52;
}

// Label for an LLM profile row: star, name and model. The name is trimmed until
// the renderer's clip and the trail-narrowed width both hold, so the model
// survives; the model is only trimmed when even a one-character name leaves no
// room. The context window is never here - it lives in the trail slot.
std::string profile_row_label(const model::LlmProfileDto& p) {
    const std::string head = p.is_default ? "* " : "  ";
    const std::string sep = " | ";
    std::string label = head + p.name + sep + p.model;
    if (row_label_fits(label)) {
        return label;
    }
    for (size_t n = p.name.size(); n > 0; --n) {
        label = head + short_text(p.name, n) + sep + p.model;
        if (row_label_fits(label)) {
            return label;
        }
    }
    for (size_t m = p.model.size(); m > 0; --m) {
        label = head + short_text(p.name, 1) + sep + short_text(p.model, m);
        if (row_label_fits(label)) {
            return label;
        }
    }
    return head + short_text(p.name, 1) + sep + short_text(p.model, 1);
}
// Single-line transcript label: ellipsises instead of wrapping so a row never
// grows past its 13px box.
lv_obj_t* make_row_label(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t color,
                         int x, int y, int w) {
    lv_obj_t* l = make_label(parent, text, font, color, x, y, w);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    return l;
}

// Transcript row box: 13px tall so eight rows fit above the status note.
lv_obj_t* make_row_box(lv_obj_t* parent, int x, int y, int w, uint32_t bg_hex, uint32_t border_hex) {
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, 13);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(box, lv_color_hex(bg_hex), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 3, 0);
    if (border_hex != 0) {
        lv_obj_set_style_border_color(box, lv_color_hex(border_hex), 0);
        lv_obj_set_style_border_width(box, 1, 0);
    }
    return box;
}

// Chat bubble: right-aligned and accent-bordered for the operator, left for
// the agent.
void draw_bubble_row(lv_obj_t* parent, int y, bool mine, const std::string& text) {
    const auto& p = theme::palette();
    const uint32_t accent = mine ? kAccent : kViolet;
    lv_obj_t* box = make_row_box(parent, mine ? 40 : 4, y, 276, p.card, accent);
    make_row_label(box, short_text(text, 36), theme::font_body(), p.text, 6, 1, 214);
    lv_obj_t* tag = make_row_label(box, mine ? "YOU" : "AGENT", theme::font_caption(), accent, 226, 1, 44);
    lv_obj_set_style_text_align(tag, LV_TEXT_ALIGN_RIGHT, 0);
}

// Collapsed activity step: the entry kind plus one line of its text.
void draw_step_row(lv_obj_t* parent, int y, const std::string& kind, const std::string& text) {
    const auto& p = theme::palette();
    lv_obj_t* box = make_row_box(parent, 4, y, 312, p.surface, 0);
    make_row_label(box, short_text(kind.empty() ? std::string("step") : kind, 9), theme::font_caption(), p.muted,
                   6, 1, 54);
    make_row_label(box, short_text(text, 40), theme::font_body(), p.text, 64, 1, 242);
}

std::string human_bytes(long long bytes) {
    char buf[32];
    if (bytes >= 1024 * 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f MiB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f KiB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%lld B", bytes);
    }
    return buf;
}

long long stamp_unix() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch()).count();
}

const std::vector<std::string> kSeverities = {"", "critical", "high", "medium", "low", "info"};
const std::vector<std::string> kStatuses = {"", "open", "triaged", "confirmed", "resolved", "false_positive", "accepted"};
const std::vector<std::string> kVerify = {"", "verified", "unverified"};
const std::vector<std::string> kFindingStatusCycle = {"open", "triaged", "confirmed", "resolved", "false_positive"};
const std::vector<std::string> kReportStateCycle = {"draft", "reviewed", "final"};
const std::vector<std::string> kFindingSeverityCycle = {"critical", "high", "medium", "low", "info"};
const std::vector<std::string> kExportFormats = {"md-single", "csv", "json"};
const std::vector<std::string> kMethods = {"", "GET", "POST", "PUT", "DELETE", "PATCH"};

std::string cycle(const std::vector<std::string>& values, int& index) {
    if (values.empty()) {
        return "";
    }
    index = (index + 1) % static_cast<int>(values.size());
    return values[static_cast<size_t>(index)];
}

std::string next_in_cycle(const std::vector<std::string>& values, const std::string& current) {
    if (values.empty()) {
        return "";
    }
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i] == current) {
            return values[(i + 1) % values.size()];
        }
    }
    return values.front();
}

std::string value_at(const std::vector<std::string>& values, int index) {
    if (values.empty()) {
        return "";
    }
    return values[static_cast<size_t>(index) % values.size()];
}

uint32_t severity_hex(const std::string& severity) {
    const auto& p = theme::palette();
    if (severity == "critical") return p.red;
    if (severity == "high") return p.amber;
    if (severity == "medium") return p.cyan;
    return p.muted;
}

// Small rounded chip: surface fill, colored border and caption text.
lv_obj_t* make_pill(lv_obj_t* parent, int x, int y, int w, int h, const std::string& text, uint32_t hex) {
    const auto& p = theme::palette();
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(box, lv_color_hex(p.surface), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 4, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(hex), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_t* text_label = lv_label_create(box);
    lv_obj_set_style_text_font(text_label, theme::font_caption(), 0);
    lv_obj_set_style_text_color(text_label, lv_color_hex(hex), 0);
    lv_label_set_text(text_label, text.c_str());
    lv_obj_align(text_label, LV_ALIGN_CENTER, 0, 0);
    return box;
}

// Wrapped text block; height follows the text when placed in a flex column.
lv_obj_t* make_wrapped_label(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t hex,
                             int w) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(hex), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, w);
    lv_label_set_text(l, text.c_str());
    return l;
}

// Bordered card whose height follows the wrapped text inside it.
lv_obj_t* make_text_card(lv_obj_t* parent, int w, const std::string& text, uint32_t accent_hex) {
    const auto& p = theme::palette();
    lv_obj_t* card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_width(card, w);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(card, 4, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(p.card), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 4, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(accent_hex), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    make_wrapped_label(card, text, theme::font_body(), p.text, w - 10);
    return card;
}

std::string page_glyph(Ui::Page page) {
    switch (page) {
        case Ui::Page::Home: return glyph(Icon::Dashboard);
        case Ui::Page::Tasks: return glyph(Icon::Tasks);
        case Ui::Page::Approvals:
        case Ui::Page::ApprovalDetail: return glyph(Icon::Shield);
        case Ui::Page::Findings:
        case Ui::Page::FindingDetail: return glyph(Icon::Findings);
        case Ui::Page::Traffic:
        case Ui::Page::TrafficDetail: return glyph(Icon::Traffic);
        case Ui::Page::Chat: return glyph(Icon::Chat);
        case Ui::Page::Report: return glyph(Icon::Report);
        case Ui::Page::Llm: return glyph(Icon::Cpu);
        case Ui::Page::System: return glyph(Icon::System);
        case Ui::Page::Field:
        case Ui::Page::FieldTool:
        case Ui::Page::FieldSync: return glyph(Icon::Field);
        case Ui::Page::Settings: return glyph(Icon::Gear);
        case Ui::Page::Activity: return glyph(Icon::Pulse);
        default: return glyph(Icon::Command);
    }
}

std::string page_hints(Ui::Page page) {
    switch (page) {
        case Ui::Page::Home:
        case Ui::Page::Field: return "F/X move   Enter open   Esc back";
        case Ui::Page::Chat: return "Enter compose   v talk   s stop   Esc back";
        case Ui::Page::ApprovalDetail: return "Enter deny   a allow   e egress   w rule   Esc";
        case Ui::Page::FindingDetail: return "s=status p=report v=sev r=retest d=deepen b/t/l x=del";
        case Ui::Page::Approvals: return "F/X move   Enter open   z/c tabs   r refresh   b deny all   Esc back";
        default: return "F/X move   Enter open   Esc back";
    }
}

Icon row_icon(Ui::Page page, int index) {
    if (page == Ui::Page::Home) {
        static const Icon kHome[] = {Icon::Tasks, Icon::Shield, Icon::Findings, Icon::Traffic, Icon::Chat,
                                     Icon::Report, Icon::Cpu, Icon::System, Icon::Field, Icon::Gear};
        if (index >= 0 && index < 10) return kHome[index];
    }
    if (page == Ui::Page::Field) {
        static const Icon kField[] = {Icon::Wifi, Icon::Monitor, Icon::Probe, Icon::Ble, Icon::Nmap,
                                      Icon::Capture, Icon::Sync};
        if (index >= 0 && index < 7) return kField[index];
    }
    switch (page) {
        case Ui::Page::Tasks: return Icon::Tasks;
        case Ui::Page::Approvals: return Icon::Shield;
        case Ui::Page::Findings: return Icon::Findings;
        case Ui::Page::Traffic: return Icon::Traffic;
        case Ui::Page::Llm: return Icon::Cpu;
        case Ui::Page::Settings: return Icon::Gear;
        case Ui::Page::FieldSync: return Icon::Sync;
        default: return Icon::ChevronRight;
    }
}

bool page_is_text(Ui::Page page) {
    switch (page) {
        case Ui::Page::Activity:
        case Ui::Page::TrafficDetail:
        case Ui::Page::Chat:
        case Ui::Page::Report:
        case Ui::Page::Text:
        case Ui::Page::FieldTool:
        case Ui::Page::NewTaskGoal:
        case Ui::Page::NewTaskDesc:
            return true;
        default:
            return false;
    }
}

// Sensitive header-like keys whose values must never reach the display.
// Mirrors model::mask_headers, which treats any header name containing
// "authorization" as sensitive: a key matches when it equals one of the five
// known names or contains "authorization", "cookie" or "api-key".
bool is_sensitive_key(const std::string& name) {
    std::string lower = name;
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    static const char* const kExact[] = {"authorization", "cookie", "set-cookie", "x-api-key",
                                         "proxy-authorization"};
    for (const char* key : kExact) {
        if (lower == key) {
            return true;
        }
    }
    return lower.find("authorization") != std::string::npos ||
           lower.find("cookie") != std::string::npos ||
           lower.find("api-key") != std::string::npos;
}

// Walks a parsed document and replaces every value whose key is sensitive
// (case-insensitive, any order, nested objects and arrays) with "***".
// Replaced by pointer so duplicate keys and ordering are preserved.
void mask_sensitive_nodes(cJSON* node) {
    if (node == nullptr) {
        return;
    }
    for (cJSON* child = node->child; child != nullptr;) {
        cJSON* next = child->next;
        const bool sensitive = child->string != nullptr && is_sensitive_key(child->string);
        if (sensitive) {
            // cJSON_ReplaceItemViaPointer drops the old item's key, so build
            // the replacement inside a throwaway object: cJSON then allocates
            // the key itself and the field order is preserved.
            cJSON* holder = cJSON_CreateObject();
            if (holder != nullptr) {
                if (cJSON_AddStringToObject(holder, child->string, "***") != nullptr) {
                    cJSON* replacement = cJSON_DetachItemFromObject(holder, child->string);
                    if (replacement != nullptr) {
                        cJSON_ReplaceItemViaPointer(node, child, replacement);
                    }
                }
                cJSON_Delete(holder);
            }
        } else {
            mask_sensitive_nodes(child);
        }
        child = next;
    }
}

// Redacts sensitive header-like values inside a tool_input JSON object so
// secrets are never displayed. The JSON is parsed and walked with cJSON:
// model::mask_headers is line-oriented and would truncate a single-line
// object, and a text scan would drift after the first replacement. Non-JSON
// input falls back to the line-oriented masker.
std::string mask_tool_input(const std::string& raw) {
    cJSON* root = nullptr;
    if (!model::json_parse(raw, &root) || root == nullptr) {
        return model::mask_headers(raw);
    }
    mask_sensitive_nodes(root);
    const std::string masked = model::json_print_compact(root);
    cJSON_Delete(root);
    return masked.empty() ? raw : masked;
}

// First array inside a JSON object: root array itself, or the first present
// of the well-known array fields. nullptr when no array is found.
const cJSON* find_array(const cJSON* root) {
    if (cJSON_IsArray(root)) {
        return root;
    }
    for (const char* key : {"items", "history", "rules", "decisions"}) {
        const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, key);
        if (cJSON_IsArray(arr)) {
            return arr;
        }
    }
    return nullptr;
}

// Rows of "key" fields (with fallbacks) from parsed history/rules JSON.
std::vector<std::string> parse_decision_rows(const std::string& json, const std::string& fields_kind,
                                             std::string* error) {
    std::vector<std::string> rows;
    cJSON* root = nullptr;
    if (!model::json_parse(json, &root)) {
        *error = json.empty() ? "not loaded" : "not JSON";
        return rows;
    }
    const cJSON* arr = find_array(root);
    if (!arr) {
        cJSON_Delete(root);
        *error = "no array in body";
        return rows;
    }
    error->clear();
    const bool is_history = fields_kind == "history";
    for (const cJSON* item = arr->child; item != nullptr; item = item->next) {
        std::ostringstream label;
        if (is_history) {
            const std::string status =
                model::get_string(item, "status", model::get_string(item, "decision", "?"));
            const std::string tool =
                model::get_string(item, "tool", model::get_string(item, "tool_name", "?"));
            const std::string by = model::get_string(item, "decided_by", "");
            label << status << " | " << short_text(tool, 12);
            if (!by.empty()) {
                label << " | " << short_text(by, 12);
            }
        } else {
            const std::string pattern = model::get_string(item, "pattern", "?");
            const bool enabled = model::get_bool(item, "enabled", false);
            label << (enabled ? "on " : "off ") << short_text(pattern, 34);
        }
        rows.push_back(label.str());
    }
    cJSON_Delete(root);
    return rows;
}

} // namespace

Ui::Ui(viewmodel::AppViewModel& vm) : vm_(vm) {
    new_options_ = model::TaskOptions{};
    new_options_.target_gate = true;
    new_options_.explicit_turbo = false;
    new_options_.coverage_enabled = true;
    new_options_.timeout_seconds = 600;
    new_options_.task_mode = "goal";
}

Ui::~Ui() {
    field_join_job();
    field_stop_tool();
    if (root_ && lv_obj_is_valid(root_)) {
        lv_obj_delete(root_);
    }
}

void Ui::mount() {
    if (root_) {
        return;
    }
    theme::init();
    theme::set_language(vm_.settings().language);
    root_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(root_);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(root_, 320, 170);
    chrome::paint_screen(root_);

    bar_icon_ = make_label(root_, "", theme::font_icon16(), kAccent, 4, 3, 18);
    title_label_ = make_label(root_, "", font12(), kText, 24, 5, 188);
    status_label_ = make_label(root_, "", font10(), kMuted, 214, 6, 100);
    lv_obj_set_style_text_align(status_label_, LV_TEXT_ALIGN_RIGHT, 0);
    content_ = lv_obj_create(root_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_pos(content_, 0, 24);
    lv_obj_set_size(content_, 320, 128);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    footer_label_ = make_label(root_, "", font10(), kMuted, 6, 154, 308);
    lv_screen_load(root_);

    page_ = Page::Connect;
    back_stack_.clear();
    last_state_ = vm_.state();
    render();
}

void Ui::clear_content() {
    if (content_) {
        lv_obj_clean(content_);
    }
    scroll_box_ = nullptr;
    text_label_ = nullptr;
}

void Ui::render() {
    platform::set_text_entry_active(input_mode_ == InputMode::EditField);
    if (!root_) {
        return;
    }
    theme::set_language(vm_.settings().language);
    chrome::paint_screen(root_);
    uint32_t count = lv_obj_get_child_count(root_);
    for (uint32_t i = count; i > 0; --i) {
        lv_obj_t* child = lv_obj_get_child(root_, static_cast<int32_t>(i - 1));
        if (child != bar_icon_ && child != title_label_ && child != status_label_ && child != content_ &&
            child != footer_label_) {
            lv_obj_delete(child);
        }
    }
    clear_content();

    std::string pill;
    uint32_t pill_hex = kMuted;
    if (!vm_.error_message().empty()) {
        pill = short_text(vm_.error_message(), 28);
        pill_hex = kErr;
    } else if (vm_.state() == viewmodel::ConnState::Authenticated) {
        pill = "ONLINE";
        pill_hex = 0x5EE6A8;
        if (!vm_.pending().empty()) {
            pill = std::to_string(vm_.pending().size()) + " APR";
            pill_hex = kErr;
        }
    } else if (vm_.state() == viewmodel::ConnState::Checking) {
        pill = "SYNC";
        pill_hex = kAccent;
    } else if (vm_.state() == viewmodel::ConnState::NeedsLogin) {
        pill = "AUTH";
        pill_hex = kWarn;
    } else {
        pill = "OFFLINE";
        pill_hex = kErr;
    }
    if (!note_.empty() && vm_.error_message().empty()) {
        pill = short_text(note_, 16);
        pill_hex = kAccent;
    }
    chrome::paint_bar(bar_icon_, title_label_, status_label_, page_glyph(page_), short_text(page_title(), 22), pill,
                      pill_hex);
    std::string hints = page_hints(page_);
    if (page_ == Page::Findings) {
        hints = "s/t/v/f filter  g groups  a assets  x export " + value_at(kExportFormats, finding_export_format_);
    }
    chrome::paint_hints(footer_label_, hints);

    if (page_ == Page::Connect) {
        build_rows(rows_);
        if (!rows_.empty() && selected_ >= static_cast<int>(rows_.size())) {
            selected_ = static_cast<int>(rows_.size()) - 1;
        }
        if (selected_ < 0) {
            selected_ = 0;
        }
        render_list(rows_, "");
        if (input_mode_ == InputMode::EditField) {
            render_edit_overlay();
        } else if (input_mode_ == InputMode::Confirm) {
            render_confirm_overlay();
        }
        return;
    }

    build_rows(rows_);
    if (!rows_.empty() && selected_ >= static_cast<int>(rows_.size())) {
        selected_ = static_cast<int>(rows_.size()) - 1;
    }
    if (selected_ < 0) {
        selected_ = 0;
    }
    if (page_ == Page::FieldTool) {
        render_field_hud();
    } else if (page_ == Page::Approvals) {
        widgets::tab_strip(content_, 0, 0, 320,
                           {app::tr(vm_.settings().language, "Pending"),
                            app::tr(vm_.settings().language, "History"),
                            app::tr(vm_.settings().language, "Rules")},
                           approval_tab_);
        render_list(rows_, "");
    } else if (page_ == Page::ApprovalDetail) {
        render_approval_detail();
    } else if (page_ == Page::FindingDetail) {
        render_finding_detail();
    } else if (page_ == Page::NewTaskProfile) {
        draw_wizard_stepper();
        render_list(rows_, "");
        draw_confirm_pills();
    } else if (page_ == Page::NewTaskConfirm) {
        draw_wizard_stepper();
        render_list(rows_, "");
        draw_confirm_pills();
    } else if (page_is_text(page_)) {
        render_text(page_title(), text_body_for_page(), text_footer_for_page());
    } else if (page_ == Page::Home || page_ == Page::Field) {
        render_grid(rows_);
    } else {
        render_list(rows_, list_header());
    }

    if (input_mode_ == InputMode::EditField) {
        render_edit_overlay();
    } else if (input_mode_ == InputMode::Confirm) {
        render_confirm_overlay();
    }
}

void Ui::render_grid(const std::vector<Row>& rows) {
    int top = 2;
    if (page_ == Page::Home) {
        const auto& cmd = vm_.command();
        const std::string engine = cmd.loaded ? cmd.engine : (vm_.tasks().empty() ? "idle" : "live");
        const std::string tokens = model::format_compact_count(cmd.loaded ? cmd.tokens : 0);
        std::string findings = std::to_string(cmd.loaded ? cmd.findings_open : vm_.findings().total);
        if (cmd.findings_critical + cmd.findings_high > 0) {
            findings += " !";
        }
        chrome::metric(content_, 4, 2, 102, "ENGINE", short_text(engine, 10), kAccent);
        chrome::metric(content_, 110, 2, 102, "TOKENS", tokens, kViolet);
        chrome::metric(content_, 216, 2, 100, "FINDINGS", findings,
                       (cmd.findings_critical + cmd.findings_high) > 0 ? kErr : 0x5EE6A8);
        top = 34;
        if (cmd.ungated > 0 || cmd.turbo_open > 0) {
            make_label(content_, "posture: ungated " + std::to_string(cmd.ungated) + "  turbo " +
                                     std::to_string(cmd.turbo_open),
                       font10(), kWarn, 6, 32, 308);
            top = 46;
        }
    }
    const int tile_h = 36;
    const int visible = std::max(1, (126 - top) / (tile_h + 2)) * 2;
    if (selected_ < scroll_top_) scroll_top_ = selected_ & ~1;
    if (selected_ >= scroll_top_ + visible) scroll_top_ = (selected_ - visible + 2) & ~1;
    if (scroll_top_ < 0) scroll_top_ = 0;
    if (rows.empty()) {
        make_label(content_, "No items", font10(), kMuted, 8, top + 8, 300);
        return;
    }
    int drawn = 0;
    for (int i = scroll_top_; i < static_cast<int>(rows.size()) && drawn < visible; ++i, ++drawn) {
        const int col = drawn % 2;
        const int row = drawn / 2;
        const bool selected = i == selected_;
        std::string title = rows[static_cast<size_t>(i)].label;
        std::string sub;
        const auto cut = title.find(" (");
        if (cut != std::string::npos) {
            sub = title.substr(cut + 2);
            if (!sub.empty() && sub.back() == ')') sub.pop_back();
            title = title.substr(0, cut);
        }
        chrome::tile(content_, 4 + col * 158, top + row * (tile_h + 2), 154, tile_h, selected,
                     glyph(row_icon(page_, i)), short_text(title, 16), short_text(sub, 18));
    }
}

void Ui::render_field_hud() {
    const bool scan = field_kind_ == "wifi_scan" || field_kind_ == "ble" || field_kind_ == "nmap";
    const bool capture = field_kind_ == "packet" || field_kind_ == "probe";

    // A tool that already produced rows must never read as "idle": field_status_
    // can still be the reset value while field_lines_/field_wifi_rows_ hold results.
    std::string status_text = field_status_;
    if (status_text.empty() || status_text == "idle") {
        if (!field_wifi_rows_.empty() || !field_lines_.empty()) {
            const size_t count = field_wifi_rows_.empty() ? field_lines_.size() : field_wifi_rows_.size();
            const char* unit = field_kind_ == "ble"    ? "devices"
                               : field_kind_ == "nmap" ? "hosts"
                               : scan                 ? "networks"
                                                      : "results";
            status_text = "done: " + std::to_string(count) + " " + unit;
        } else if (field_running_ || job_) {
            status_text = "scanning";
        } else {
            status_text = "idle";
        }
    }

    auto grab = [&](const char* key) {
        for (const auto& line : field_lines_) {
            const auto pos = line.find(key);
            if (pos == std::string::npos) continue;
            return std::atoi(line.c_str() + pos + std::strlen(key));
        }
        return 0;
    };

    std::vector<int> trace = field_trace_;
    if (trace.empty() && field_kind_ == "wifi_scan") {
        for (const auto& row : field_wifi_rows_) trace.push_back(row.rssi_dbm);
    }
    // Screenshot filler only: a live capture with no samples must show nothing,
    // never an invented RSSI series.
    if (trace.empty() && !field_lines_.empty() && suppress_network_) {
        for (int i = 0; i < 48; ++i) trace.push_back(-88 + (i * 17 % 50));
    }

    std::string caption;
    if (scan) {
        caption = status_text;
    } else if (capture) {
        caption = std::string(field_running_ ? "LIVE " : "") + "frames " + std::to_string(grab("frames ")) +
                  " mgmt " + std::to_string(grab("mgmt ")) + " data " + std::to_string(grab("data ")) +
                  " ctrl " + std::to_string(grab("ctrl "));
    } else {
        caption = field_running_ ? "live rssi" : "rssi waterfall";
    }
    if (scan) {
        plots::spectrum(content_, 2, 0, 316, 72, trace, caption);
    } else {
        plots::waterfall(content_, 2, 0, 316, 72, trace, caption);
    }

    if (field_kind_ == "probe" && grab("probe requests: ") == 0) {
        make_label(content_, app::tr(vm_.settings().language, "No probe requests yet"), font10(), kMuted, 6, 74, 308);
        return;
    }

    std::vector<std::pair<std::string, int>> series;
    if (field_kind_ == "nmap") {
        int ports = 0;
        for (const auto& host : field_nmap_hosts_) ports += static_cast<int>(host.open_ports.size());
        series = {{"hosts", static_cast<int>(field_nmap_hosts_.size())}, {"ports", std::max(ports, 1)}};
    } else if (field_kind_ == "wifi_scan" || field_kind_ == "ble") {
        int strong = 0, mid = 0, weak = 0;
        for (int rssi : trace) {
            if (rssi >= -55) ++strong;
            else if (rssi >= -75) ++mid;
            else ++weak;
        }
        series = {{"strong", strong}, {"mid", mid}, {"weak", weak}};
    } else {
        series = {{"mgmt", grab("mgmt ")}, {"data", grab("data ")}, {"ctrl", grab("ctrl ")},
                  {"beacon", grab("beacon ")}};
    }
    plots::bars(content_, 2, 74, 316, 54, series, capture ? kAccent : kOrange);
}

void Ui::draw_task_hero() {
    const auto& t = vm_.task_detail();
    // Opaque background so cards below can overlap safely.
    lv_obj_t* card = lv_obj_create(content_);
    lv_obj_remove_style_all(card);
    lv_obj_set_pos(card, 0, 0);
    lv_obj_set_size(card, 320, 26);
    lv_obj_set_style_bg_color(card, lv_color_hex(kSurface), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    // Goal, wrapped to at most 2 lines (clipped by the fixed label height).
    std::string goal = t.goal.empty() ? t.description : t.goal;
    lv_obj_t* goal_label = lv_label_create(card);
    lv_obj_set_style_text_font(goal_label, font10(), 0);
    lv_obj_set_style_text_color(goal_label, lv_color_hex(kText), 0);
    lv_label_set_text(goal_label, goal.c_str());
    lv_label_set_long_mode(goal_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_size(goal_label, 176, 22);
    lv_obj_set_pos(goal_label, 4, 2);

    // Pills: TURBO on the goal line, GATE below it (separate lines, cannot
    // collide). Colors come from the theme palette.
    const auto& p = theme::palette();
    lv_obj_t* turbo_pill = lv_label_create(card);
    lv_obj_set_style_text_font(turbo_pill, font10(), 0);
    lv_obj_set_style_text_color(turbo_pill, lv_color_hex(t.turbo ? p.red : p.muted), 0);
    lv_label_set_text(turbo_pill, (t.turbo ? "TURBO ON" : "TURBO OFF"));
    lv_obj_set_pos(turbo_pill, 184, 2);

    lv_obj_t* gate_pill = lv_label_create(card);
    lv_obj_set_style_text_font(gate_pill, font10(), 0);
    lv_obj_set_style_text_color(gate_pill, lv_color_hex(t.target_gate ? p.green : p.red), 0);
    lv_label_set_text(gate_pill, (t.target_gate ? "GATE ON" : "GATE OFF"));
    lv_obj_set_pos(gate_pill, 184, 14);

    // Goals m/t and token count, right-aligned inside the 320px card: the row
    // is "goals 1/3  12k tok" and at x=250 "tok" was clipped off-screen.
    lv_obj_t* stats_label = lv_label_create(card);
    lv_obj_set_style_text_font(stats_label, font10(), 0);
    lv_obj_set_style_text_color(stats_label, lv_color_hex(p.muted), 0);
    lv_obj_set_width(stats_label, 84);
    lv_obj_set_style_text_align(stats_label, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(stats_label, LV_LABEL_LONG_DOT);
    // Compact so it fits beside GATE ON: "1/3 18.4k" (goals met/total, tokens).
    std::string stats = std::to_string(t.goals_met) + "/" + std::to_string(t.goals_total) +
                        "  " + model::format_compact_count(t.tokens);
    lv_label_set_text(stats_label, stats.c_str());
    lv_obj_set_pos(stats_label, 232, 14);
}

void Ui::render_list(const std::vector<Row>& rows, const std::string& header) {
    // The new-task wizard draws a tab_strip stepper at the top of content_;
    // cards must start below it (strip is 28 px tall, y 0..28).
    // TaskDetail draws a hero card (52 px) + tab strip (28 px) before rows.
    int y = (wizard_active_index() >= 0) ? 30 : 2;
    if (page_ == Page::TaskDetail) {
        draw_task_hero();
        widgets::tab_strip(content_, 0, 26, 320,
            {app::tr(vm_.settings().language, "Work"),
             app::tr(vm_.settings().language, "Tools"),
             app::tr(vm_.settings().language, "Safety")},
            task_tab_);
        y = 54;  // strip occupies y=26..54; cards must not cover the underline
    }
    if (page_ == Page::Approvals) {
        y = 30;  // strip occupies y=0..28; cards must not cover the underline
    }
    int header_y = 0;
    if (page_ == Page::Findings) {
        draw_finding_pills();  // severity pills occupy y=0..14
        header_y = 15;
        y = 29;  // cards start below the pills and the one-line header
    }
    // Settings paints its own group headers at the top of the content; the
    // generic list header would overlap them (AppBar already says Settings).
    if (!header.empty() && page_ != Page::Settings && page_ != Page::TaskDetail) {
        lv_obj_t* header_label = make_label(content_, header, font10(), kMuted, 6, header_y, 308);
        lv_label_set_long_mode(header_label, LV_LABEL_LONG_DOT);
        y = header_y + 14;
    }
    if (page_ == Page::Connect) {
        render_connect_hero();
        const int row_height = 17;
        const int list_top = 45;  // first card directly under the hero pill (title 2..18, caption 20..31, pill 34..45)
        if (selected_ < scroll_top_) {
            scroll_top_ = selected_;
        }
        if (selected_ >= scroll_top_ + 5) {
            scroll_top_ = selected_ - 4;
        }
        if (scroll_top_ < 0) {
            scroll_top_ = 0;
        }
        for (int i = scroll_top_; i < static_cast<int>(rows.size()) && i < scroll_top_ + 5; ++i) {
            const bool is_selected = (i == selected_);
            chrome::card_row(content_, 4, list_top + (i - scroll_top_) * row_height, 312, row_height - 2,
                             is_selected, kAccent, glyph(row_icon(page_, i)),
                             short_text(rows[static_cast<size_t>(i)].label, 42), "");
        }
        return;
    }
    if (page_ == Page::Settings) {
        // Group headers and action rows share one scroll space.
        const int header_h = 14;
        const int row_h = 20;
        std::vector<int> offsets(rows.size(), -1);
        int off = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            offsets[i] = off;
            off += rows[i].group_header ? header_h : row_h;
        }
        const int total = off;
        const int view_h = 126;
        int max_scroll = std::max(0, total - view_h);
        if (selected_ < 0) selected_ = 0;
        if (selected_ >= static_cast<int>(rows.size())) selected_ = static_cast<int>(rows.size()) - 1;
        const int sel_off = offsets[static_cast<size_t>(selected_)];
        if (sel_off < scroll_top_) scroll_top_ = sel_off;
        if (sel_off + row_h > scroll_top_ + view_h) scroll_top_ = sel_off + row_h - view_h;
        if (scroll_top_ > max_scroll) scroll_top_ = max_scroll;
        if (scroll_top_ < 0) scroll_top_ = 0;
        for (size_t i = 0; i < rows.size(); ++i) {
            const int draw_y = offsets[i] - scroll_top_;
            if (draw_y + header_h < 0 || draw_y > view_h) continue;
            if (rows[i].group_header) {
                make_label(content_, rows[i].label, font12(), kAccent, 8, draw_y + 1, 304);
                continue;
            }
            const bool is_selected = (static_cast<int>(i) == selected_);
            uint32_t accent = kAccent;
            const std::string& label = rows[i].label;
            if (label.find("TURBO") != std::string::npos || label.find("critical") != std::string::npos) accent = kErr;
            else if (label.find("high") != std::string::npos || label.find("paused") != std::string::npos) accent = kWarn;
            chrome::card_row(content_, 4, draw_y, 312, row_h - 2, is_selected, accent, glyph(row_icon(page_, i)),
                             short_text(label, 42), "");
        }
        return;
    }
    const int row_height = 26;
    const int visible_rows = std::max(1, (126 - y) / row_height);
    if (selected_ < scroll_top_) {
        scroll_top_ = selected_;
    }
    if (selected_ >= scroll_top_ + visible_rows) {
        scroll_top_ = selected_ - visible_rows + 1;
    }
    if (scroll_top_ < 0) {
        scroll_top_ = 0;
    }
    if (rows.empty()) {
        make_label(content_, "(no items)", font10(), kMuted, 6, y + 2, 300);
        return;
    }
    int draw_y = y;
    for (int i = scroll_top_;
         i < static_cast<int>(rows.size()) && i < scroll_top_ + visible_rows;
         ++i, draw_y += row_height) {
        const bool is_selected = (i == selected_);
        const Row& row = rows[static_cast<size_t>(i)];
        const std::string& label = row.label;
        uint32_t accent = row.accent;
        if (accent == 0) {
            accent = kAccent;
            if (label.find("TURBO") != std::string::npos || label.find("critical") != std::string::npos) accent = kErr;
            else if (label.find("high") != std::string::npos || label.find("paused") != std::string::npos) accent = kWarn;
        }
        lv_obj_t* card = chrome::card_row(content_, 4, draw_y, 312, row_height - 2, is_selected, accent,
                                          glyph(row_icon(page_, i)), short_text(label, 42), row.trail);
        if (!is_selected && row.accent != 0) {
            add_accent_stripe(card, accent, row_height - 2);
        }
    }
}

void Ui::render_connect_hero() {
    const auto& p = theme::palette();
    make_label(content_, "ARTEX POCKET", theme::font_title(), p.text, 10, 2, 300);
    make_label(content_, "TACTICAL COMMAND CLIENT", theme::font_caption(), p.muted, 10, 20, 220);
    std::string pill_text;
    uint32_t pill_hex;
    if (vm_.state() == viewmodel::ConnState::NeedsLogin) {
        pill_text = "AUTH";
        pill_hex = p.amber;
    } else if (vm_.health().ok) {
        pill_text = vm_.health().version.empty() ? "v0.7.2 isolated"
                                                  : "v" + vm_.health().version + " " + vm_.health().isolation_mode;
        pill_hex = p.green;
    } else {
        pill_text = "unreachable";
        pill_hex = p.amber;
    }
    lv_obj_t* pill = make_label(content_, pill_text, theme::font_caption(), pill_hex, 4, 34, 312);
}

int Ui::wizard_active_index() const {
    switch (page_) {
        case Page::NewTaskGoal: return 0;
        case Page::NewTaskDesc: return 1;
        case Page::NewTaskProfile: return 2;
        case Page::NewTaskConfirm: return 3;
        default: return -1;
    }
}

void Ui::draw_wizard_stepper() {
    widgets::tab_strip(content_, 0, 0, 320, {"1 Goal", "2 Context", "3 LLM", "4 Safety"}, wizard_active_index());
}

void Ui::draw_confirm_pills() {
    const auto& p = theme::palette();
    if (new_options_.explicit_turbo) {
        make_label(content_, "TURBO ON", theme::font_caption(), p.red, 4, 106, 100);
    } else {
        make_label(content_, "TURBO OFF", theme::font_caption(), p.cyan, 4, 106, 100);
    }
    if (new_options_.target_gate) {
        make_label(content_, "TARGET GATE ON", theme::font_caption(), p.cyan, 160, 106, 156);
    } else {
        make_label(content_, "GATE OFF", theme::font_caption(), p.red, 160, 106, 156);
    }
}

void Ui::render_approval_detail() {
    const model::PendingDto* found = nullptr;
    for (const auto& p : vm_.pending()) {
        if (p.id == pending_id_) {
            found = &p;
            break;
        }
    }
    const auto& palette = theme::palette();
    if (!found) {
        make_label(content_, "Pending request #" + pending_id_ + " is no longer pending.", font10(), kMuted,
                  8, 10, 304);
        return;
    }
    const auto& p = *found;
    // Risk color mapping lives here, not inside risk_gauge.
    const std::string& level = p.risk.level;
    uint32_t hex = (level == "high" || level == "critical")
                       ? palette.red
                       : (level == "medium" ? palette.amber : palette.green);
    widgets::risk_gauge(content_, 8, 8, 72, p.risk.score, level, hex);

    // Mono block of the (masked) tool_input JSON next to the gauge.
    std::string body = p.tool_input_json;
    std::string lower = body;
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (lower.find("authorization") != std::string::npos || lower.find("cookie") != std::string::npos) {
        body = mask_tool_input(body);
    }
    lv_obj_t* input_label = make_label(content_, body, theme::font_mono_small(), palette.text, 90, 8, 222);
    lv_label_set_long_mode(input_label, LV_LABEL_LONG_WRAP);

    // Reason and risk reasons below.
    int y = 84;
    if (!p.reason.empty()) {
        make_label(content_, short_text("reason: " + p.reason, 46), font10(), kMuted, 8, y, 304);
        y += 14;
    }
    if (!p.risk.reasons.empty()) {
        std::string joined;
        for (size_t i = 0; i < p.risk.reasons.size(); ++i) {
            joined += (i ? ", " : "") + p.risk.reasons[i];
        }
        make_label(content_, short_text("risk: " + joined, 46), font10(), kMuted, 8, y, 304);
        y += 14;
    }
    make_label(content_, std::string("Egress: ") + (allow_egress_ ? "ON" : "OFF") +
                             "  Enter deny   a allow   e egress   w rule",
               font10(), allow_egress_ ? palette.cyan : kMuted, 8, std::min(y, 112), 304);
}

void Ui::render_text(const std::string& title, const std::string& body, const std::string& footer) {
    (void)title;
    (void)footer;
    if (page_ == Page::Chat) {
        // Transcript: the latest chat bubbles plus collapsed step rows for the
        // latest main-session activity. Bubbles and steps share one budget of
        // eight rows, and nothing beyond that is drawn.
        constexpr int kMaxRows = 8;
        constexpr int kRowPitch = 14;
        const auto& lines = vm_.chat_lines();
        const int bubble_count = std::min(static_cast<int>(lines.size()), 4);
        int drawn = 0;
        int y = 1;
        for (int i = static_cast<int>(lines.size()) - bubble_count; i < static_cast<int>(lines.size()); ++i) {
            const auto& line = lines[static_cast<size_t>(i)];
            draw_bubble_row(content_, y, line.mine, line.text);
            y += kRowPitch;
            ++drawn;
        }
        // Newest first while collecting, then drawn oldest to newest.
        std::vector<const model::ActivityDto*> steps;
        const auto& entries = vm_.activity().entries();
        for (size_t i = entries.size(); i > 0 && drawn + static_cast<int>(steps.size()) < kMaxRows; --i) {
            const auto& a = entries[i - 1];
            if (!a.session.empty() && a.session != "main") {
                continue;
            }
            steps.push_back(&a);
        }
        for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
            const auto& a = **it;
            draw_step_row(content_, y, a.kind, a.text.empty() ? a.detail : a.text);
            y += kRowPitch;
            ++drawn;
        }
        if (drawn == 0) {
            make_label(content_, "No messages yet. Enter to compose.", font10(), kMuted, 8, 8, 300);
        }
        if (!vm_.chat_status_note().empty()) {
            make_label(content_, short_text(app::tr(vm_.settings().language, vm_.chat_status_note()), 42),
                       font10(), kWarn, 6, 114, 308);
        }
        return;
    }
    // A strip occupies y=0..28; the body box must start below it so it never
    // covers the strip (or its active underline).
    const bool traffic_strip = page_ == Page::TrafficDetail;
    if (wizard_active_index() >= 0) {
        draw_wizard_stepper();
    }
    if (traffic_strip) {
        widgets::tab_strip(content_, 0, 0, 320, {"Both", "Request", "Response"}, traffic_pane_);
    }
    const bool has_strip = wizard_active_index() >= 0 || traffic_strip;
    scroll_box_ = lv_obj_create(content_);
    lv_obj_remove_style_all(scroll_box_);
    lv_obj_set_pos(scroll_box_, 0, has_strip ? 30 : 0);
    lv_obj_set_size(scroll_box_, 320, has_strip ? 98 : 128);
    lv_obj_set_style_bg_color(scroll_box_, lv_color_hex(kSurface), 0);
    lv_obj_set_style_bg_opa(scroll_box_, LV_OPA_COVER, 0);
    lv_obj_add_flag(scroll_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(scroll_box_, LV_DIR_VER);
    text_label_ = lv_label_create(scroll_box_);
    lv_obj_set_style_text_font(text_label_, font10(), 0);
    lv_obj_set_style_text_color(text_label_, lv_color_hex(kText), 0);
    lv_label_set_long_mode(text_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(text_label_, 312);
    lv_obj_set_pos(text_label_, 4, 2);
    lv_label_set_text(text_label_, body.c_str());
    if (scroll_top_ > 0) {
        lv_obj_update_layout(scroll_box_);
        lv_obj_scroll_to_y(scroll_box_, scroll_top_, LV_ANIM_OFF);
    }
}

void Ui::render_edit_overlay() {
    std::string shown = edit_masked_ ? std::string(edit_buffer_.size(), '*') : edit_buffer_;
    if (shown.size() > 36) shown = shown.substr(shown.size() - 36);
    std::string hint = std::string("Enter save Esc cancel  ") + platform::last_key_debug();
    chrome::sheet(root_, 96, 68, kAccent, short_text(edit_prompt_, 40), shown + "_", hint);
}

void Ui::render_confirm_overlay() {
    chrome::sheet(root_, 78, 86, confirm_turbo_ ? kErr : kWarn,
                  confirm_turbo_ ? "Danger confirm" : "Confirm", confirm_message_,
                  confirm_turbo_ ? "Y confirm   Esc cancel (Turbo auto-approves)"
                                 : "Enter confirm   Esc cancel");
}

void Ui::start_edit(const std::string& prompt, const std::string& initial, bool masked,
                    std::function<void(const std::string&)> on_confirm) {
    input_mode_ = InputMode::EditField;
    edit_prompt_ = prompt;
    edit_buffer_ = initial;
    edit_masked_ = masked;
    edit_callback_ = std::move(on_confirm);
    render();
}

void Ui::ask_confirm(const std::string& message, std::function<void()> action, bool turbo) {
    input_mode_ = InputMode::Confirm;
    confirm_message_ = message;
    confirm_action_ = std::move(action);
    confirm_turbo_ = turbo;
    render();
}

void Ui::export_to_file(const std::string& prefix, const std::string& body, const std::string& ext) {
    std::string err;
    platform::ensure_directory(platform::exports_dir(), &err);
    const std::string path = platform::exports_dir() + "/" + prefix + "-" + std::to_string(stamp_unix()) + "." + ext;
    // Exports can contain traffic/findings; write 0600 (umask-default files
    // would be world-readable on the device).
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        note_ = "export failed: cannot write " + path;
        render();
        return;
    }
    std::size_t written = 0;
    bool ok = true;
    while (written < body.size()) {
        const ssize_t n = ::write(fd, body.data() + written, body.size() - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        written += static_cast<std::size_t>(n);
    }
    ::close(fd);
    if (!ok) {
        note_ = "export failed: cannot write " + path;
        render();
        return;
    }
    note_ = "saved " + path;
    render();
}

void Ui::push(Page page) {
    back_stack_.push_back(page_);
    set_page(page);
}

void Ui::reset_to(Page page) {
    back_stack_.clear();
    set_page(page);
}

void Ui::set_page(Page page) {
    if (page_ == Page::Activity && page != Page::Activity) {
        vm_.stop_activity_stream();
    }
    if (page_ == Page::FieldTool && page != Page::FieldTool) {
        field_stop_tool();
    }
    page_ = page;
    selected_ = 0;
    scroll_top_ = 0;
    input_mode_ = InputMode::None;
    note_.clear();
    enter_page(page);
    render();
}

void Ui::pop() {
    if (input_mode_ != InputMode::None) {
        input_mode_ = InputMode::None;
        render();
        return;
    }
    if (back_stack_.empty()) {
        return;
    }
    if (page_ == Page::FieldTool) {
        field_stop_tool();
    }
    const Page previous = back_stack_.back();
    back_stack_.pop_back();
    page_ = previous;
    selected_ = 0;
    scroll_top_ = 0;
    input_mode_ = InputMode::None;
    enter_page(previous);
    render();
}

void Ui::enter_page(Page page) {
    if (suppress_network_) {
        return;
    }
    switch (page) {
        case Page::Home:
            vm_.refresh_health();
            vm_.refresh_tasks();
            vm_.refresh_pending();
            vm_.refresh_command();
            break;
        case Page::Tasks:
            vm_.refresh_tasks();
            break;
        case Page::TaskDetail:
            if (!vm_.task_detail().id.empty()) {
                vm_.refresh_task_detail(vm_.task_detail().id);
            }
            break;
        case Page::Activity:
            vm_.start_activity_stream(task_id());
            break;
        case Page::Approvals:
            if (approval_tab_ == 1 && approval_history_json_.empty()) {
                fetch_approval_history();
            } else if (approval_tab_ == 2 && approval_rules_json_.empty()) {
                fetch_approval_rules();
            } else {
                vm_.refresh_pending();
            }
            break;
        case Page::ApprovalDetail:
            vm_.refresh_pending();
            break;
        case Page::Findings:
            vm_.refresh_findings(value_at(kSeverities, finding_severity_), value_at(kStatuses, finding_status_),
                                 value_at(kVerify, finding_verification_), finding_query_, 1);
            break;
        case Page::FindingDetail:
            vm_.refresh_finding_detail(finding_id_, task_id());
            vm_.refresh_finding_bindings(finding_id_);
            break;
        case Page::Traffic:
            vm_.refresh_traffic(traffic_host_, traffic_method_, traffic_query_, 0);
            break;
        case Page::Chat:
            vm_.start_activity_stream(task_id());
            break;
        case Page::Report:
            vm_.fetch_report(task_id());
            break;
        case Page::Llm:
            vm_.refresh_profiles();
            vm_.refresh_pool();
            break;
        case Page::System:
            vm_.refresh_system();
            break;
        case Page::NewTaskGoal:
            render();
            start_edit("Task goal (required)", new_goal_, false, [this](const std::string& value) {
                new_goal_ = value;
                push(Page::NewTaskDesc);
            });
            break;
        case Page::NewTaskDesc:
            render();
            start_edit("Description (optional)", new_desc_, false, [this](const std::string& value) {
                new_desc_ = value;
                if (vm_.profiles().empty()) {
                    vm_.refresh_profiles();
                }
                if (new_profile_selected_.size() != vm_.profiles().size()) {
                    new_profile_selected_.assign(vm_.profiles().size(), false);
                    bool chosen = false;
                    for (size_t i = 0; i < vm_.profiles().size(); ++i) {
                        if (vm_.profiles()[i].is_default) {
                            new_profile_selected_[i] = true;
                            chosen = true;
                            break;
                        }
                    }
                    if (!chosen && !new_profile_selected_.empty()) {
                        new_profile_selected_[0] = true;
                    }
                }
                push(Page::NewTaskProfile);
            });
            break;
        default:
            break;
    }
}

void Ui::refresh_current_page() {
    switch (page_) {
        case Page::Home:
            vm_.refresh_health();
            vm_.refresh_tasks();
            vm_.refresh_pending();
            vm_.refresh_command();
            break;
        case Page::Tasks:
            vm_.refresh_tasks();
            break;
        case Page::Approvals:
        case Page::ApprovalDetail:
            vm_.refresh_pending();
            break;
        case Page::TaskDetail:
            if (!vm_.task_detail().id.empty()) {
                vm_.refresh_task_detail(vm_.task_detail().id);
            }
            break;
        case Page::Llm:
            vm_.refresh_profiles();
            vm_.refresh_pool();
            break;
        case Page::FieldTool:
            field_poll_tool();
            break;
        default:
            break;
    }
}

std::string Ui::page_title() const {
    switch (page_) {
        case Page::Connect: return "ARTEX Pocket";
        case Page::Home: return app::tr(vm_.settings().language, "Dashboard");
        case Page::Tasks: return app::tr(vm_.settings().language, "Tasks");
        case Page::TaskDetail: return "Task #" + (vm_.task_detail().id.empty() ? task_id() : vm_.task_detail().id);
        case Page::NewTaskGoal: return "New task - goal";
        case Page::NewTaskDesc: return "New task - description";
        case Page::NewTaskProfile: return "New task - LLM profiles";
        case Page::NewTaskConfirm: return "New task - confirm";
        case Page::Activity: return "Activity #" + task_id();
        case Page::Approvals: return app::tr(vm_.settings().language, "Approvals");
        case Page::ApprovalDetail: return "Approval #" + pending_id_;
        case Page::Findings: return app::tr(vm_.settings().language, "Findings");
        case Page::FindingDetail: return "Finding #" + finding_id_;
        case Page::Traffic: return app::tr(vm_.settings().language, "Traffic");
        case Page::TrafficDetail: return "Exchange #" + vm_.traffic_detail().id;
        case Page::Chat: return "Chat - task #" + task_id();
        case Page::Report: return "Report - task #" + task_id();
        case Page::Llm: return "LLM profiles";
        case Page::System: return app::tr(vm_.settings().language, "System (skills/MCP/logs)");
        case Page::Settings: return app::tr(vm_.settings().language, "Settings");
        case Page::Field: return app::tr(vm_.settings().language, "Field mode");
        case Page::FieldTool:
            if (field_kind_ == "wifi_scan") return "Field: Wi-Fi scan";
            if (field_kind_ == "packet") return "Field: Monitor/capture";
            if (field_kind_ == "probe") return "Field: Probe sniffer";
            if (field_kind_ == "ble") return "Field: BLE scan";
            if (field_kind_ == "nmap") return "Field: nmap";
            return "Field tool";
        case Page::FieldSync: return app::tr(vm_.settings().language, "Sync captures");
        case Page::Text: return text_title_;
    }
    return "ARTEX Pocket";
}

std::string Ui::task_id() const {
    if (!vm_.task_detail().id.empty()) {
        return vm_.task_detail().id;
    }
    if (!vm_.settings().last_task.empty()) {
        return vm_.settings().last_task;
    }
    if (!vm_.tasks().empty()) {
        return vm_.tasks().front().id;
    }
    return "";
}

std::string Ui::list_header() const {
    switch (page_) {
        case Page::Connect: {
            std::string h = "server " + short_text(vm_.settings().server_url, 34);
            if (!vm_.health().version.empty()) {
                h += " | v" + vm_.health().version;
            }
            return h;
        }
        case Page::Home: {
            std::string h = short_text(vm_.settings().server_url, 36);
            if (!vm_.health().version.empty()) {
                h += " | v" + vm_.health().version + " " + vm_.health().isolation_mode;
            }
            return h;
        }
        case Page::Tasks: {
            std::string h = std::to_string(vm_.tasks().size()) + " tasks | n=new r=refresh f=filter";
            if (!task_filter_.empty()) {
                h = "filter=" + short_text(task_filter_, 12) + " | " + h;
            }
            return h;
        }
        case Page::TaskDetail: {
            const auto& t = vm_.task_detail();
            const char* tab = task_tab_ == 0 ? "WORK" : task_tab_ == 1 ? "TOOLS" : "SAFETY";
            std::ostringstream out;
            out << tab << "  #" << t.id << " " << short_text(t.name, 16)
                << " | " << t.status << " goals " << t.goals_met << "/" << t.goals_total
                << " tok " << t.tokens << "  z/c tabs";
            if (t.paused) out << " | PAUSED";
            if (t.turbo) out << " | TURBO";
            out << " | gate " << (t.target_gate ? "ON" : "OFF");
            return out.str();
        }
        case Page::Approvals: {
            return std::to_string(vm_.pending().size()) + " pending | b=deny all | r=refresh";
        }
        case Page::Findings: {
            std::ostringstream out;
            if (findings_view_ == FindingsView::Groups) {
                out << "groups n=" << findings_view_rows_.size() << " | g=list a=assets x=export";
            } else if (findings_view_ == FindingsView::Assets) {
                out << "asset tree n=" << findings_view_rows_.size() << " | g=groups a=list x=export";
            } else {
                out << "n=" << vm_.findings().total
                    << " sev=" << (value_at(kSeverities, finding_severity_).empty() ? "all" : value_at(kSeverities, finding_severity_))
                    << " st=" << (value_at(kStatuses, finding_status_).empty() ? "all" : value_at(kStatuses, finding_status_))
                    << " v=" << (value_at(kVerify, finding_verification_).empty() ? "all" : value_at(kVerify, finding_verification_))
                    << " | s/t/v/f g/a x";
            }
            return out.str();
        }
        case Page::Traffic: {
            std::ostringstream out;
            out << "page " << vm_.traffic_page() << " n=" << vm_.traffic().size()
                << " host=" << (traffic_host_.empty() ? "*" : short_text(traffic_host_, 10))
                << " m=" << (traffic_method_.empty() ? "*" : traffic_method_)
                << " | h/m/f/r/n/p/x";
            return out.str();
        }
        case Page::Llm: {
            return "Enter=set active r=reset pool o=refresh";
        }
        case Page::System: {
            return "read-only system views";
        }
        case Page::Settings: {
            return "saved locally; token 0600, password never stored";
        }
        case Page::NewTaskProfile: {
            return "Enter=toggle | Continue to confirm";
        }
        case Page::NewTaskConfirm: {
            std::ostringstream out;
            out << "Goal: " << short_text(new_goal_, 50) << "\n"
                << "Turbo: " << (new_options_.explicit_turbo ? "ON" : "OFF")
                << " | Target gate: " << (new_options_.target_gate ? "ON" : "OFF")
                << " | Coverage: " << (new_options_.coverage_enabled ? "ON" : "OFF");
            return out.str();
        }
        case Page::Field: {
            return std::string("auth ") + (vm_.settings().field_authorization_ack ? "ACK" : "NOT ACK") +
                   " | wlan1=USB monitor";
        }
        case Page::FieldSync: {
            return "task #" + task_id() + " | " + std::to_string(field_capture_paths_.size()) + " captures";
        }
        default:
            return "";
    }
}

std::string Ui::activity_text() const {
    std::ostringstream out;
    const auto& entries = vm_.activity().entries();
    for (const auto& a : entries) {
        out << "#" << a.id << " [" << (a.session.empty() ? "main" : a.session) << "] "
            << a.kind << ": " << a.text;
        if (!a.detail.empty() && a.detail != a.text) {
            out << " - " << short_text(a.detail, 120);
        }
        out << "\n";
    }
    if (entries.empty()) {
        out << "No activity yet.\n";
    }
    out << "\n--- cursor " << vm_.activity().cursor() << " | stream " << vm_.stream_status()
        << " | errors " << vm_.activity().error_count() << " ---\n";
    return out.str();
}

void Ui::fetch_approval_history() {
    vm_.request("GET", "/api/intercept/history?page=1&size=20", "",
                [this](const platform::HttpResponse& r) {
        approval_history_json_.clear();
        approval_history_error_.clear();
        if (!r.ok()) {
            approval_history_error_ = short_text("history: HTTP " + std::to_string(r.status), 60);
            vm_.set_error(approval_history_error_);
            return;
        }
        approval_history_json_ = r.body;
        render();
    });
}

void Ui::fetch_approval_rules() {
    vm_.request("GET", "/api/intercept/rules", "", [this](const platform::HttpResponse& r) {
        approval_rules_json_.clear();
        approval_rules_error_.clear();
        if (!r.ok()) {
            approval_rules_error_ = short_text("rules: HTTP " + std::to_string(r.status), 60);
            vm_.set_error(approval_rules_error_);
            return;
        }
        approval_rules_json_ = r.body;
        render();
    });
}


void Ui::draw_finding_pills() {
    const auto& p = theme::palette();
    const auto& cmd = vm_.command();
    make_pill(content_, 4, 0, 72, 14, "CRIT " + std::to_string(cmd.findings_critical), p.red);
    make_pill(content_, 84, 0, 72, 14, "HIGH " + std::to_string(cmd.findings_high), p.amber);
    make_pill(content_, 164, 0, 72, 14, "MED " + std::to_string(cmd.findings_medium), p.cyan);
    make_pill(content_, 244, 0, 72, 14, "LOW " + std::to_string(cmd.findings_low), p.muted);
}

void Ui::fetch_findings_view(const std::string& path, FindingsView view) {
    findings_view_ = view;
    findings_view_rows_.clear();
    findings_view_error_.clear();
    findings_view_loaded_ = false;
    selected_ = 0;
    scroll_top_ = 0;
    if (suppress_network_) {
        findings_view_loaded_ = true;  // screenshot/offline: nothing to fetch
        render();
        return;
    }
    vm_.request("GET", path, "", [this, view](const platform::HttpResponse& r) {
        if (findings_view_ != view) {
            return;  // a newer toggle or filter key superseded this fetch
        }
        findings_view_rows_.clear();
        findings_view_error_.clear();
        findings_view_loaded_ = true;
        if (!r.ok()) {
            findings_view_error_ = "HTTP " + std::to_string(r.status);
            render();
            return;
        }
        cJSON* root = nullptr;
        std::string parse_error;
        if (!model::json_parse(r.body, &root, &parse_error) || root == nullptr) {
            if (root) cJSON_Delete(root);
            findings_view_error_ = parse_error.empty() ? "invalid JSON" : parse_error;
            render();
            return;
        }
        // Groups answer with "items"; the asset tree answers with "nodes".
        // An empty array is not an error: it renders "No groups".
        const cJSON* items = cJSON_GetObjectItemCaseSensitive(root, "items");
        if (!cJSON_IsArray(items)) {
            items = cJSON_GetObjectItemCaseSensitive(root, "nodes");
        }
        if (!cJSON_IsArray(items)) {
            cJSON_Delete(root);
            findings_view_error_ = "no items/nodes array";
            render();
            return;
        }
        for (const cJSON* item = items->child; item != nullptr; item = item->next) {
            std::string name;
            long long count = 0;
            if (cJSON_IsString(item)) {
                name = item->valuestring ? item->valuestring : "";
            } else if (cJSON_IsObject(item)) {
                name = model::get_string(item, "name",
                                         model::get_string(item, "label",
                                                           model::get_string(item, "asset",
                                                                             model::get_string(item, "path",
                                                                               model::get_string(item, "group", "")))));
                if (name.empty()) {
                    name = model::json_id(cJSON_GetObjectItem(item, "id"));
                }
                count = model::get_int64(item, "count",
                                         model::get_int64(item, "finding_count",
                                                          model::get_int64(item, "total", 0)));
            } else {
                name = model::json_print_compact(item);
            }
            if (name.empty()) {
                name = "?";
            }
            findings_view_rows_.emplace_back(name, count);
        }
        cJSON_Delete(root);
        render();
    });
    render();
}

void Ui::render_finding_detail() {
    const auto& p = theme::palette();
    if (!vm_.finding_detail()) {
        make_label(content_, "Finding not loaded yet.", font10(), kMuted, 8, 8, 300);
        return;
    }
    const auto& f = *vm_.finding_detail();
    make_label(content_, short_text(f.name + "  #" + f.id, 46), font10(), p.text, 6, 1, 308);

    // Hero: the four fields an operator triages on.
    char confidence[16];
    std::snprintf(confidence, sizeof(confidence), "%.2f", f.confidence);
    chrome::metric(content_, 4, 15, 76, "SEVERITY", f.severity.empty() ? "-" : f.severity,
                   severity_hex(f.severity));
    chrome::metric(content_, 84, 15, 76, "STATUS", f.status.empty() ? "-" : f.status, p.text);
    chrome::metric(content_, 164, 15, 76, "VERIFY",
                   f.verification_status.empty() ? "-" : f.verification_status, p.text);
    chrome::metric(content_, 244, 15, 72, "CONFIDENCE", confidence, p.cyan);

    scroll_box_ = lv_obj_create(content_);
    lv_obj_remove_style_all(scroll_box_);
    lv_obj_set_pos(scroll_box_, 0, 45);
    lv_obj_set_size(scroll_box_, 320, 81);
    lv_obj_set_style_bg_color(scroll_box_, lv_color_hex(p.surface), 0);
    lv_obj_set_style_bg_opa(scroll_box_, LV_OPA_COVER, 0);
    lv_obj_add_flag(scroll_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(scroll_box_, LV_DIR_VER);

    lv_obj_t* column = lv_obj_create(scroll_box_);
    lv_obj_remove_style_all(column);
    lv_obj_set_size(column, 320, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_all(column, 0, 0);
    lv_obj_set_style_pad_left(column, 4, 0);
    lv_obj_set_style_pad_row(column, 2, 0);

    std::ostringstream meta;
    if (!f.vulnclass.empty()) meta << "class: " << f.vulnclass << "  ";
    if (!f.asset.empty()) meta << "asset: " << short_text(f.asset, 20) << "  ";
    if (!f.task_id.empty()) meta << "task: #" << f.task_id << "  ";
    if (!f.report_state.empty()) meta << "report: " << f.report_state << "  ";
    if (!f.poe_level.empty()) meta << "poe: " << f.poe_level;
    if (!meta.str().empty()) {
        make_wrapped_label(column, meta.str(), font10(), p.muted, 308);
    }
    if (!f.summary.empty()) {
        make_wrapped_label(column, f.summary, font10(), p.text, 308);
    }
    if (!f.description.empty()) {
        make_wrapped_label(column, f.description, font10(), p.muted, 308);
    }

    // Evidence: one card per JSON array element, raw text for anything else.
    // Empty or invalid JSON must not crash; it falls back to the raw string.
    bool drew_evidence = false;
    cJSON* root = nullptr;
    const bool is_array = !f.evidence_json.empty() && model::json_parse(f.evidence_json, &root) &&
                          root != nullptr && cJSON_IsArray(root);
    if (is_array) {
        for (const cJSON* item = root->child; item != nullptr; item = item->next) {
            const std::string text = (cJSON_IsString(item) && item->valuestring)
                                         ? std::string(item->valuestring)
                                         : model::json_print_compact(item);
            if (text.empty()) {
                continue;
            }
            make_text_card(column, 312, text, p.border);
            drew_evidence = true;
        }
    } else if (!f.evidence_json.empty() && f.evidence_json != "[]") {
        make_text_card(column, 312, f.evidence_json, p.border);
        drew_evidence = true;
    }
    if (root) {
        cJSON_Delete(root);
    }
    if (!drew_evidence) {
        make_wrapped_label(column, "No evidence recorded.", font10(), p.muted, 308);
    }

    if (show_finding_bindings_) {
        make_wrapped_label(column, "--- traffic bindings ---", font10(), p.dim, 308);
        make_wrapped_label(column,
                           vm_.finding_bindings_text().empty() ? "(loading)" : vm_.finding_bindings_text(),
                           theme::font_mono_small(), p.text, 308);
    }
    if (show_finding_lineage_) {
        make_wrapped_label(column, "--- lineage ---", font10(), p.dim, 308);
        make_wrapped_label(column,
                           vm_.finding_lineage_text().empty() ? "(loading)" : vm_.finding_lineage_text(),
                           theme::font_mono_small(), p.text, 308);
    }
    if (!vm_.finding_body_text().empty()) {
        make_wrapped_label(column, "--- traffic body ---", font10(), p.dim, 308);
        make_wrapped_label(column, vm_.finding_body_text(), theme::font_mono_small(), p.text, 308);
    }

    if (scroll_top_ > 0) {
        lv_obj_update_layout(scroll_box_);
        lv_obj_scroll_to_y(scroll_box_, scroll_top_, LV_ANIM_OFF);
    }
}

std::string Ui::traffic_detail_text() const {
    const auto& d = vm_.traffic_detail();
    if (!d.loaded) {
        return "Loading exchange " + d.id + "..\n";
    }
    std::ostringstream out;
    const char* pane = traffic_pane_ == 1 ? "REQUEST" : traffic_pane_ == 2 ? "RESPONSE" : "BOTH";
    out << pane << "  " << d.method << " " << d.url << "\nstatus: " << d.status << "  z/c pane\n";
    if (traffic_pane_ != 2) {
        out << "\n--- request headers (masked) ---\n" << (d.request_headers.empty() ? "(none)" : d.request_headers) << "\n";
        if (!d.request_body.empty()) out << "\n--- request body ---\n" << d.request_body << "\n";
    }
    if (traffic_pane_ != 1) {
        out << "\n--- response headers (masked) ---\n" << (d.response_headers.empty() ? "(none)" : d.response_headers) << "\n";
        if (!d.response_body.empty()) out << "\n--- response body ---\n" << d.response_body << "\n";
    }
    return out.str();
}

std::string Ui::chat_text() const {
    std::ostringstream out;
    for (const auto& line : vm_.chat_lines()) {
        out << (line.mine ? "[you] " : "[agent] ") << line.text << "\n";
    }
    const auto& entries = vm_.activity().entries();
    size_t start = entries.size() > 40 ? entries.size() - 40 : 0;
    for (size_t i = start; i < entries.size(); ++i) {
        const auto& a = entries[i];
        if (!a.session.empty() && a.session != "main") {
            continue;
        }
        out << "[agent] " << a.kind << ": " << short_text(a.text.empty() ? a.detail : a.text, 200) << "\n";
    }
    if (vm_.chat_lines().empty() && entries.empty()) {
        out << "No conversation yet. Press Enter to send a message.\n";
    }
    if (!vm_.chat_status_note().empty()) {
        out << "\n-- " << vm_.chat_status_note() << " --\n";
    }
    out << "\ntask #" << task_id() << " | busy=" << (vm_.chat_busy() ? "yes" : "no");
    return out.str();
}

std::string Ui::text_body_for_page() const {
    if (page_ == Page::Activity) return activity_text();
    if (page_ == Page::TrafficDetail) return traffic_detail_text();
    if (page_ == Page::Chat) return chat_text();
    if (page_ == Page::Report) {
        return vm_.report_text().empty() ? app::tr(vm_.settings().language, "No report yet") : vm_.report_text();
    }
    if (page_ == Page::FieldTool) return field_tool_body();
    if (page_ == Page::NewTaskGoal) {
        return "Goal for the new ARTEX task.\n\nCurrent: " + new_goal_ + "\n\nPress Enter to edit; the create flow always sends turbo:false and target_gate:true unless explicitly changed on the confirm page.";
    }
    if (page_ == Page::NewTaskDesc) {
        return "Optional description.\n\nCurrent: " + new_desc_ + "\n\nPress Enter to edit.";
    }
    if (page_ == Page::NewTaskProfile) return text_body_;
    if (text_source_ == "goals") return vm_.task_goals_text().empty() ? "(loading..)" : vm_.task_goals_text();
    if (text_source_ == "intents") return vm_.task_intents_text().empty() ? "(loading..)" : vm_.task_intents_text();
    if (text_source_ == "scope") return vm_.task_scope_text().empty() ? "(loading..)" : vm_.task_scope_text();
    if (text_source_ == "coverage") return vm_.task_coverage_text().empty() ? "(loading..)" : vm_.task_coverage_text();
    if (text_source_ == "skills") return vm_.system_skills_text().empty() ? "(loading..)" : vm_.system_skills_text();
    if (text_source_ == "mcp") return vm_.system_mcp_text().empty() ? "(loading..)" : vm_.system_mcp_text();
    if (text_source_ == "logs") return vm_.system_logs_text().empty() ? "(loading..)" : vm_.system_logs_text();
    if (text_source_ == "health") {
        const auto& h = vm_.health();
        std::ostringstream out;
        out << "ok: " << (h.ok ? "true" : "false") << "\nservice: " << h.service << "\nversion: " << h.version
            << "\nisolation: " << h.isolation_mode << " (" << h.isolation_reason << ")\n";
        return out.str();
    }
    if (text_source_ == "captures") {
        std::ostringstream out;
        out << "free space: " << human_bytes(platform::CaptureStore(platform::captures_dir()).free_bytes(platform::captures_dir())) << "\n";
        if (field_capture_paths_.empty()) {
            out << "No capture files yet.\n";
        }
        for (const auto& path : field_capture_paths_) {
            std::error_code ec;
            const auto size = std::filesystem::file_size(path, ec);
            out << "- " << std::filesystem::path(path).filename().string() << " (" << human_bytes(static_cast<long long>(ec ? 0 : size))
                << ") " << std::filesystem::path(path).parent_path().filename().string() << "\n";
        }
        return out.str();
    }
    return text_body_;
}

std::string Ui::audit_body_text(const platform::HttpResponse& r) const {
    // The audit page must never come up blank: a failed request or a non-JSON
    // reply still shows the body the server sent, capped at 4 KiB so a runaway
    // page cannot swamp the text view.
    const size_t kMaxBody = 4096;
    const bool is_json = !r.body.empty() && model::json_parse(r.body, nullptr);
    std::ostringstream out;
    if (!r.ok()) {
        out << "audit request failed: HTTP " << r.status;
        if (!r.error.empty()) out << " (" << r.error << ")";
        out << "\n";
    } else if (!is_json) {
        out << "audit response is not JSON\n";
    }
    if (r.body.empty()) {
        out << "(empty body)\n";
        return out.str();
    }
    if (r.body.size() > kMaxBody) {
        out << r.body.substr(0, kMaxBody) << "\n.. truncated at " << kMaxBody << " bytes";
    } else {
        out << r.body;
    }
    return out.str();
}

std::string Ui::text_footer_for_page() const {
    switch (page_) {
        case Page::Activity: return "s=stream r=history F/X=scroll Esc=back";
        case Page::ApprovalDetail: return "Enter=Deny a=Allow e=egress w=rule Esc=back";
        case Page::TrafficDetail: return "r=replay x=export HAR F/X=scroll Esc=back";
        case Page::Chat: return "Enter/i=message v=talk s=stop n=new Esc=back";
        case Page::Report: return "s=save r=refresh F/X=scroll Esc=back";
        case Page::FieldTool: return "Enter=start/stop r=refresh Esc=back";
        case Page::NewTaskGoal:
        case Page::NewTaskDesc:
            return "Enter=edit Esc=back";
        case Page::NewTaskProfile:
        case Page::NewTaskConfirm:
            return "Enter=open Esc=Y confirm Esc=back";
        case Page::Text:
            return text_footer_.empty() ? "Esc=back" : text_footer_;
        default:
            return "";
    }
}

void Ui::build_rows(std::vector<Row>& rows) {
    rows.clear();
    switch (page_) {
        case Page::Connect:
            rows.push_back({"Server URL: " + short_text(vm_.settings().server_url, 34), [this] {
                start_edit("Server URL", vm_.settings().server_url, false, [this](const std::string& v) {
                    if (!v.empty()) vm_.set_server_url(v);
                });
            }});
            rows.push_back({"Username: " + vm_.settings().username, [this] {
                start_edit("Username", vm_.settings().username, false, [this](const std::string& v) {
                    if (!v.empty()) vm_.set_username(v);
                });
            }});
            rows.push_back({"Password: " + std::string(login_password_.empty() ? "(not set)" : "********"), [this] {
                start_edit("Password (not stored)", "", true, [this](const std::string& v) { login_password_ = v; });
            }});
            rows.push_back({"Login / Connect", [this] {
                if (login_password_.empty()) {
                    start_edit("Password (not stored)", "", true, [this](const std::string& v) {
                        login_password_ = v;
                        if (!v.empty()) vm_.login(v);
                    });
                } else {
                    vm_.login(login_password_);
                }
            }});
            rows.push_back({"Check health (public)", [this] {
                vm_.refresh_health();
                vm_.refresh_pending();
            }});
            break;
        case Page::Home:
            rows.push_back({ui_tr(vm_, "Tasks") + " (" + std::to_string(vm_.tasks().size()) + ")", [this] { push(Page::Tasks); }});
            rows.push_back({ui_tr(vm_, "Approvals") + " (" + std::to_string(vm_.pending().size()) + ")", [this] { push(Page::Approvals); }});
            rows.push_back({ui_tr(vm_, "Findings") + " (" + std::to_string(vm_.findings().total) + ")", [this] { push(Page::Findings); }});
            rows.push_back({ui_tr(vm_, "Traffic"), [this] { push(Page::Traffic); }});
            rows.push_back({ui_tr(vm_, "Chat"), [this] { push(Page::Chat); }});
            rows.push_back({ui_tr(vm_, "Report"), [this] { push(Page::Report); }});
            rows.push_back({ui_tr(vm_, "LLM profiles / pool"), [this] { push(Page::Llm); }});
            rows.push_back({ui_tr(vm_, "System (skills/MCP/logs)"), [this] { push(Page::System); }});
            rows.push_back({ui_tr(vm_, "Field mode"), [this] { push(Page::Field); }});
            rows.push_back({ui_tr(vm_, "Settings / logout"), [this] { push(Page::Settings); }});
            break;
        case Page::Tasks: {
            std::string needle = task_filter_;
            std::transform(needle.begin(), needle.end(), needle.begin(), [](unsigned char c) { return std::tolower(c); });
            for (const auto& t : vm_.tasks()) {
                if (!needle.empty()) {
                    std::string hay = t.id + " " + t.name + " " + t.description + " " + t.status;
                    std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return std::tolower(c); });
                    if (hay.find(needle) == std::string::npos) {
                        continue;
                    }
                }
                std::ostringstream label;
                label << "#" << t.id << " " << short_text(t.name.empty() ? t.description : t.name, 20)
                      << " | " << t.status << " | " << t.goals_met << "/" << t.goals_total;
                if (t.paused) label << " P";
                if (t.queued) label << " Q";
                if (t.stalled) label << " !";
                if (t.turbo) label << " TURBO";
                if (t.id == vm_.active_task_id()) label << " *";
                rows.push_back({label.str(), [this, id = t.id] {
                    vm_.mutable_settings().last_task = id;
                    vm_.save_settings();
                    vm_.refresh_task_detail(id);
                    push(Page::TaskDetail);
                }});
            }
            if (rows.empty()) {
                rows.push_back({vm_.tasks().empty() ? "(no tasks - press n to create)" : "(no tasks match filter)",
                                [this] { push(Page::NewTaskGoal); }});
            }
            break;
        }
        case Page::TaskDetail: {
            const std::string id = vm_.task_detail().id.empty() ? task_id() : vm_.task_detail().id;
            const auto& t = vm_.task_detail();
            if (task_tab_ == 0) {
            rows.push_back({"Activity (live SSE)", [this] { push(Page::Activity); }});
            rows.push_back({"Approvals", [this] { push(Page::Approvals); }});
            rows.push_back({"Findings", [this] { push(Page::Findings); }});
            rows.push_back({ui_tr(vm_, "Chat"), [this] { push(Page::Chat); }});
            rows.push_back({ui_tr(vm_, "Report"), [this] { push(Page::Report); }});
            }
            if (task_tab_ == 1) {
            rows.push_back({"Goals", [this] {
                text_title_ = "Goals - task #" + task_id();
                text_source_ = "goals";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Intents", [this] {
                text_title_ = "Intents - task #" + task_id();
                text_source_ = "intents";
                text_footer_ = std::string("p pause c cancel (") +
                               (intent_cancel_hard_ ? "hard" : "soft") +
                               ") r rerun Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Scope & egress", [this] {
                text_title_ = "Scope - task #" + task_id();
                text_source_ = "scope";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Coverage", [this] {
                text_title_ = "Coverage - task #" + task_id();
                text_source_ = "coverage";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Add scope (IP / CIDR)", [this, id] {
                start_edit("Scope value (e.g. 192.168.4.20)", "", false, [this, id](const std::string& v) {
                    if (!v.empty()) {
                        vm_.add_scope(id, v.find('/') != std::string::npos ? "cidr" : "ip", v);
                    }
                });
            }});
            rows.push_back({"Delete scope by ID", [this, id] {
                start_edit("Scope row ID to delete", "", false, [this, id](const std::string& v) {
                    if (v.empty()) return;
                    vm_.request("DELETE", "/api/tasks/" + model::url_encode(id) + "/scope/" + model::url_encode(v), "",
                                [this, id](const platform::HttpResponse& r) {
                        if (!r.ok()) vm_.set_error("scope delete failed");
                        vm_.refresh_task_extras(id);
                    });
                });
            }});
            rows.push_back({"Target pins", [this, id] {
                vm_.request("GET", "/api/tasks/" + model::url_encode(id) + "/target-pins", "",
                            [this](const platform::HttpResponse& r) {
                    text_title_ = "Target pins - task #" + task_id();
                    text_source_.clear();
                    text_body_ = r.ok() ? r.body : "error: " + r.body;
                    push(Page::Text);
                });
            }});
            rows.push_back({"Revoke target pin by ID", [this, id] {
                start_edit("Pin ID to revoke", "", false, [this, id](const std::string& v) {
                    if (v.empty()) return;
                    vm_.request("POST", "/api/tasks/" + model::url_encode(id) + "/target-pins/" +
                                    model::url_encode(v) + "/revoke", "{}",
                                [this, id](const platform::HttpResponse& r) {
                        if (!r.ok()) vm_.set_error("pin revoke failed");
                        vm_.refresh_task_extras(id);
                    });
                });
            }});
            rows.push_back({"Task rules", [this, id] {
                vm_.request("GET", "/api/tasks/" + model::url_encode(id) + "/intercept-rules", "",
                            [this](const platform::HttpResponse& r) {
                    text_title_ = "Rules - task #" + task_id();
                    text_source_.clear();
                    text_body_ = r.ok() ? r.body : "error: " + r.body;
                    push(Page::Text);
                });
            }});
            rows.push_back({"Waive coverage item", [this, id] {
                start_edit("surface", "", false, [this, id](const std::string& surface) {
                    if (surface.empty()) return;
                    start_edit("risk area", "", false, [this, id, surface](const std::string& risk_area) {
                        if (risk_area.empty()) return;
                        start_edit("actor", "", false,
                                   [this, id, surface, risk_area](const std::string& actor) {
                            if (actor.empty()) return;
                            start_edit("reason (required)", "", false,
                                       [this, id, surface, risk_area, actor](const std::string& reason) {
                                if (reason.empty()) return;
                                std::string err;
                                std::string body = model::build_coverage_waive_body(
                                    surface, risk_area, actor, reason, &err);
                                if (body.empty()) {
                                    vm_.set_error(err.empty() ? "waive body invalid" : err);
                                    return;
                                }
                                ask_confirm("Waive " + short_text(surface, 20) + " (" +
                                                short_text(risk_area, 16) + ", " +
                                                short_text(actor, 16) + ")?",
                                            [this, id, body] {
                                                vm_.request(
                                                    "POST",
                                                    "/api/tasks/" + model::url_encode(id) +
                                                        "/coverage/waive",
                                                    body, [this, id](const platform::HttpResponse& r) {
                                                        if (!r.ok()) vm_.set_error("waive failed");
                                                        vm_.refresh_task_extras(id);
                                                    });
                                            });
                            });
                        });
                    });
                });
            }});
            rows.push_back({"Retarget host", [this, id] {
                start_edit("old host", "", false, [this, id](const std::string& old_host) {
                    if (old_host.empty()) return;
                    start_edit("new base URL", "http://", false, [this, id, old_host](const std::string& neu) {
                        if (neu.empty()) return;
                        ask_confirm("Retarget " + old_host + " -> " + neu + "?", [this, id, old_host, neu] {
                            vm_.request("POST", "/api/tasks/" + model::url_encode(id) + "/retarget",
                                        model::build_retarget_body(old_host, neu),
                                        [this, id](const platform::HttpResponse& r) {
                                text_title_ = "Retarget result";
                                text_body_ = r.ok() ? r.body : "error: " + r.body;
                                text_source_.clear();
                                push(Page::Text);
                                vm_.refresh_task_detail(id);
                            });
                        });
                    });
                });
            }});
            rows.push_back({"Add goal", [this, id] {
                start_edit("Goal text (min 80 chars)", "", false, [this, id](const std::string& v) {
                    if (!model::goal_text_ok(v)) {
                        vm_.set_error(app::tr(vm_.settings().language, "goal must be at least 80 characters"));
                        return;
                    }
                    vm_.request("POST", "/api/tasks/" + model::url_encode(id) + "/goals",
                                model::build_goal_body(v, ""),
                                [this, id](const platform::HttpResponse& r) {
                        if (!r.ok()) vm_.set_error("add goal failed");
                        vm_.refresh_task_extras(id);
                    });
                });
            }});
            }
            if (task_tab_ == 2) {
            rows.push_back({t.paused ? "Resume task" : "Pause task", [this, id, t] {
                vm_.task_action(id, t.paused ? "resume" : "pause");
            }});
            rows.push_back({"Resume planning", [this, id] { vm_.task_action(id, "resume_planning"); }});
            rows.push_back({"Extend +600s", [this, id] { vm_.task_extend(id, 600); }});
            rows.push_back({"Target gate: " + std::string(t.target_gate ? "ON (tap to disable)" : "OFF (tap to enable)"), [this, id, t] {
                if (t.target_gate) {
                    ask_confirm("Disable target gate? Workers may dial outside scope/pins.", [this, id] {
                        vm_.task_patch(id, "target_gate", false);
                    });
                } else {
                    vm_.task_patch(id, "target_gate", true);
                }
            }});
            rows.push_back({"Turbo: " + std::string(t.turbo ? "ON (tap to disable)" : "OFF (tap to enable)"), [this, id, t] {
                if (t.turbo) {
                    vm_.task_patch(id, "turbo", false);
                } else {
                    ask_confirm("Enable Turbo? Auto-approves tool calls and bypasses the approval gate.",
                                [this, id] { vm_.task_patch(id, "turbo", true); }, true);
                }
            }});
            rows.push_back({"LLM chain: " + (t.active_llm_profile_id.empty() ? "(none)" : t.active_llm_profile_id), [this, id] {
                if (vm_.profiles().empty()) {
                    vm_.refresh_profiles();
                    vm_.set_error("profiles loading; open again");
                    return;
                }
                std::vector<long long> ids;
                long long active = 0;
                for (const auto& p : vm_.profiles()) {
                    try { ids.push_back(std::stoll(p.id)); } catch (...) {}
                    if (p.is_default) {
                        try { active = std::stoll(p.id); } catch (...) {}
                    }
                }
                if (active == 0 && !ids.empty()) active = ids.front();
                ask_confirm("Set task LLM chain to " + std::to_string(ids.size()) + " profile(s), active " +
                                std::to_string(active) + "?",
                            [this, id, ids, active] {
                                vm_.task_set_llm(id, ids, active);
                            });
            }});
            rows.push_back({"Delete task", [this, id] {
                ask_confirm("Delete task #" + id + "? This cannot be undone.", [this, id] {
                    vm_.task_delete(id);
                    pop();
                });
            }});
            }
            break;
        }
        case Page::NewTaskProfile: {
            for (size_t i = 0; i < vm_.profiles().size(); ++i) {
                const auto& p = vm_.profiles()[i];
                const bool selected = i < new_profile_selected_.size() && new_profile_selected_[i];
                std::ostringstream label;
                label << (selected ? "[x] " : "[ ] ") << short_text(p.name, 22) << " | " << short_text(p.model, 14)
                      << " | " << p.context_window_k << "k";
                rows.push_back({label.str(), [this, i] {
                    if (i < new_profile_selected_.size()) {
                        new_profile_selected_[i] = !new_profile_selected_[i];
                    }
                    render();
                }});
            }
            if (vm_.profiles().empty()) {
                rows.push_back({"(no profiles loaded)", [this] { vm_.refresh_profiles(); }});
            }
            rows.push_back({"Continue to confirm ->", [this] {
                const bool any = std::any_of(new_profile_selected_.begin(), new_profile_selected_.end(),
                                             [](bool v) { return v; });
                if (!any) {
                    vm_.set_error("Select at least one LLM profile");
                    return;
                }
                push(Page::NewTaskConfirm);
            }});
            break;
        }
        case Page::NewTaskConfirm: {
            rows.push_back({"Create task (safe defaults)", [this] {
                if (!model::goal_text_ok(new_goal_)) {
                    vm_.set_error(app::tr(vm_.settings().language, "goal must be at least 80 characters"));
                    return;
                }
                std::vector<long long> ids;
                for (size_t i = 0; i < vm_.profiles().size() && i < new_profile_selected_.size(); ++i) {
                    if (new_profile_selected_[i]) {
                        try { ids.push_back(std::stoll(vm_.profiles()[i].id)); } catch (...) {}
                    }
                }
                vm_.create_task(new_goal_, new_desc_, ids, new_options_, [this](bool ok, const std::string&) {
                    if (ok) {
                        reset_to(Page::Tasks);
                    }
                });
            }});
            rows.push_back({"Turbo: " + std::string(new_options_.explicit_turbo ? "ON" : "OFF") + " (tap to toggle)", [this] {
                if (!new_options_.explicit_turbo) {
                    ask_confirm("Enable Turbo? Auto-approves tool calls and bypasses the approval gate.", [this] {
                        new_options_.explicit_turbo = true;
                        render();
                    }, true);
                } else {
                    new_options_.explicit_turbo = false;
                    render();
                }
            }});
            rows.push_back({"Target gate: " + std::string(new_options_.target_gate ? "ON" : "OFF") + " (tap to toggle)", [this] {
                if (new_options_.target_gate) {
                    ask_confirm("Disable target gate? Workers may dial outside scope.", [this] {
                        new_options_.target_gate = false;
                        render();
                    });
                } else {
                    new_options_.target_gate = true;
                    render();
                }
            }});
            rows.push_back({"Coverage mode: " + std::string(new_options_.coverage_enabled ? "ON" : "OFF"), [this] {
                new_options_.coverage_enabled = !new_options_.coverage_enabled;
                render();
            }});
            rows.push_back({"Edit goal", [this] {
                start_edit("Task goal", new_goal_, false, [this](const std::string& v) { new_goal_ = v; render(); });
            }});
            rows.push_back({"Edit description", [this] {
                start_edit("Description", new_desc_, false, [this](const std::string& v) { new_desc_ = v; render(); });
            }});
            rows.push_back({"Choose profiles", [this] { push(Page::NewTaskProfile); }});
            break;
        }
        case Page::Approvals: {
            if (approval_tab_ == 0) {
                for (const auto& p : vm_.pending()) {
                    std::ostringstream label;
                    label << "[" << p.risk.level << " " << p.risk.score << "] #" << p.task_id << " "
                          << short_text(p.agent_name, 10) << " " << short_text(p.tool_name, 12) << ": "
                          << short_text(p.summary_text(), 26);
                    rows.push_back({label.str(), [this, id = p.id] {
                        pending_id_ = id;
                        allow_egress_ = false;
                        push(Page::ApprovalDetail);
                    }});
                }
                if (vm_.pending().empty()) {
                    rows.push_back({"No pending approvals", [this] { vm_.refresh_pending(); }});
                }
            } else if (approval_tab_ == 1) {
                std::string error;
                const auto parsed = parse_decision_rows(approval_history_json_, "history", &error);
                for (auto& row : parsed) {
                    rows.push_back({row, nullptr});
                }
                if (!error.empty()) {
                    rows.push_back({short_text("history: " + error, 42), [this] { fetch_approval_history(); }});
                } else if (rows.empty()) {
                    rows.push_back({"No history", nullptr});
                }
            } else {
                std::string error;
                const auto parsed = parse_decision_rows(approval_rules_json_, "rules", &error);
                for (auto& row : parsed) {
                    rows.push_back({row, nullptr});
                }
                if (!error.empty()) {
                    rows.push_back({short_text("rules: " + error, 42), [this] { fetch_approval_rules(); }});
                } else if (rows.empty()) {
                    rows.push_back({"No rules", nullptr});
                }
            }
            break;
        }
        case Page::Findings: {
            if (findings_view_ != FindingsView::List) {
                if (!findings_view_error_.empty()) {
                    rows.push_back({short_text(findings_view_error_, 42), nullptr});
                } else if (!findings_view_loaded_) {
                    rows.push_back({"(loading)", nullptr});
                } else {
                    for (const auto& entry : findings_view_rows_) {
                        std::ostringstream label;
                        label << short_text(entry.first, 28) << "  " << entry.second;
                        rows.push_back({label.str(), nullptr});
                    }
                    if (rows.empty()) {
                        rows.push_back({"No groups", nullptr});
                    }
                }
                break;
            }
            for (const auto& f : vm_.findings().items) {
                std::ostringstream label;
                label << "[" << f.severity << "] " << f.status << "/" << f.verification_status
                      << " " << short_text(f.name, 22) << " #" << f.id;
                rows.push_back({label.str(), [this, id = f.id] {
                    finding_id_ = id;
                    show_finding_bindings_ = false;
                    show_finding_lineage_ = false;
                    push(Page::FindingDetail);
                }});
            }
            if (rows.empty()) {
                rows.push_back({"(no findings)", [this] {
                    vm_.refresh_findings(value_at(kSeverities, finding_severity_), value_at(kStatuses, finding_status_),
                                         value_at(kVerify, finding_verification_), finding_query_, 1);
                }});
            }
            break;
        }
        case Page::Traffic: {
            for (const auto& row : vm_.traffic()) {
                std::ostringstream label;
                label << short_text(row.time, 8) << " " << short_text(row.method, 6) << " " << row.status
                      << " " << short_text(row.host, 18) << short_text(row.path, 16);
                Row entry{label.str(), [this, id = row.id] {
                    vm_.refresh_traffic_exchange(id);
                    push(Page::TrafficDetail);
                }};
                entry.accent = traffic_status_accent(row.status);
                rows.push_back(std::move(entry));
            }
            if (rows.empty()) {
                // "Traffic capture is off" only once command stats have loaded;
                // traffic_enabled defaults false, so an unloaded command center
                // must not claim capture is off.
                const auto& cmd = vm_.command();
                rows.push_back({(cmd.loaded && !cmd.traffic_enabled)
                                    ? app::tr(vm_.settings().language, "Traffic capture is off")
                                    : std::string("(no traffic)"),
                                [this] {
                                    vm_.refresh_traffic(traffic_host_, traffic_method_, traffic_query_, 0);
                                }});
            }
            break;
        }
        case Page::Llm: {
            const auto& profiles = vm_.profiles();
            // Track the profile the selection rests on: the "Reset breaker" row
            // below the list needs an id, and by the time it is entered the
            // selection has already moved off the profile rows.
            if (selected_ >= 0 && selected_ < static_cast<int>(profiles.size())) {
                llm_profile_id_ = profiles[static_cast<size_t>(selected_)].id;
            } else if (profiles.empty()) {
                llm_profile_id_.clear();
            }
            for (const auto& p : profiles) {
                // Star, name and model stay in the label; the context window
                // goes to the card trail slot, which the 42-character label
                // clip cannot eat.
                std::string label = profile_row_label(p);
                const auto append_if_fits = [&label](const std::string& extra) {
                    const std::string candidate = label + extra;
                    if (row_label_fits(candidate)) {
                        label = candidate;
                    }
                };
                if (!p.reasoning_effort.empty()) append_if_fits(" | " + p.reasoning_effort);
                if (p.pool_exclude) append_if_fits(" | excl");
                // Enter on a profile row only ever asks to make it active; it
                // never touches the pool breaker.
                Row entry{label, [this, id = p.id, name = p.name] {
                    ask_confirm("Set active profile to " + name + "?", [this, id] { vm_.set_active_profile(id); });
                }};
                entry.trail = std::to_string(p.context_window_k) + "k";
                rows.push_back(std::move(entry));
            }
            if (rows.empty()) {
                rows.push_back({vm_.profiles_error().empty() ? "(no profiles)" : vm_.profiles_error(),
                                [this] { vm_.refresh_profiles(); }});
            }
            rows.push_back({"Reset breaker", [this] {
                const std::string id = llm_profile_id_;
                bool known = false;
                for (const auto& p : vm_.profiles()) {
                    if (!id.empty() && p.id == id) {
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    vm_.set_error("select a profile row first");
                    render();
                    return;
                }
                ask_confirm("Reset pool breaker for this profile?", [this, id] { vm_.reset_pool(id); });
            }});
            break;
        }
        case Page::System:
            rows.push_back({"Skills", [this] {
                text_title_ = "Skills";
                text_source_ = "skills";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"MCP servers", [this] {
                text_title_ = "MCP servers";
                text_source_ = "mcp";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Logs (tail 50)", [this] {
                text_title_ = "Logs";
                text_source_ = "logs";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Health / isolation", [this] {
                text_title_ = "Health";
                text_source_ = "health";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({"Audit", [this] {
                text_title_ = "Audit";
                text_source_.clear();
                text_footer_ = "Esc=back";
                if (suppress_network_) {
                    text_body_ = "(audit fetch skipped: network suppressed)";
                    push(Page::Text);
                    return;
                }
                text_body_ = "(loading..)";
                push(Page::Text);
                vm_.request("GET", "/api/audit?limit=30", "", [this](const platform::HttpResponse& r) {
                    if (page_ != Page::Text || text_title_ != "Audit") {
                        return;
                    }
                    text_body_ = audit_body_text(r);
                    render();
                });
            }});
            break;
        case Page::Settings:
            rows.push_back({"Connection", nullptr, true, true});
            rows.push_back({"Server URL: " + short_text(vm_.settings().server_url, 34), [this] {
                start_edit("Server URL", vm_.settings().server_url, false, [this](const std::string& v) {
                    if (!v.empty()) vm_.set_server_url(v);
                });
            }});
            rows.push_back({"Username: " + vm_.settings().username, [this] {
                start_edit("Username", vm_.settings().username, false, [this](const std::string& v) {
                    if (!v.empty()) vm_.set_username(v);
                });
            }});
            rows.push_back({"Display", nullptr, true, true});
            rows.push_back({"Language: " + vm_.settings().language + " (cycle)", [this] {
                const std::string next = app::next_language(vm_.settings().language);
                vm_.set_language(next);
                render();
            }});
            rows.push_back({"Brightness: " + std::to_string(vm_.settings().brightness_percent) + "% (cycle)", [this] {
                int b = vm_.settings().brightness_percent;
                b = b <= 20 ? 100 : b - 20;
                vm_.set_brightness(b);
                render();
            }});
            rows.push_back({"Field", nullptr, true, true});
            rows.push_back({ui_tr(vm_, "Field authorization ack") + ": " + std::string(vm_.settings().field_authorization_ack ? "YES" : "NO"), [this] {
                vm_.mutable_settings().field_authorization_ack = !vm_.settings().field_authorization_ack;
                vm_.save_settings();
                render();
            }});
            rows.push_back({"About", nullptr, true, true});
            rows.push_back({"About / license", [this] {
                text_title_ = "About ARTEX Pocket";
                text_source_.clear();
                text_body_ = "ARTEX Pocket 0.1.0\nOperator console + field client for ARTEX v0.7.2.\nLicense: AGPL-3.0-only.\nReuses Threat Matrix keyboard patterns (MIT).\nCMake/LVGL/packaging structure derived from CardputerZero/Template (MIT, M5Stack Technology CO LTD).\nNo password stored; JWT saved 0600.";
                text_footer_ = "Esc=back";
                push(Page::Text);
            }});
            rows.push_back({ui_tr(vm_, "Logout (clears token)"), [this] {
                ask_confirm("Sign out and clear the saved token?", [this] { vm_.logout(); login_password_.clear(); });
            }});
            break;
        case Page::Field:
            rows.push_back({"Wi-Fi scan (wlan0 managed)", [this] { field_open_tool("wifi_scan"); }});
            rows.push_back({"USB monitor + packet capture", [this] { field_open_tool("packet"); }});
            rows.push_back({"Probe sniffer (USB monitor)", [this] { field_open_tool("probe"); }});
            rows.push_back({"BLE scan", [this] { field_open_tool("ble"); }});
            rows.push_back({"nmap host/port scan", [this] { field_open_tool("nmap"); }});
            rows.push_back({"Captures", [this] { field_open_captures(); }});
            rows.push_back({"Sync captures -> ARTEX task", [this] { field_open_sync(); }});
            break;
        case Page::FieldSync: {
            if (!suppress_network_) {
                field_refresh_captures();
            }
            for (size_t i = 0; i < field_captures_.size(); ++i) {
                const auto& entry = field_captures_[i];
                const std::string name = std::filesystem::path(entry.path).filename().string();
                const std::string label = std::string(entry.synced ? "[synced] " : "[pending] ") + short_text(name, 26) +
                                          " " + human_bytes(entry.bytes);
                rows.push_back({label, [this, i, name] {
                    ask_confirm("Upload " + short_text(name, 24) + " to task #" + task_id() + " and ask the agent to analyze it?",
                                [this, i] { field_capture_selected_ = static_cast<int>(i); field_upload_selected(); });
                }});
            }
            if (field_captures_.empty()) {
                rows.push_back({"(no captures found)", [this] { field_refresh_captures(); }});
            }
            rows.push_back({"Push scan assets + scope to task #" + task_id(), [this] {
                if (field_nmap_hosts_.empty() && field_wifi_rows_.empty()) {
                    vm_.set_error("run a Wi-Fi or nmap scan first");
                    render();
                    return;
                }
                ask_confirm("Push " + std::to_string(field_nmap_hosts_.size()) + " nmap host(s) as assets and scope?",
                            [this] { field_push_assets(); });
            }});
            rows.push_back({"Refresh captures", [this] { field_refresh_captures(); render(); }});
            break;
        }
        default:
            break;
    }
}

bool Ui::handle_edit_key(uint32_t key) {
    if (key == LV_KEY_ENTER) {
        const std::string value = edit_buffer_;
        auto callback = edit_callback_;
        input_mode_ = InputMode::None;
        edit_callback_ = nullptr;
        render();
        if (callback) {
            callback(value);
        }
        return true;
    }
    if (key == LV_KEY_ESC) {
        input_mode_ = InputMode::None;
        edit_callback_ = nullptr;
        render();
        return true;
    }
    if (key == LV_KEY_BACKSPACE || key == LV_KEY_DEL) {
        if (!edit_buffer_.empty()) {
            edit_buffer_.pop_back();
        }
        render();
        return true;
    }
    if (key >= 32 && key <= 126) {
        if (edit_buffer_.size() < 4000) {
            edit_buffer_.push_back(static_cast<char>(key));
        }
        render();
        return true;
    }
    return true;
}

bool Ui::handle_confirm_key(uint32_t key) {
    const bool confirm = confirm_turbo_ ? (key == 'y' || key == 'Y') : (key == LV_KEY_ENTER);
    if (confirm) {
        auto action = confirm_action_;
        input_mode_ = InputMode::None;
        confirm_action_ = nullptr;
        render();
        if (action) {
            action();
        }
        return true;
    }
    if (key == LV_KEY_ESC) {
        input_mode_ = InputMode::None;
        confirm_action_ = nullptr;
        render();
        return true;
    }
    return true;
}

bool Ui::handle_key(uint32_t key, bool long_pressed) {
    if (long_pressed) {
        return key != LV_KEY_ESC;
    }
    if (input_mode_ == InputMode::EditField) {
        return handle_edit_key(key);
    }
    if (input_mode_ == InputMode::Confirm) {
        return handle_confirm_key(key);
    }
    note_.clear();

    if (key == LV_KEY_ESC) {
        if (page_ == Page::Connect || page_ == Page::Home) {
            return true;
        }
        pop();
        return true;
    }

    const bool is_up = (key == LV_KEY_UP || key == LV_KEY_PREV);
    const bool is_down = (key == LV_KEY_DOWN || key == LV_KEY_NEXT);
    if (!rows_.empty() && (is_up || is_down)) {
        const int step = is_up ? -1 : 1;
        int next = selected_ + step;
        if (next < 0) next = static_cast<int>(rows_.size()) - 1;
        if (next >= static_cast<int>(rows_.size())) next = 0;
        selected_ = next;
        render();
        return true;
    }
    if (!rows_.empty() && key == LV_KEY_ENTER) {
        if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) {
            auto action = rows_[static_cast<size_t>(selected_)].action;
            if (action) {
                action();
            }
        }
        return true;
    }
    if (rows_.empty() && (is_up || is_down)) {
        const int step = is_down ? 24 : -24;
        scroll_top_ = std::max(0, scroll_top_ + step);
        if (scroll_box_) {
            lv_obj_scroll_by(scroll_box_, 0, step, LV_ANIM_OFF);
        }
        return true;
    }
    if (rows_.empty() && key == LV_KEY_ENTER) {
        if (page_ == Page::ApprovalDetail) {
            ask_confirm("Deny this tool call?", [this] {
                vm_.decide_pending(pending_id_, "denied", false);
                pop();
            });
            return true;
        }
        if (page_ == Page::Chat) {
            open_chat_composer("");
            return true;
        }
        if (page_ == Page::FieldTool) {
            field_toggle_tool();
            return true;
        }
        if (page_ == Page::NewTaskGoal || page_ == Page::NewTaskDesc) {
            enter_page(page_);
            return true;
        }
        return true;
    }
    // On device KEY_Z / KEY_C are remapped to LV_KEY_LEFT / LV_KEY_RIGHT before
    // they reach the app (platform/linux_input.cpp), so the tab pages cycle on
    // those keys too: LEFT = previous (z), RIGHT = next (c). Other pages keep
    // LEFT/RIGHT untouched.
    if (key == LV_KEY_LEFT || key == LV_KEY_RIGHT) {
        if (page_ == Page::TaskDetail || page_ == Page::Approvals || page_ == Page::TrafficDetail) {
            return handle_page_shortcut(key == LV_KEY_RIGHT ? 'c' : 'z');
        }
    }
    if (key >= 32 && key <= 126) {
        return handle_page_shortcut(key);
    }
    return true;
}

bool Ui::handle_page_shortcut(uint32_t key) {
    const char c = static_cast<char>(key);
    switch (page_) {
        case Page::Text:
            if (text_source_ == "intents") {
                const std::string intents = vm_.task_intents_text();
                const std::string tid = task_id();
                // Parse the first intents array entry's id with cJSON; "" when
                // the document has no usable intents array or first id.
                auto first_intent_id = [intents]() -> std::string {
                    cJSON* root = nullptr;
                    if (!model::json_parse(intents, &root)) return "";
                    std::string iid;
                    const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "intents");
                    if (cJSON_IsArray(arr)) {
                        const cJSON* first = cJSON_GetArrayItem(arr, 0);
                        if (first) iid = model::json_id(first);
                    }
                    cJSON_Delete(root);
                    return iid;
                };
                auto intent_control = [this, first_intent_id, tid](const std::string& action,
                                                                    const std::string& reason,
                                                                    const std::string& mode) {
                    const std::string iid = first_intent_id();
                    if (iid.empty()) {
                        vm_.set_error("intent has no id");
                        return;
                    }
                    const std::string url = "/api/tasks/" + model::url_encode(tid) + "/intents/" +
                                            model::url_encode(iid) + "/control";
                    const std::string body = model::build_intent_control_body(action, reason, mode);
                    vm_.request("POST", url, body, [this, tid](const platform::HttpResponse& r) {
                        if (!r.ok()) vm_.set_error("intent control failed");
                        vm_.refresh_task_extras(tid);
                    });
                };
                if (c == 'p') {
                    // Toggle pause/resume. Paused if the document root says
                    // "paused": true or the first intent is paused (status or
                    // flag); parsed with cJSON so spacing does not matter.
                    bool paused = model::json_bool(intents, "paused", false);
                    if (!paused) {
                        cJSON* root = nullptr;
                        if (model::json_parse(intents, &root)) {
                            const cJSON* arr = cJSON_GetObjectItemCaseSensitive(root, "intents");
                            const cJSON* first = cJSON_IsArray(arr) ? cJSON_GetArrayItem(arr, 0) : nullptr;
                            if (first) {
                                if (model::get_bool(first, "paused", false) ||
                                    model::get_string(first, "status") == "paused") {
                                    paused = true;
                                }
                            }
                            cJSON_Delete(root);
                        }
                    }
                    intent_control(paused ? "resume" : "pause", "", "soft");
                    return true;
                }
                if (c == 'h') {
                    intent_cancel_hard_ = !intent_cancel_hard_;
                    text_footer_ = std::string("p pause c cancel (") +
                                   (intent_cancel_hard_ ? "hard" : "soft") +
                                   ") r rerun Esc=back";
                    render();
                    return true;
                }
                if (c == 'c') {
                    start_edit("Cancel reason (required)", "", false, [this, intent_control](const std::string& reason) {
                        if (reason.empty()) return;  // empty reason does not post
                        intent_control("cancel", reason, intent_cancel_hard_ ? "hard" : "soft");
                    });
                    return true;
                }
                if (c == 'r') {
                    const std::string iid = first_intent_id();
                    if (iid.empty()) {
                        vm_.set_error("intent has no id");
                        return true;
                    }
                    const std::string url = "/api/tasks/" + model::url_encode(tid) + "/intents/" +
                                            model::url_encode(iid) + "/rerun";
                    vm_.request("POST", url, "{}", [this, tid](const platform::HttpResponse& r) {
                        if (!r.ok()) vm_.set_error("intent rerun failed");
                        vm_.refresh_task_extras(tid);
                    });
                    return true;
                }
            }
            break;
        case Page::Connect:
            if (c == 'r') {
                vm_.refresh_health();
                return true;
            }
            break;
        case Page::Home:
            if (c == 'r') {
                vm_.refresh_all();
                return true;
            }
            break;
        case Page::Tasks:
            if (c == 'n') {
                new_goal_ = "Inspect the scoped target and report observed facts";
                new_desc_ = "Created from ARTEX Pocket";
                new_profile_selected_.clear();
                new_options_ = model::TaskOptions{};
                new_options_.target_gate = true;
                new_options_.coverage_enabled = true;
                new_options_.explicit_turbo = false;
                new_options_.timeout_seconds = 600;
                new_options_.task_mode = "goal";
                push(Page::NewTaskGoal);
                return true;
            }
            if (c == 'r') {
                vm_.refresh_tasks();
                return true;
            }
            if (c == 'f') {
                start_edit("Filter tasks (id/name/status)", task_filter_, false, [this](const std::string& v) {
                    task_filter_ = v;
                    render();
                });
                return true;
            }
            break;
        case Page::TaskDetail:
            if (c == 'z' || c == 'c') {
                task_tab_ = (task_tab_ + (c == 'c' ? 1 : 2)) % 3;
                selected_ = 0;
                scroll_top_ = 0;
                render();
                return true;
            }
            if (c == 'r' && !vm_.task_detail().id.empty()) {
                vm_.refresh_task_detail(vm_.task_detail().id);
                return true;
            }
            break;
        case Page::Approvals:
            if (c == 'z' || c == 'c') {
                approval_tab_ = (approval_tab_ + (c == 'c' ? 1 : 2)) % 3;
                selected_ = 0;
                scroll_top_ = 0;
                enter_page(Page::Approvals);
                render();
                return true;
            }
            if (c == 'r') {
                vm_.refresh_pending();
                return true;
            }
            if (c == 'b') {
                std::vector<std::string> ids;
                for (const auto& p : vm_.pending()) ids.push_back(p.id);
                if (!ids.empty()) {
                    ask_confirm("Deny all " + std::to_string(ids.size()) + " pending requests?", [this, ids] {
                        vm_.batch_decide(ids, "denied", false);
                    });
                }
                return true;
            }
            break;
        case Page::ApprovalDetail:
            if (c == 'd') {
                ask_confirm("Deny this tool call?", [this] {
                    vm_.decide_pending(pending_id_, "denied", false);
                    pop();
                });
                return true;
            }
            if (c == 'a') {
                ask_confirm(allow_egress_ ? "Allow this tool call AND request egress?" : "Allow this tool call?", [this] {
                    vm_.decide_pending(pending_id_, "allowed", allow_egress_);
                    pop();
                });
                return true;
            }
            if (c == 'e') {
                allow_egress_ = !allow_egress_;
                render();
                return true;
            }
            if (c == 'w') {
                ask_confirm("Create an always-allow rule for this argv? Request stays pending.", [this] {
                    vm_.always_allow(pending_id_);
                    render();
                });
                return true;
            }
            break;
        case Page::Activity:
            if (c == 's') {
                if (vm_.stream_active()) {
                    vm_.stop_activity_stream();
                } else {
                    vm_.start_activity_stream(task_id());
                }
                render();
                return true;
            }
            if (c == 'r') {
                vm_.stop_activity_stream();
                vm_.start_activity_stream(task_id());
                return true;
            }
            break;
        case Page::Findings:
            if (c == 's') {
                findings_view_ = FindingsView::List;
                cycle(kSeverities, finding_severity_);
                enter_page(Page::Findings);
                render();
                return true;
            }
            if (c == 't') {
                findings_view_ = FindingsView::List;
                cycle(kStatuses, finding_status_);
                enter_page(Page::Findings);
                render();
                return true;
            }
            if (c == 'v') {
                findings_view_ = FindingsView::List;
                cycle(kVerify, finding_verification_);
                enter_page(Page::Findings);
                render();
                return true;
            }
            if (c == 'f') {
                start_edit("Search findings", finding_query_, false, [this](const std::string& v) {
                    findings_view_ = FindingsView::List;
                    finding_query_ = v;
                    enter_page(Page::Findings);
                });
                return true;
            }
            if (c == 'g') {
                if (findings_view_ == FindingsView::Groups) {
                    findings_view_ = FindingsView::List;
                    render();
                } else {
                    fetch_findings_view("/api/exploration/findings/groups", FindingsView::Groups);
                }
                return true;
            }
            if (c == 'a') {
                if (findings_view_ == FindingsView::Assets) {
                    findings_view_ = FindingsView::List;
                    render();
                } else {
                    fetch_findings_view("/api/exploration/findings/asset-tree", FindingsView::Assets);
                }
                return true;
            }
            if (c == 'x') {
                // Each press advances md-single -> csv -> json and exports in
                // that format; the hint line shows the format in use.
                const std::string format = cycle(kExportFormats, finding_export_format_);
                const char* ext = format == "csv" ? "csv" : (format == "json" ? "json" : "md");
                const std::string url = model::build_findings_export_url(format, "filtered");
                vm_.request("GET", url, "", [this, ext](const platform::HttpResponse& r) {
                    if (!r.ok()) {
                        vm_.set_error("export failed: " + r.body);
                        return;
                    }
                    export_to_file("findings-export", r.body, ext);
                }, 30000, 2 * 1024 * 1024);
                render();
                return true;
            }
            break;
        case Page::FindingDetail: {
            if (!vm_.finding_detail()) break;
            const auto& f = *vm_.finding_detail();
            if (c == 's') {
                vm_.patch_finding(finding_id_, "status", next_in_cycle(kFindingStatusCycle, f.status));
                return true;
            }
            if (c == 'p') {
                vm_.patch_finding(finding_id_, "report_state", next_in_cycle(kReportStateCycle, f.report_state));
                return true;
            }
            if (c == 'v') {
                vm_.patch_finding(finding_id_, "severity", next_in_cycle(kFindingSeverityCycle, f.severity));
                return true;
            }
            if (c == 'r') {
                start_edit("Retest notes", "", false, [this](const std::string& notes) {
                    vm_.retest_finding(finding_id_, notes);
                });
                return true;
            }
            if (c == 'd') {
                start_edit("Deepen description", "", false, [this](const std::string& desc) {
                    if (!desc.empty()) vm_.deepen_finding(finding_id_, desc);
                });
                return true;
            }
            if (c == 'b') {
                show_finding_bindings_ = !show_finding_bindings_;
                if (show_finding_bindings_) vm_.refresh_finding_bindings(finding_id_);
                render();
                return true;
            }
            if (c == 't') {
                start_edit("Binding ID for response body", "", false, [this](const std::string& binding) {
                    if (!binding.empty()) vm_.refresh_finding_traffic_body(finding_id_, binding, "response");
                });
                return true;
            }
            if (c == 'l') {
                show_finding_lineage_ = !show_finding_lineage_;
                if (show_finding_lineage_) vm_.refresh_finding_lineage(finding_id_);
                render();
                return true;
            }
            if (c == 'x') {
                ask_confirm("Delete finding #" + finding_id_ + "?", [this] {
                    vm_.delete_finding(finding_id_);
                    pop();
                });
                return true;
            }
            break;
        }
        case Page::Traffic:
            if (c == 'h') {
                start_edit("Filter host", traffic_host_, false, [this](const std::string& v) {
                    traffic_host_ = v;
                    enter_page(Page::Traffic);
                });
                return true;
            }
            if (c == 'm') {
                int idx = 0;
                for (size_t i = 0; i < kMethods.size(); ++i) {
                    if (kMethods[i] == traffic_method_) idx = static_cast<int>(i);
                }
                traffic_method_ = cycle(kMethods, idx);
                enter_page(Page::Traffic);
                render();
                return true;
            }
            if (c == 'f') {
                start_edit("Filter query text", traffic_query_, false, [this](const std::string& v) {
                    traffic_query_ = v;
                    enter_page(Page::Traffic);
                });
                return true;
            }
            if (c == 'r') {
                vm_.refresh_traffic(traffic_host_, traffic_method_, traffic_query_, vm_.traffic_page());
                return true;
            }
            if (c == 'n' && vm_.traffic_has_next()) {
                vm_.refresh_traffic(traffic_host_, traffic_method_, traffic_query_, vm_.traffic_page() + 1);
                return true;
            }
            if (c == 'p' && vm_.traffic_page() > 0) {
                vm_.refresh_traffic(traffic_host_, traffic_method_, traffic_query_, vm_.traffic_page() - 1);
                return true;
            }
            if (c == 'x') {
                vm_.request("GET", "/api/traffic/export/har?", "", [this](const platform::HttpResponse& r) {
                    if (!r.ok()) {
                        vm_.set_error("HAR export failed: " + r.body);
                        return;
                    }
                    export_to_file("traffic-export", r.body, "har");
                }, 60000, 8 * 1024 * 1024);
                return true;
            }
            break;
        case Page::TrafficDetail:
            if (c == 'z' || c == 'c') {
                traffic_pane_ = (traffic_pane_ + (c == 'c' ? 1 : 2)) % 3;
                scroll_top_ = 0;
                render();
                return true;
            }
            if (c == 'r') {
                ask_confirm("Replay this request against the target?", [this] { vm_.replay_traffic(vm_.traffic_detail().id); });
                return true;
            }
            if (c == 'x') {
                vm_.request("GET", "/api/traffic/export/har?", "", [this](const platform::HttpResponse& r) {
                    if (!r.ok()) {
                        vm_.set_error("HAR export failed");
                        return;
                    }
                    export_to_file("traffic-export", r.body, "har");
                }, 60000, 8 * 1024 * 1024);
                return true;
            }
            break;
        case Page::Chat:
            if (c == 'v') {
                if (voice_recording_) stop_voice();
                else start_voice();
                return true;
            }
            if (c == 'i') {
                open_chat_composer("");
                return true;
            }
            if (c == 's') {
                vm_.stop_chat(task_id());
                return true;
            }
            if (c == 'n') {
                vm_.request("POST", "/api/exploration/main-session/new?task=" + model::url_encode(task_id()), "{}",
                            [this](const platform::HttpResponse& r) {
                    if (!r.ok()) vm_.set_error("new session failed");
                    render();
                });
                return true;
            }
            break;
        case Page::Report:
            if (c == 's') {
                vm_.save_report(task_id());
                note_ = vm_.report_saved_path().empty() ? "save failed" : "saved " + short_text(vm_.report_saved_path(), 40);
                render();
                return true;
            }
            if (c == 'r') {
                vm_.fetch_report(task_id());
                return true;
            }
            break;
        case Page::Llm:
            if (c == 'r') {
                if (selected_ >= 0 && selected_ < static_cast<int>(vm_.profiles().size())) {
                    const std::string id = vm_.profiles()[static_cast<size_t>(selected_)].id;
                    ask_confirm("Reset pool breaker for this profile?", [this, id] { vm_.reset_pool(id); });
                }
                return true;
            }
            if (c == 'o') {
                vm_.refresh_profiles();
                vm_.refresh_pool();
                return true;
            }
            break;
        case Page::FieldTool:
            if (c == 'r') {
                field_poll_tool();
                return true;
            }
            break;
        default:
            break;
    }
    return false;
}

void Ui::open_chat_composer(const std::string& initial) {
    start_edit("Message to main agent", initial, false, [this](const std::string& message) {
        if (!message.empty()) {
            vm_.send_chat(task_id(), message);
        }
    });
}

std::string Ui::voice_temp_path() {
    std::string err;
    platform::ensure_directory(platform::data_root(), &err);
    // Private per-process name under the app data dir (0700) instead of a
    // predictable world-readable /tmp file.
    const std::string dir = platform::data_root() + "/voice";
    platform::ensure_directory(dir, &err);
    return dir + "/voice-" + std::to_string(::getpid()) + ".wav";
}

void Ui::start_voice() {
    voice_proc_ = std::make_unique<platform::ProcessHandle>();
    voice_temp_path_ = voice_temp_path();
    const bool ok = voice_proc_->start(
        {"arecord", "-D", "plughw:CARD=ES8389Audio,DEV=0", "-f", "S16_LE", "-r", "16000", "-c", "1",
         "-d", "12", "-t", "wav", voice_temp_path_});
    if (!ok) {
        voice_proc_.reset();
        voice_recording_ = false;
        note_ = "mic failed";
        render();
        return;
    }
    voice_recording_ = true;
    note_ = "listening - v stops";
    render();
}

void Ui::stop_voice() {
    if (voice_proc_) voice_proc_->stop();
    voice_proc_.reset();
    voice_recording_ = false;
    const auto& settings = vm_.settings();
    if (settings.token.empty() || task_id().empty()) {
        note_ = "voice saved, no task";
        render();
        return;
    }
    if (job_) {
        return;  // another upload is already running
    }
    // Upload on a worker thread; the result lands in on_tick() like any field job.
    field_join_job();
    job_ = std::make_unique<FieldJob>();
    job_->kind = "voice";
    note_ = "sending voice..";
    render();
    const std::string server = settings.server_url;
    const std::string token = settings.token;
    const std::string task = task_id();
    const std::string path = voice_temp_path_;
    job_thread_ = std::thread([this, server, token, task, path] {
        auto result = platform::upload_capture_and_chat(server, token, task, path, "voice",
                                                        "voice.wav", true);
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (!job_) return;
        job_->ok = result.ok;
        job_->error = result.error;
        job_done_ = true;
    });
}

void Ui::on_tick() {
    vm_.drain();
    if (job_) {
        field_apply_job_result();
    }
    if (voice_recording_ && voice_proc_ && !voice_proc_->running()) {
        stop_voice();
    }
    // A 409 means the message never reached the agent. The overlay closes when
    // the message is sent, so put the text back; when the operator already has
    // a composer open, leave that draft alone. The answer is only marked seen
    // once the draft is safe (restored, or already sitting in the open
    // overlay); otherwise it stays pending and a later tick restores it.
    if (vm_.chat_undelivered_seq() != chat_undelivered_seen_ && page_ == Page::Chat) {
        if (input_mode_ != InputMode::EditField) {
            chat_undelivered_seen_ = vm_.chat_undelivered_seq();
            open_chat_composer(vm_.chat_undelivered_message());
        } else if (edit_buffer_ == vm_.chat_undelivered_message()) {
            chat_undelivered_seen_ = vm_.chat_undelivered_seq();
        }
    }
    const auto state = vm_.state();
    if (state != last_state_) {
        last_state_ = state;
        if (state == viewmodel::ConnState::Authenticated && page_ == Page::Connect) {
            reset_to(Page::Home);
        } else if (state == viewmodel::ConnState::NeedsLogin && page_ != Page::Connect) {
            reset_to(Page::Connect);
        } else if (input_mode_ == InputMode::None) {
            render();
        }
    }
    if (vm_.revision() != last_revision_) {
        last_revision_ = vm_.revision();
        if (input_mode_ == InputMode::None) {
            render();
        }
    }
    const uint32_t now = lv_tick_get();
    if (now - last_poll_ms_ > 15000) {
        last_poll_ms_ = now;
        if (input_mode_ == InputMode::None) {
            refresh_current_page();
        }
    }
    if (page_ == Page::FieldTool && field_running_) {
        field_poll_tool();
    }
}

// ---------------- Field mode ----------------

std::string Ui::field_tool_body() const {
    std::ostringstream out;
    out << "status: " << field_status_ << "\n";
    if (!field_kind_.empty()) out << "tool: " << field_kind_ << "\n";
    if (!field_iface_.empty()) out << "interface: " << field_iface_ << "\n";
    if (!field_target_.empty()) out << "target: " << field_target_ << "\n";
    if (!field_pcap_path_.empty()) out << "pcap: " << field_pcap_path_ << "\n";
    if (!field_result_note_.empty()) out << "result: " << field_result_note_ << "\n";
    out << "authorization ack: " << (vm_.settings().field_authorization_ack ? "YES" : "NO") << "\n";
    if (!field_lines_.empty()) {
        out << "\n";
        for (const auto& line : field_lines_) {
            out << line << "\n";
        }
    }
    if (field_kind_ == "wifi_scan") {
        out << "\nPassive managed scan on built-in wlan0; never enters monitor mode.\n";
    } else if (field_kind_ == "ble") {
        out << "\nBLE scan via btmgmt find (8s).\n";
    } else if (field_kind_ == "nmap") {
        out << "\nnmap -oX - -T4 -Pn --top-ports 100 <target> (argv-only).\n";
    } else if (field_kind_ == "packet" || field_kind_ == "probe") {
        out << "\nMonitor mode only on USB Realtek adapter (never wlan0 uplink).\nStop restores managed mode and kills channel hop/tcpdump.\n";
    }
    return out.str();
}

void Ui::field_record_capture(const std::string& path, const std::string& category, const std::string& kind) {
    if (path.empty()) {
        return;
    }
    std::error_code ec;
    const auto bytes = std::filesystem::file_size(path, ec);
    model::CaptureFile entry;
    entry.id = std::filesystem::path(path).stem().string();
    entry.category = category;
    entry.kind = kind;
    entry.path = path;
    entry.bytes = static_cast<long long>(ec ? 0 : bytes);
    entry.created_unix = stamp_unix();
    entry.synced = false;
    platform::CaptureStore store(platform::captures_dir());
    store.append_manifest(entry, nullptr);
}

void Ui::field_push_assets() {
    const std::string task = task_id();
    if (task.empty()) {
        vm_.set_error("open a task first");
        return;
    }
    std::string err;
    const std::string body = model::build_assets_body(task, field_wifi_rows_, field_nmap_hosts_, &err);
    if (body.empty()) {
        vm_.set_error("no assets to push: " + err);
        render();
        return;
    }
    vm_.request("POST", "/api/assets", body, [this](const platform::HttpResponse& r) {
        if (!r.ok()) {
            vm_.set_error("assets push failed: " + r.body);
            return;
        }
        note_ = "assets pushed: " + model::sync_summary(r.body);
        render();
    });
    // Scope entries for up to two discovered hosts (operator confirmed this sync).
    int added = 0;
    for (const auto& host : field_nmap_hosts_) {
        if (added >= 2) break;
        if (host.addr.find('.') == std::string::npos && host.addr.find(':') == std::string::npos) continue;
        vm_.add_scope(task, host.addr.find(':') != std::string::npos ? "ip" : "ip", host.addr);
        ++added;
    }
}

void Ui::field_open_tool(const std::string& kind) {
    field_join_job();
    field_kind_ = kind;
    field_status_ = "idle";
    field_iface_.clear();
    field_target_.clear();
    field_pcap_path_.clear();
    field_lines_.clear();
    field_result_note_.clear();
    field_text_buffer_.clear();
    field_running_ = false;
    field_nmap_hosts_.clear();
    field_wifi_rows_.clear();
    push(Page::FieldTool);
    if (kind == "nmap") {
        start_edit("Target host/CIDR (e.g. 192.168.4.20)", "", false, [this](const std::string& v) {
            if (!platform::valid_nmap_target(v)) {
                vm_.set_error("invalid nmap target");
                return;
            }
            field_target_ = v;
            field_toggle_tool();
        });
    }
}

void Ui::field_refresh_captures() {
    field_capture_paths_.clear();
    field_captures_.clear();
    platform::CaptureStore store(platform::captures_dir());
    field_captures_ = store.list(nullptr);
    for (const auto& entry : field_captures_) {
        field_capture_paths_.push_back(entry.path);
    }
}

void Ui::field_open_captures() {
    field_refresh_captures();
    text_title_ = "Captures";
    text_source_ = "captures";
    text_footer_ = "Esc=back";
    push(Page::Text);
}

void Ui::field_open_sync() {
    field_refresh_captures();
    push(Page::FieldSync);
}

void Ui::field_poll_tool() {
    if (!field_running_) {
        return;
    }
    if (field_text_proc_) {
        // read_available() itself drains the pipe; calling running() first
        // would consume and discard the buffered output.
        const std::string chunk = field_text_proc_->read_available();
        if (!chunk.empty()) {
            field_text_buffer_ += chunk;
        }
    }
    if (field_kind_ == "probe") {
        auto probes = model::probe_rows_from_text(field_text_buffer_);
        field_lines_.clear();
        std::ostringstream out;
        out << "probe requests: " << probes.size();
        field_lines_.push_back(out.str());
        size_t shown = 0;
        field_trace_.clear();
        for (const auto& p : probes) {
            if (p.rssi_dbm != 0) field_trace_.push_back(p.rssi_dbm);
            if (shown++ >= 20) continue;
            std::ostringstream line;
            line << p.ssid << " " << p.src << " rssi " << p.rssi_dbm;
            field_lines_.push_back(line.str());
        }
        field_status_ = "capturing probes on " + field_iface_;
        render();
    } else if (field_kind_ == "packet") {
        model::PacketSummary summary;
        std::istringstream in(field_text_buffer_);
        std::string line;
        field_trace_.clear();
        while (std::getline(in, line)) {
            auto p = model::parse_tcpdump_80211_line(line);
            if (p.ok) {
                model::add_to_summary(summary, p);
                if (p.rssi_dbm != 0) field_trace_.push_back(p.rssi_dbm);
            }
        }
        if (field_trace_.size() > 160) {
            field_trace_.erase(field_trace_.begin(), field_trace_.end() - 160);
        }
        std::ostringstream out;
        out << "frames " << summary.total << " mgmt " << summary.mgmt << " data " << summary.data
            << " ctrl " << summary.ctrl;
        field_lines_.clear();
        field_lines_.push_back(out.str());
        std::ostringstream out2;
        out2 << "probe " << summary.probe_req << " beacon " << summary.beacon
             << " deauth " << summary.deauth << " assoc " << summary.assoc;
        field_lines_.push_back(out2.str());
        if (!field_pcap_path_.empty()) {
            std::error_code ec;
            const auto size = std::filesystem::file_size(field_pcap_path_, ec);
            field_lines_.push_back("pcap " + human_bytes(static_cast<long long>(ec ? 0 : size)));
        }
        field_status_ = "capturing on " + field_iface_;
        render();
    }
}

void Ui::field_join_job() {
    if (job_thread_.joinable()) {
        job_thread_.join();
    }
    job_.reset();
    job_done_ = false;
}

// Called from on_tick() on the LVGL thread: joins a finished worker and
// applies its result to the UI state. Safe to call every tick.
void Ui::field_apply_job_result() {
    if (!job_) {
        return;
    }
    FieldJob result;
    bool done = false;
    {
        std::lock_guard<std::mutex> lock(job_mutex_);
        done = job_done_;
        if (!done) {
            if (job_->progress >= 0) {
                field_status_ = "uploading.. " + std::to_string(job_->progress) + "%";
                note_ = field_status_;
                render();
            }
            return;
        }
        result = *job_;
    }
    field_join_job();

    if (result.kind == "wifi_scan") {
        std::string err;
        if (!result.error.empty() && result.wifi_rows.empty()) {
            field_status_ = "error: " + result.error;
            render();
            return;
        }
        field_wifi_rows_ = result.wifi_rows;
        field_lines_.clear();
        field_trace_.clear();
        for (const auto& r : result.wifi_rows) {
            field_trace_.push_back(r.rssi_dbm);
            std::ostringstream line;
            line << r.ssid << " (" << r.bssid << ") ch" << r.channel << " " << r.rssi_dbm
                 << "dBm " << r.security;
            field_lines_.push_back(line.str());
        }
        if (!result.capture_path.empty() && result.capture_path.rfind("csv export failed", 0) != 0) {
            field_result_note_ = result.capture_path;
            field_record_capture(result.capture_path, "wifi", "scan");
        } else if (!result.capture_path.empty()) {
            field_result_note_ = result.capture_path;
        }
        field_status_ = "done: " + std::to_string(result.wifi_rows.size()) + " networks";
        render();
        return;
    }
    if (result.kind == "ble") {
        if (!result.error.empty() && result.ble_rows.empty()) {
            field_status_ = "error: " + result.error;
            render();
            return;
        }
        field_lines_.clear();
        field_trace_.clear();
        for (const auto& r : result.ble_rows) {
            field_trace_.push_back(r.rssi);
            std::ostringstream line;
            line << r.mac << " " << (r.name.empty() ? "(unnamed)" : r.name) << " rssi " << r.rssi
                 << " " << r.flags;
            field_lines_.push_back(line.str());
        }
        if (!result.capture_path.empty()) {
            field_result_note_ = result.capture_path;
            field_record_capture(result.capture_path, "ble", "scan");
        }
        field_status_ = "done: " + std::to_string(result.ble_rows.size()) + " devices";
        render();
        return;
    }
    if (result.kind == "nmap") {
        if (!result.error.empty() && result.nmap_hosts.empty()) {
            field_status_ = "error: " + result.error;
            render();
            return;
        }
        field_nmap_hosts_ = result.nmap_hosts;
        field_lines_.clear();
        for (const auto& host : result.nmap_hosts) {
            std::ostringstream line;
            line << host.addr;
            for (const auto& h : host.hostnames) line << " (" << h << ")";
            line << ":";
            for (const auto& p : host.open_ports) line << " " << p.port << "/" << p.service;
            field_lines_.push_back(line.str());
        }
        if (!result.capture_path.empty()) {
            field_result_note_ = result.capture_path;
            field_record_capture(result.capture_path, "nmap", "scan");
        }
        field_status_ = "done: " + std::to_string(result.nmap_hosts.size()) + " hosts";
        render();
        return;
    }
    if (result.kind == "upload") {
        const std::string task = task_id();
        if (result.ok || result.uploaded_only) {
            platform::CaptureStore store(platform::captures_dir());
            if (field_capture_selected_ >= 0 && field_capture_selected_ < static_cast<int>(field_captures_.size())) {
                store.update_synced(field_captures_[static_cast<size_t>(field_capture_selected_)].id, true, task, nullptr);
            }
            vm_.refresh_tasks();
            vm_.refresh_pending();
        }
        if (!result.ok) {
            if (result.uploaded_only) {
                note_ = short_text(result.attachment_name, 18) + " uploaded; chat failed";
            } else {
                vm_.set_error("upload failed: " + short_text(result.error, 60));
            }
        } else {
            note_ = short_text(result.attachment_name, 20) + " uploaded; chat sent";
        }
        render();
        return;
    }
    if (result.kind == "voice") {
        note_ = result.ok ? "voice sent" : "voice failed";
        if (!result.ok) vm_.set_error(note_);
        render();
        return;
    }
}

void Ui::field_start_wifi_scan() {
    field_join_job();
    job_ = std::make_unique<FieldJob>();
    job_->kind = "wifi_scan";
    field_status_ = "scanning wlan0..";
    render();
    job_thread_ = std::thread([this] {
        std::string err;
        auto rows = platform::scan_wifi("wlan0", true, &err);
        std::string note;
        if (!err.empty() && rows.empty()) {
            note = "error: " + err;
        } else {
            platform::CaptureStore store(platform::captures_dir());
            std::string path = store.new_capture_path("wifi", "scan", "csv", &err);
            if (!path.empty() && platform::export_wifi_csv(path, rows, &err)) {
                note = path;
            } else {
                note = "csv export failed: " + err;
            }
        }
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (!job_) return;
        job_->wifi_rows = rows;
        job_->capture_path = note;
        job_->error = err;
        job_->ok = !rows.empty();
        job_done_ = true;
    });
}

void Ui::field_start_ble_scan() {
    field_join_job();
    job_ = std::make_unique<FieldJob>();
    job_->kind = "ble";
    field_status_ = "scanning BLE (8s)..";
    render();
    job_thread_ = std::thread([this] {
        std::string err;
        auto rows = platform::scan_ble(8000, &err);
        std::string note;
        if (!err.empty() && rows.empty()) {
            note = "error: " + err;
        } else {
            platform::CaptureStore store(platform::captures_dir());
            std::string path = store.new_capture_path("ble", "scan", "csv", &err);
            if (!path.empty() && platform::export_ble_csv(path, rows, &err)) {
                note = path;
            }
        }
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (!job_) return;
        job_->ble_rows = rows;
        job_->capture_path = note;
        job_->error = err;
        job_->ok = !rows.empty();
        job_done_ = true;
    });
}

void Ui::field_start_nmap_scan(const std::string& target) {
    field_join_job();
    job_ = std::make_unique<FieldJob>();
    job_->kind = "nmap";
    field_status_ = "running nmap on " + target + "..";
    render();
    job_thread_ = std::thread([this, target] {
        std::string err;
        auto hosts = platform::run_nmap(target, "top100", &err);
        std::string note;
        if (hosts.empty() && !err.empty()) {
            note = "error: " + err;
        } else {
            platform::CaptureStore store(platform::captures_dir());
            std::string path = store.new_capture_path("nmap", "scan", "csv", &err);
            if (!path.empty()) {
                platform::export_nmap_csv(path, hosts, &err);
                note = path;
            }
        }
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (!job_) return;
        job_->nmap_hosts = hosts;
        job_->capture_path = note;
        job_->error = err;
        job_->ok = !hosts.empty();
        job_done_ = true;
    });
}

void Ui::field_start_upload(const std::string& task, const std::string& path,
                            const std::string& name) {
    field_join_job();
    job_ = std::make_unique<FieldJob>();
    job_->kind = "upload";
    field_status_ = "uploading " + name + "..";
    render();
    const auto settings = vm_.settings();
    job_thread_ = std::thread([this, settings, task, path, name] {
        platform::UploadCallbacks callbacks;
        callbacks.on_progress = [this](int percent) {
            std::lock_guard<std::mutex> lock(job_mutex_);
            if (job_) job_->progress = percent;
        };
        auto result = platform::upload_capture_and_chat(settings.server_url, settings.token, task,
                                                        path, "field_capture", name, true, callbacks);
        std::lock_guard<std::mutex> lock(job_mutex_);
        if (!job_) return;
        job_->ok = result.ok;
        job_->uploaded_only = !result.ok && !result.attachment_json.empty();
        job_->attachment_name = name;
        job_->error = result.error;
        job_done_ = true;
    });
}

void Ui::field_toggle_tool() {
    if (field_running_) {
        field_stop_tool();
        render();
        return;
    }
    if (job_) {
        // A background scan/upload is already in flight; ignore the key so
        // the user cannot stack jobs. Esc leaves the screen.
        return;
    }
    vm_.clear_error();
    note_.clear();
    platform::CaptureStore store(platform::captures_dir());

    if (field_kind_ == "wifi_scan") {
        field_start_wifi_scan();
        return;
    }

    if (field_kind_ == "ble") {
        field_start_ble_scan();
        return;
    }

    if (!vm_.settings().field_authorization_ack) {
        field_status_ = "blocked: enable Field authorization ack in Settings";
        render();
        return;
    }

    if (field_kind_ == "nmap") {
        if (field_target_.empty() || !platform::valid_nmap_target(field_target_)) {
            start_edit("Target host/CIDR (e.g. 192.168.4.20)", field_target_, false, [this](const std::string& v) {
                if (!platform::valid_nmap_target(v)) {
                    vm_.set_error("invalid nmap target");
                    return;
                }
                field_target_ = v;
                field_toggle_tool();
            });
            return;
        }
        field_start_nmap_scan(field_target_);
        return;
    }

    if (field_kind_ == "packet" || field_kind_ == "probe") {
        std::string err;
        // Monitor mode is only ever attempted on the USB wireless adapter;
        // the onboard radio (wlan0) must stay managed.
        const auto interfaces = platform::usb_wireless_interfaces();
        const std::string default_iface = platform::default_route_interface();
        const std::string iface = platform::select_monitor_interface(interfaces, default_iface, &err);
        if (iface.empty()) {
            field_status_ = "error: " + (err.empty() ? "no USB monitor adapter" : err);
            render();
            return;
        }
        field_iface_ = iface;
        if (!platform::monitor_start(iface, &err)) {
            field_status_ = "error: " + err;
            render();
            return;
        }
        field_text_buffer_.clear();
        field_lines_.clear();
        field_running_ = true;
        field_status_ = "monitoring on " + iface;
        // Channel hop
        auto phy_result = platform::run_process({"iw", "phy"}, 5000, true);
        auto channels = platform::parse_iw_phy_channels(phy_result.output);
        auto plan = platform::make_hop_plan(channels);
        if (!plan.empty()) {
            field_hop_proc_ = std::make_unique<platform::ProcessHandle>();
            field_hop_proc_->start({"sh", "-c", platform::channel_hop_script(iface, plan)}, true, false);
        }
        field_text_proc_ = std::make_unique<platform::ProcessHandle>();
        field_text_proc_->start({"tcpdump", "-i", iface, "-nn", "-l", "-e", "-s", "0"}, true, true);
        if (field_kind_ == "packet") {
            field_pcap_path_ = store.new_capture_path("wifi", "packet", "pcap", &err);
            if (!field_pcap_path_.empty()) {
                field_record_capture(field_pcap_path_, "wifi", "packet");
            }
            field_proc_ = std::make_unique<platform::ProcessHandle>();
            field_proc_->start({"tcpdump", "-i", iface, "-nn", "-w", field_pcap_path_}, true, false);
        }
        render();
        return;
    }
}

void Ui::field_stop_tool() {
    if (!field_running_ && !field_proc_ && !field_text_proc_ && !field_hop_proc_) {
        return;
    }
    if (field_text_proc_) {
        if (field_kind_ == "probe") {
            field_text_buffer_ += field_text_proc_->read_available();
        }
        field_text_proc_->stop();
        field_text_proc_->wait(2000);
        field_text_proc_.reset();
    }
    if (field_proc_) {
        field_proc_->stop();
        field_proc_->wait(2000);
        field_proc_.reset();
    }
    if (field_hop_proc_) {
        field_hop_proc_->stop();
        field_hop_proc_->wait(2000);
        field_hop_proc_.reset();
    }
    if (!field_iface_.empty()) {
        std::string err;
        platform::monitor_stop(field_iface_, &err);
        if (!err.empty()) {
            field_status_ = "stop warning: " + err;
        } else {
            field_status_ = "stopped; " + field_iface_ + " restored to managed mode";
        }
    }
    if (field_running_ && field_kind_ == "probe") {
        platform::CaptureStore store(platform::captures_dir());
        auto probes = model::probe_rows_from_text(field_text_buffer_);
        std::string err;
        std::string path = store.new_capture_path("wifi", "probes", "csv", &err);
        if (!path.empty()) {
            store.write_csv(path, {"ssid", "src", "rssi_dbm"},
                            [&probes] {
                                std::vector<std::vector<std::string>> rows;
                                for (const auto& p : probes) {
                                    rows.push_back({p.ssid, p.src, std::to_string(p.rssi_dbm)});
                                }
                                return rows;
                            }(),
                            &err);
            field_result_note_ = path;
            field_record_capture(path, "wifi", "probes");
        }
    }
    field_running_ = false;
}

void Ui::field_upload_selected() {
    if (field_capture_paths_.empty() || field_capture_selected_ < 0 ||
        field_capture_selected_ >= static_cast<int>(field_capture_paths_.size())) {
        vm_.set_error("no capture selected");
        return;
    }
    if (job_) {
        return;  // an upload is already running
    }
    const std::string task = task_id();
    if (task.empty()) {
        vm_.set_error("open a task first");
        return;
    }
    const std::string path = field_capture_paths_[static_cast<size_t>(field_capture_selected_)];
    const std::string name = std::filesystem::path(path).filename().string();
    field_start_upload(task, path, name);
}

void Ui::goto_view(const std::string& name) {
    field_join_job();
    suppress_network_ = true;
    vm_.load_demo();
    last_state_ = vm_.state();
    last_revision_ = vm_.revision();
    back_stack_.clear();
    input_mode_ = InputMode::None;
    selected_ = 0;
    scroll_top_ = 0;
    note_.clear();
    finding_severity_ = 0;
    finding_status_ = 0;
    finding_verification_ = 0;
    finding_query_.clear();
    traffic_host_.clear();
    traffic_method_.clear();
    traffic_query_.clear();

    auto select_profile_default = [this] {
        new_profile_selected_.assign(vm_.profiles().size(), false);
        if (!new_profile_selected_.empty()) new_profile_selected_[0] = true;
    };

    if (name == "theme_demo" || name == "theme-demo") {
        page_ = Page::Home;
    } else if (name == "connect") {
        page_ = Page::Connect;
    } else if (name == "dashboard" || name == "home") {
        page_ = Page::Home;
    } else if (name == "tasks") {
        page_ = Page::Tasks;
    } else if (name == "task-detail") {
        task_tab_ = 0;
        page_ = Page::TaskDetail;
    } else if (name == "task-tools") {
        task_tab_ = 1;
        page_ = Page::TaskDetail;
    } else if (name == "new-task") {
        select_profile_default();
        new_goal_ = "Inspect the scoped target and report observed facts";
        new_desc_ = "Created from ARTEX Pocket";
        page_ = Page::NewTaskConfirm;
    } else if (name == "activity") {
        page_ = Page::Activity;
    } else if (name == "approvals") {
        approval_tab_ = 0;
        page_ = Page::Approvals;
    } else if (name == "approval-detail") {
        pending_id_ = vm_.pending().empty() ? "41" : vm_.pending().front().id;
        allow_egress_ = false;
        page_ = Page::ApprovalDetail;
    } else if (name == "findings") {
        page_ = Page::Findings;
    } else if (name == "finding-detail") {
        finding_id_ = vm_.finding_detail() ? vm_.finding_detail()->id : "12";
        page_ = Page::FindingDetail;
    } else if (name == "traffic") {
        page_ = Page::Traffic;
    } else if (name == "traffic-detail") {
        page_ = Page::TrafficDetail;
    } else if (name == "chat") {
        page_ = Page::Chat;
    } else if (name == "report") {
        page_ = Page::Report;
    } else if (name == "llm") {
        page_ = Page::Llm;
    } else if (name == "system") {
        page_ = Page::System;
    } else if (name == "settings") {
        page_ = Page::Settings;
    } else if (name == "field" || name == "field-menu") {
        page_ = Page::Field;
    } else if (name == "field-wifi-scan") {
        field_kind_ = "wifi_scan";
        field_status_ = "idle";
        field_lines_ = {"LabNet (aa:bb:cc:dd:ee:01) ch6 -48dBm WPA2", "GuestNet (aa:bb:cc:dd:ee:02) ch11 -61dBm WPA2/WPS"};
        page_ = Page::FieldTool;
    } else if (name == "field-monitor" || name == "field-packet") {
        field_kind_ = "packet";
        field_iface_ = "wlan1";
        field_status_ = "monitoring on wlan1";
        field_pcap_path_ = "/home/forest/.local/share/artex-pocket/captures/wifi/packet-20261223.pcap";
        field_lines_ = {"frames 1842 mgmt 612 data 1100 ctrl 130", "probe 41 beacon 88 deauth 2 assoc 17", "pcap 3.4 MiB"};
        field_trace_.clear();
        for (int i = 0; i < 96; ++i) {
            const int wave = -78 + ((i * 13) % 40) - ((i % 7) * 2);
            field_trace_.push_back(wave);
        }
        page_ = Page::FieldTool;
    } else if (name == "field-probe") {
        field_kind_ = "probe";
        field_iface_ = "wlan1";
        field_status_ = "capturing probes on wlan1";
        field_lines_ = {"probe requests: 12", "CorpWiFi aa:bb:cc:dd:ee:10 rssi -55", "LabNet aa:bb:cc:dd:ee:11 rssi -67"};
        page_ = Page::FieldTool;
    } else if (name == "field-ble") {
        field_kind_ = "ble";
        field_status_ = "done: 2 devices";
        field_lines_ = {"C1:02:3D:44:55:66 HR-Strap rssi -58 public", "D4:22:9A:11:22:33 (unnamed) rssi -77 random"};
        page_ = Page::FieldTool;
    } else if (name == "field-nmap") {
        field_kind_ = "nmap";
        field_target_ = "192.168.4.20";
        field_status_ = "done: 2 hosts";
        field_lines_ = {"192.168.4.20: 80/http 443/https 22/ssh", "192.168.4.21: 53/domain"};
        page_ = Page::FieldTool;
    } else if (name == "field-sync") {
        field_kind_ = "sync";
        field_capture_paths_ = {
            "/home/forest/.local/share/artex-pocket/captures/wifi/packet-20261223.pcap",
            "/home/forest/.local/share/artex-pocket/captures/nmap/scan-20261223.xml",
        };
        field_captures_ = {
            {"packet-20261223", "wifi", "packet", field_capture_paths_[0], 3565158, 1700000000, "", false},
            {"scan-20261223", "nmap", "scan", field_capture_paths_[1], 4096, 1700000001, "", true},
        };
        field_capture_selected_ = 0;
        page_ = Page::FieldSync;
    } else {
        page_ = Page::Home;
    }
    build_rows(rows_);
    render();
    suppress_network_ = false;
}

} // namespace view
