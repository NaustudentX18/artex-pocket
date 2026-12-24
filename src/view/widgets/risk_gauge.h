// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "lvgl.h"

#include <string>

namespace view::widgets {

void risk_gauge(lv_obj_t* parent, int x, int y, int size, int score, const std::string& level, uint32_t hex);

}  // namespace view::widgets