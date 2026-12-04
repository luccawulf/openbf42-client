// SPDX-License-Identifier: GPL-3.0-or-later
// One setting on OpenBF42's More page behind the original Video page (more_video_page.hpp).
#pragma once
#include <string>
#include <vector>

namespace bf {
// Two choices draw a box (ticked: the second); more, or slider, draw a slider showing the chosen one's name.
// binding is the number the page writes when the player changes it.
struct MoreVideoRow {
    std::string binding,label;
    std::vector<std::string> choices;
    int value=0;
    bool enabled=true;  // greyed out and fixed when false
    bool nextMap=false; // takes effect from the next map (marked with a star)
    bool slider=false;  // a slider even with two choices
};
}
