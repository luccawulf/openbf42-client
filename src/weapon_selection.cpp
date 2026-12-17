// SPDX-License-Identifier: GPL-3.0-or-later
#include "weapon_selection.hpp"
#include "binary.hpp"
#include <algorithm>
namespace bf {
void WeaponSelection::setCount(int value) {
    demand(value>=0&&value<=10,"Weapon menu exceeds original ten icon bindings");
    count=value;items.clear();
}
void WeaponSelection::selectItem(int index) {
    if(!items.empty()){const auto at=std::find(items.begin(),items.end(),index);if(at==items.end())return;index=int(at-items.begin())+1;}
    current=index;
    if(!visible){selected=index;visible=true;directSelection=true;elapsed=0;timeout=1.5f;}
    else {visible=false;directSelection=false;}
}
void WeaponSelection::stopSelecting(){if(visible)visible=directSelection=false;}
void WeaponSelection::update(float seconds) {
    if(!visible)return;
    // BfVariableTimeoutActionNode2::onUpdate0x607f10 (fadds, >=), followed
    // by the unchanged menu's hide-and-reset-highlight SplitAction.
    elapsed+=seconds;
    if(elapsed>=timeout){elapsed=0;visible=false;selected=current;}
}
WeaponSelectionInput WeaponSelection::process(WeaponSelectionInput input) {
    // Setup checks NextItem before PrevItem; simultaneous triggers perform both.
    auto browse=[&](bool next) {
        if(!enabled)return;
        if(!visible){visible=true;directSelection=false;elapsed=0;timeout=3;}
        elapsed=0;
        selected=next?(selected+1<count+1?selected+1:1):(selected-1>0?selected-1:count);
    };
    if(input.next)browse(true);
    if(input.previous)browse(false);
    // Setup0x5d3a08..3b60: either fire channel confirms a browsing menu and is
    // consumed. Only1..6 map to selection bits; unsupported slots are not skipped.
    if((input.fire||input.alternate)&&visible&&!directSelection) {
        input.fire=input.alternate=false;
        if(selected==current)stopSelecting();
        else{
            const int item=selected>=1&&size_t(selected)<=items.size()?items[size_t(selected-1)]:selected;
            if(item>=1&&item<=6)input.number=input.number?std::min(input.number,item):item;
        }
    }
    return input;
}
}
