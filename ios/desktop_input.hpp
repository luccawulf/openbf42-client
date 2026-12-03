// SPDX-License-Identifier: GPL-3.0-or-later
// Collects keyboard and mouse events and hands them over once per frame.
// Plain C++ so it can be tested on any machine; desktop_input_reader.mm feeds it.
#pragma once
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace bf::ios {
// USB HID keyboard usage (the value of GCKeyCode) to the Mac virtual key code
// used by frontMacKey. Both describe physical positions, not letters.
inline std::optional<unsigned short> macKeyFromHid(long usage){
    static const std::map<long,unsigned short> keys={
        // A to Z
        {0x04,0},{0x05,11},{0x06,8},{0x07,2},{0x08,14},{0x09,3},{0x0A,5},{0x0B,4},{0x0C,34},{0x0D,38},{0x0E,40},{0x0F,37},{0x10,46},
        {0x11,45},{0x12,31},{0x13,35},{0x14,12},{0x15,15},{0x16,1},{0x17,17},{0x18,32},{0x19,9},{0x1A,13},{0x1B,7},{0x1C,16},{0x1D,6},
        // 1 to 0
        {0x1E,18},{0x1F,19},{0x20,20},{0x21,21},{0x22,23},{0x23,22},{0x24,26},{0x25,28},{0x26,25},{0x27,29},
        // Enter, Escape, Backspace, Tab, Space, punctuation, Caps Lock
        {0x28,36},{0x29,53},{0x2A,51},{0x2B,48},{0x2C,49},{0x2D,27},{0x2E,24},{0x2F,33},{0x30,30},{0x31,42},{0x32,42},
        {0x33,41},{0x34,39},{0x35,50},{0x36,43},{0x37,47},{0x38,44},{0x39,57},
        // F1 to F12
        {0x3A,122},{0x3B,120},{0x3C,99},{0x3D,118},{0x3E,96},{0x3F,97},{0x40,98},{0x41,100},{0x42,101},{0x43,109},{0x44,103},{0x45,111},
        // Insert, Home, Page Up, Delete, End, Page Down, arrows
        {0x49,114},{0x4A,115},{0x4B,116},{0x4C,117},{0x4D,119},{0x4E,121},{0x4F,124},{0x50,123},{0x51,125},{0x52,126},
        // Numeric keypad
        {0x54,75},{0x55,67},{0x56,78},{0x57,69},{0x58,76},{0x59,83},{0x5A,84},{0x5B,85},{0x5C,86},{0x5D,87},
        {0x5E,88},{0x5F,89},{0x60,91},{0x61,92},{0x62,82},{0x63,65},
        // Left then right Ctrl, Shift, Alt
        {0xE0,59},{0xE1,56},{0xE2,58},{0xE4,62},{0xE5,60},{0xE6,61}
    };
    const auto found=keys.find(usage);
    return found==keys.end()?std::nullopt:std::optional<unsigned short>(found->second);
}

struct DesktopFrame {
    std::set<unsigned short> held;       // Mac key codes down now
    std::vector<unsigned short> pressed; // went down since the last frame
    float mouseX=0,mouseY=0;             // movement since the last frame, down is positive
    int wheel=0;                         // whole notches, up is positive
    bool left=false,right=false;         // down now
    bool leftPressed=false;              // went down since the last frame
    unsigned moves=0;                    // raw movement reports since the last frame
};

class DesktopInput {
    DesktopFrame frame_;
    float wheelRemainder_=0;
public:
    void key(long usage,bool down){
        const auto code=macKeyFromHid(usage);if(!code)return;
        if(!down)frame_.held.erase(*code);
        else if(frame_.held.insert(*code).second)frame_.pressed.push_back(*code);
    }
    void mouseMoved(float dx,float dyUp){frame_.mouseX+=dx;frame_.mouseY-=dyUp;++frame_.moves;}
    void mouseButton(int index,bool down){
        if(index==0){frame_.left=down;frame_.leftPressed|=down;}
        else if(index==1)frame_.right=down;
    }
    void scrolled(float amountUp){wheelRemainder_+=amountUp;}
    // GCMouse reports vertical movement on the first axis, negative when the wheel moves up.
    void scrollAxes(float vertical,float horizontal){(void)horizontal;scrolled(-vertical);}
    // Focus lost or a device went away: nothing may stay held.
    void clear(){frame_={};wheelRemainder_=0;}
    DesktopFrame take(){
        const float whole=std::trunc(wheelRemainder_);
        frame_.wheel=int(whole);wheelRemainder_-=whole;
        DesktopFrame result=frame_;
        frame_.pressed.clear();frame_.mouseX=frame_.mouseY=0;frame_.leftPressed=false;frame_.moves=0;
        return result;
    }
};
}
