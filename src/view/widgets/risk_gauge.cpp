// SPDX-License-Identifier: AGPL-3.0-only
#include "risk_gauge.h"

#include "theme.h"

#include <algorithm>

namespace view::widgets {

void risk_gauge(lv_obj_t* parent, int x, int y, int size, int score, const std::string& level, uint32_t hex) {
    const int clamped = std::clamp(score, 0, 100);

    lv_obj_t* arc = lv_arc_create(parent);
    lv_obj_remove_style_all(arc);
    lv_obj_set_pos(arc, x, y);
    lv_obj_set_size(arc, size, size);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_SCROLLABLE);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, clamped);
    lv_obj_set_style_arc_color(arc, lv_color_hex(theme::palette().border), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(hex), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 4, LV_PART_INDICATOR);

    // Labels are children of the arc so LV_ALIGN_CENTER centres them inside
    // the gauge, not on the whole screen.
    lv_obj_t* score_label = lv_label_create(arc);
    lv_obj_set_style_text_font(score_label, theme::font_title(), 0);
    lv_obj_set_style_text_color(score_label, lv_color_hex(hex), 0);
    lv_label_set_text_fmt(score_label, "%d", clamped);
    lv_obj_set_width(score_label, size);
    lv_obj_set_style_text_align(score_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(score_label, LV_ALIGN_CENTER, 0, -7);

    lv_obj_t* level_label = lv_label_create(arc);
    lv_obj_set_style_text_font(level_label, theme::font_caption(), 0);
    lv_obj_set_style_text_color(level_label, lv_color_hex(theme::palette().muted), 0);
    lv_label_set_text(level_label, level.c_str());
    lv_obj_align(level_label, LV_ALIGN_CENTER, 0, 9);
}

}  // namespace view::widgets