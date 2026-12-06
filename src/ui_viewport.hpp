// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include <algorithm>
#include <cmath>

namespace bf {
// Native widescreen presentation adapter. Keep the retail canvas proportions
// and use the same inverse for input; this is an explicit modern-display fix,
// not a claim that the original renderer letterboxed its menu.
struct UiViewport {
    float width,height,scale;
    V2 origin;
    float edgeInset=0; // the screen's unsafe edge (a notch, rounded corners), in pixels: the HUD's sides stop short of it (0.18.0)
    UiViewport(float w,float h,float canvasWidth=800,float canvasHeight=600):width(w),height(h) {
        demand(std::isfinite(w)&&std::isfinite(h)&&std::isfinite(canvasWidth)&&std::isfinite(canvasHeight)&&
               w>0&&h>0&&canvasWidth>0&&canvasHeight>0,"Invalid UI viewport");
        scale=std::min(w/canvasWidth,h/canvasHeight);
        origin={.5f*(w-canvasWidth*scale),.5f*(h-canvasHeight*scale)};
    }
    float rightGutter() const {return std::max(0.f,origin.x-edgeInset)/scale;}
    V2 project(V2 point) const {return origin+point*scale;}
    V2 unproject(V2 point) const {return (point-origin)/scale;}
    bool inViewport(V2 point) const {auto p=project(point);return p.x>=0&&p.x<width&&p.y>=0&&p.y<height;}
};
}
