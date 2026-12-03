// SPDX-License-Identifier: GPL-3.0-or-later
// A few original visuals advance once per drawn frame. This is how much of a 1/60
// second frame the current one stands for, so they keep their speed at 30 or 120
// frames a second. It stays 1, the original values, unless the app sets it.
// Main thread only.
#pragma once
#include <algorithm>
#include <cmath>

namespace bf {
inline float& displayFrameShare(){static float share=1;return share;}
inline void setDisplayFrame(double seconds){displayFrameShare()=float(std::clamp(seconds*60,.1,4.));}
// Moves a part of the way to a target.
inline float frameBlend(float part){const float share=displayFrameShare();return share==1?part:1-std::pow(1-part,share);}
// A fixed amount each frame.
inline float frameStep(float step){const float share=displayFrameShare();return share==1?step:step*share;}
}
