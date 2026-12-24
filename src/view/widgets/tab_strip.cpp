// SPDX-License-Identifier: AGPL-3.0-only
#include "tab_strip.h"

#include "theme.h"

#include <algorithm>

namespace view::widgets {

void tab_strip(lv_obj_t* parent, int x, int y, int w, const std::vector<std::string>& labels, int active) {
    const int count = static_cast<int>(labels.size());
    if (count <= 0 || w <= 0) {
        return;
    }
    const int chip_w = w / count;
    const int active_idx = std::clamp(active, 0, count - 1);

    lv_obj_t* row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_pos(row, x, y);
    lv_obj_set_size(row, w, 28);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(row, 0, 0);

    for (int i = 0; i < count; ++i) {
        const bool is_active = (i == active_idx);
        lv_obj_t* chip = lv_label_create(row);
        lv_obj_set_style_text_font(chip, theme::font_body(), 0);
        lv_obj_set_style_text_color(chip,
                                    is_active ? lv_color_hex(theme::palette().cyan)
                                              : lv_color_hex(theme::palette().muted),
                                    0);
        lv_obj_set_width(chip, chip_w);
        lv_obj_set_style_text_align(chip, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(chip, labels[static_cast<size_t>(i)].c_str());
        if (is_active) {
            lv_obj_t* underline = lv_obj_create(chip);
            lv_obj_remove_style_all(underline);
            lv_obj_set_size(underline, LV_SIZE_CONTENT, 2);
            lv_obj_set_style_bg_color(underline, lv_color_hex(theme::palette().cyan), 0);
            lv_obj_align(underline, LV_ALIGN_BOTTOM_MID, 0, 0);
        }
    }
}

}  // namespace view::widgets