// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"

#include <string>

namespace view::chrome {

void paint_screen(lv_obj_t* root);
void paint_bar(lv_obj_t* icon, lv_obj_t* title, lv_obj_t* status, const std::string& glyph,
               const std::string& title_text, const std::string& pill, uint32_t pill_hex);
void paint_hints(lv_obj_t* footer, const std::string& hints);

lv_obj_t* card_row(lv_obj_t* parent, int x, int y, int w, int h, bool selected, uint32_t accent,
                   const std::string& glyph, const std::string& label, const std::string& trail);
lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, bool selected, const std::string& glyph,
               const std::string& title, const std::string& sub);
lv_obj_t* metric(lv_obj_t* parent, int x, int y, int w, const std::string& label, const std::string& value,
                 uint32_t value_hex);
void sheet(lv_obj_t* parent, int y, int h, uint32_t border_hex, const std::string& title,
           const std::string& body, const std::string& hints);

}  // namespace view::chrome
