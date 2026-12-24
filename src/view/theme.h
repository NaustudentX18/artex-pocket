// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"

#include <string>

namespace view::theme {

enum class Tone { Primary, Success, Warning, Error, Violet, Orange, Muted };

struct Palette {
    uint32_t bg, surface, card, raised, border, border_strong, text, muted, dim;
    uint32_t cyan, green, amber, red, violet, orange;
};

const Palette& palette();
void init();
void set_language(const std::string& lang);
bool animations_enabled();
const std::string& language();

const lv_font_t* font_caption();
const lv_font_t* font_body();
const lv_font_t* font_heading();
const lv_font_t* font_title();
const lv_font_t* font_mono();
const lv_font_t* font_mono_small();
const lv_font_t* font_icon16();
const lv_font_t* font_icon20();

lv_color_t color(Tone tone);
uint32_t hex(Tone tone);

}  // namespace view::theme
