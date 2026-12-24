// SPDX-License-Identifier: AGPL-3.0-only
#include "chrome.h"

#include "theme.h"

namespace view::chrome {
namespace {

lv_obj_t* label(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t hex,
                int x, int y, int w) {
    lv_obj_t* obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(hex), 0);
    lv_label_set_text(obj, text.c_str());
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_obj_set_width(obj, w);
    lv_obj_set_pos(obj, x, y);
    return obj;
}

}  // namespace

void paint_screen(lv_obj_t* root) {
    const auto& p = theme::palette();
    lv_obj_set_style_bg_color(root, lv_color_hex(p.bg), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
}

void paint_bar(lv_obj_t* icon, lv_obj_t* title, lv_obj_t* status, const std::string& glyph,
               const std::string& title_text, const std::string& pill, uint32_t pill_hex) {
    const auto& p = theme::palette();
    if (icon) {
        lv_obj_set_style_text_font(icon, theme::font_icon16(), 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(p.cyan), 0);
        lv_label_set_text(icon, glyph.c_str());
        lv_obj_set_pos(icon, 4, 3);
    }
    if (title) {
        lv_obj_set_style_text_font(title, theme::font_heading(), 0);
        lv_obj_set_style_text_color(title, lv_color_hex(p.text), 0);
        lv_label_set_text(title, title_text.c_str());
        lv_obj_set_pos(title, 24, 5);
        lv_obj_set_width(title, 188);
    }
    if (status) {
        lv_obj_set_style_text_font(status, theme::font_caption(), 0);
        lv_obj_set_style_text_color(status, lv_color_hex(pill_hex), 0);
        lv_label_set_text(status, pill.c_str());
        lv_obj_set_pos(status, 214, 6);
        lv_obj_set_width(status, 100);
        lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_RIGHT, 0);
    }
}

void paint_hints(lv_obj_t* footer, const std::string& hints) {
    const auto& p = theme::palette();
    lv_obj_set_style_text_font(footer, theme::font_caption(), 0);
    lv_obj_set_style_text_color(footer, lv_color_hex(p.muted), 0);
    lv_label_set_text(footer, hints.c_str());
    lv_obj_set_pos(footer, 6, 154);
    lv_obj_set_width(footer, 308);
}

lv_obj_t* card_row(lv_obj_t* parent, int x, int y, int w, int h, bool selected, uint32_t accent,
                   const std::string& glyph, const std::string& text, const std::string& trail) {
    const auto& p = theme::palette();
    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, w, h);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(row, lv_color_hex(selected ? p.raised : p.card), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 4, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(selected ? p.cyan : p.border), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_FULL, 0);
    if (selected) {
        lv_obj_t* bar = lv_obj_create(row);
        lv_obj_remove_style_all(bar);
        lv_obj_set_pos(bar, 0, 0);
        lv_obj_set_size(bar, 2, h);
        lv_obj_set_style_bg_color(bar, lv_color_hex(accent ? accent : p.cyan), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    }
    if (!glyph.empty()) {
        label(row, glyph, theme::font_icon16(), selected ? p.cyan : p.muted, 6, 4, 18);
    }
    const int text_x = glyph.empty() ? 6 : 26;
    label(row, text, theme::font_body(), selected ? p.text : p.text, text_x, 5, w - text_x - (trail.empty() ? 8 : 52));
    if (!trail.empty()) {
        lv_obj_t* t = label(row, trail, theme::font_caption(), accent ? accent : p.muted, w - 50, 6, 44);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_RIGHT, 0);
    }
    return row;
}

lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, bool selected, const std::string& glyph,
               const std::string& title, const std::string& sub) {
    const auto& p = theme::palette();
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, h);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(box, lv_color_hex(selected ? p.raised : p.card), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 6, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(selected ? p.cyan : p.border), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    label(box, glyph, theme::font_icon16(), selected ? p.cyan : p.muted, 6, 6, 18);
    label(box, title, theme::font_body(), p.text, 26, 4, w - 32);
    if (!sub.empty()) {
        label(box, sub, theme::font_caption(), p.muted, 26, 18, w - 32);
    }
    return box;
}

lv_obj_t* metric(lv_obj_t* parent, int x, int y, int w, const std::string& name, const std::string& value,
                 uint32_t value_hex) {
    const auto& p = theme::palette();
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, w, 28);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(box, lv_color_hex(p.surface), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 4, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(p.border), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    label(box, name, theme::font_caption(), p.dim, 4, 1, w - 8);
    label(box, value, theme::font_heading(), value_hex, 4, 12, w - 8);
    return box;
}

void sheet(lv_obj_t* parent, int y, int h, uint32_t border_hex, const std::string& title,
           const std::string& body, const std::string& hints) {
    const auto& p = theme::palette();
    lv_obj_t* dim = lv_obj_create(parent);
    lv_obj_remove_style_all(dim);
    lv_obj_set_pos(dim, 0, 0);
    lv_obj_set_size(dim, 320, 170);
    lv_obj_set_style_bg_color(dim, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_50, 0);
    lv_obj_clear_flag(dim, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 8, y);
    lv_obj_set_size(box, 304, h);
    lv_obj_set_style_bg_color(box, lv_color_hex(p.surface), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 6, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(border_hex), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    label(box, title, theme::font_heading(), border_hex, 8, 4, 288);
    lv_obj_t* msg = label(box, body, theme::font_body(), p.text, 8, 22, 288);
    lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(msg, h - 40);
    label(box, hints, theme::font_caption(), p.muted, 8, h - 16, 288);
}

}  // namespace view::chrome
