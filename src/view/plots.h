// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"

#include <string>
#include <utility>
#include <vector>

namespace view::plots {

// Time waterfall. Each sample is one column, newest on the right.
// rssi_dbm values are typically -100..-20. Empty draws a labelled idle grid.
void waterfall(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<int>& rssi_dbm,
               const std::string& caption);

// Horizontal bars. values are relative; the longest bar fills the track.
void bars(lv_obj_t* parent, int x, int y, int w, int h,
          const std::vector<std::pair<std::string, int>>& series, uint32_t fill_hex);

// Vertical RSSI spectrum. One column per sample, height from rssi.
void spectrum(lv_obj_t* parent, int x, int y, int w, int h, const std::vector<int>& rssi_dbm,
              const std::string& caption);

}  // namespace view::plots
