// SPDX-License-Identifier: AGPL-3.0-only
#include "theme.h"

#include <cstdlib>

extern "C" {
extern const lv_font_t artex_icons_16;
extern const lv_font_t artex_icons_20;
extern const lv_font_t artex_mono_10;
extern const lv_font_t artex_mono_12;
}

namespace view::theme {
namespace {

Palette g_palette{
    0x070B10, 0x0E141B, 0x141C25, 0x1B2631, 0x243240, 0x33475A, 0xE8F1F5, 0x8CA0AE, 0x5D7180,
    0x3FE0D0, 0x5EE6A8, 0xFFC857, 0xFF6B6B, 0xB69CFF, 0xFF9F5A,
};

std::string g_lang = "en";
bool g_inited = false;

bool cjk() { return g_lang == "ja" || g_lang == "zh"; }

}  // namespace

const Palette& palette() { return g_palette; }

void init() {
    g_inited = true;
    if (const char* lang = std::getenv("ARTEX_POCKET_LANG")) {
        if (lang[0] != '\0') g_lang = lang;
    }
}

void set_language(const std::string& lang) { g_lang = lang; }

bool animations_enabled() {
    const char* env = std::getenv("ARTEX_POCKET_NO_ANIM");
    return !(env && env[0] != '\0' && env[0] != '0');
}

const std::string& language() { return g_lang; }

const lv_font_t* font_caption() { return cjk() ? &lv_font_source_han_sans_sc_14_cjk : &lv_font_montserrat_10; }
const lv_font_t* font_body() { return cjk() ? &lv_font_source_han_sans_sc_14_cjk : &lv_font_montserrat_10; }
const lv_font_t* font_heading() { return cjk() ? &lv_font_source_han_sans_sc_14_cjk : &lv_font_montserrat_12; }
const lv_font_t* font_title() { return cjk() ? &lv_font_source_han_sans_sc_16_cjk : &lv_font_montserrat_14; }
const lv_font_t* font_mono() { return &artex_mono_12; }
const lv_font_t* font_mono_small() { return &artex_mono_10; }
const lv_font_t* font_icon16() { return &artex_icons_16; }
const lv_font_t* font_icon20() { return &artex_icons_20; }

uint32_t hex(Tone tone) {
    switch (tone) {
        case Tone::Success: return g_palette.green;
        case Tone::Warning: return g_palette.amber;
        case Tone::Error: return g_palette.red;
        case Tone::Violet: return g_palette.violet;
        case Tone::Orange: return g_palette.orange;
        case Tone::Muted: return g_palette.muted;
        case Tone::Primary:
        default: return g_palette.cyan;
    }
}

lv_color_t color(Tone tone) { return lv_color_hex(hex(tone)); }

}  // namespace view::theme
