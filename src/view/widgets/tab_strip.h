// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"

#include <vector>
#include <string>

namespace view::widgets {

void tab_strip(lv_obj_t* parent, int x, int y, int w, const std::vector<std::string>& labels, int active);

}  // namespace view::widgets