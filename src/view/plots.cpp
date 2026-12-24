// SPDX-License-Identifier: AGPL-3.0-only
#include "plots.h"

#include "theme.h"

#include <algorithm>
#include <cstring>

namespace view::plots {
namespace {

constexpr int kBufBytes = 96 * 1024;
uint8_t g_buf[kBufBytes];

lv_color_t heat(int rssi) {
    const int clamped = std::clamp(rssi, -96, -28);
    const float t = (clamped + 96) / 68.0f;
    const uint8_t r = static_cast<uint8_t>(12 + t * 40);
    const uint8_t g = static_cast<uint8_t>(28 + t * 190);
    const uint8_t b = static_cast<uint8_t>(48 + (1.0f - t) * 40 + t * 160);
    return lv_color_make(r, g, b);
}

lv_obj_t* canvas(lv_obj_t* parent, int x, int y, int w, int h) {
    const uint32_t stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_RGB565);
    const uint32_t need = stride * static_cast<uint32_t>(h);
    lv_obj_t* obj = lv_canvas_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    if (need > sizeof(g_buf)) {
        return obj;
    }
    std::memset(g_buf, 0, need);
    lv_canvas_set_buffer(obj, g_buf, w, h, LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(obj, lv_color_hex(theme::palette().bg), LV_OPA_COVER);
    return obj;
}

void caption(lv_obj_t* parent, int x, int y, int w, const std::string& text) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, theme::font_caption(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(theme::palette().muted), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, w);
    lv_obj_set_pos(label, x, y);
    lv_label_set_text(label, text.c_str());
}

}  // namespace

void waterfall(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<int>& rssi_dbm,
               const std::string& cap) {
    lv_obj_t* cv = canvas(parent, x, y, w, h);
    const int plot_h = std::max(8, h - 12);
    const int n = static_cast<int>(rssi_dbm.size());
    const int buckets = n <= 0 ? 1 : std::min(n, w);
    const int col_w = std::max(1, w / buckets);
    for (int i = 0; i < buckets; ++i) {
        int rssi = -96;
        if (n > 0) {
            const int src = n <= buckets ? i : (i * (n - 1)) / std::max(1, buckets - 1);
            rssi = rssi_dbm[static_cast<size_t>(std::min(src, n - 1))];
        }
        const int x0 = i * col_w;
        const int x1 = (i == buckets - 1) ? w : x0 + col_w;
        const int strength = std::clamp((rssi + 96) * plot_h / 68, 1, plot_h);
        const lv_color_t color = n == 0 ? lv_color_hex(theme::palette().border) : heat(rssi);
        for (int col = x0; col < x1; ++col) {
            for (int row = plot_h - strength; row < plot_h; ++row) {
                const int fade = plot_h - row;
                lv_opa_t opa = static_cast<lv_opa_t>(std::clamp(40 + fade * 4, 40, 255));
                if (n == 0) opa = LV_OPA_20;
                lv_canvas_set_px(cv, col, row, color, opa);
            }
        }
    }
    caption(parent, x, y + plot_h, w, cap.empty() ? "waterfall" : cap);
}

void spectrum(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<int>& rssi_dbm,
              const std::string& cap) {
    waterfall(parent, x, y, w, h, rssi_dbm, cap);
}

void bars(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<std::pair<std::string, int>>& series,
          uint32_t fill_hex) {
    if (series.empty()) return;
    int max_v = 1;
    for (const auto& item : series) max_v = std::max(max_v, item.second);
    const int row_h = std::max(8, h / static_cast<int>(series.size()));
    const auto& p = theme::palette();
    for (size_t i = 0; i < series.size(); ++i) {
        const int row_y = y + static_cast<int>(i) * row_h;
        lv_obj_t* name = lv_label_create(parent);
        lv_obj_set_style_text_font(name, theme::font_caption(), 0);
        lv_obj_set_style_text_color(name, lv_color_hex(p.muted), 0);
        lv_label_set_text(name, series[i].first.c_str());
        lv_obj_set_pos(name, x, row_y);
        lv_obj_set_width(name, 42);

        const int track = std::max(20, w - 78);
        const int fill = std::max(2, track * series[i].second / max_v);
        lv_obj_t* bar = lv_obj_create(parent);
        lv_obj_remove_style_all(bar);
        lv_obj_set_pos(bar, x + 44, row_y + 1);
        lv_obj_set_size(bar, fill, std::max(6, row_h - 3));
        lv_obj_set_style_bg_color(bar, lv_color_hex(fill_hex), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* val = lv_label_create(parent);
        lv_obj_set_style_text_font(val, theme::font_caption(), 0);
        lv_obj_set_style_text_color(val, lv_color_hex(p.text), 0);
        lv_label_set_text(val, std::to_string(series[i].second).c_str());
        lv_obj_set_pos(val, x + w - 28, row_y);
        lv_obj_set_width(val, 28);
    }
}

}  // namespace view::plots
