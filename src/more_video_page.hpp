// SPDX-License-Identifier: GPL-3.0-or-later
// OpenBF42's More page behind the original Video page (0.12.0): the iPad's own graphics settings,
// which that page has no rows for, so they can be changed in game. The Video page gets a MORE
// button beside SAVE; the More page keeps the Video page's frame and right-hand panel, shows the
// settings there the way the Video page draws its boxes and sliders, and has BACK in MORE's place.
// Everything is laid out from the Video page's own Shadows box, Graphics quality slider and SAVE
// button, so a mod's page without them is left as it is.
#pragma once
#include <cmath>
#include "more_video_rows.hpp"
#include "retail_front_menu.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <vector>

namespace bf {
inline constexpr const char* moreVideoAction="OpenBF42/Video/More";
inline constexpr const char* moreVideoBackAction="OpenBF42/Video/Back";

namespace moreVideo {
inline bool at(const std::array<float,4>& r,float x,float y){return x>=r[0]&&y>=r[1]&&x<r[0]+r[2]&&y<r[1]+r[3];}
inline const SpawnMenuButton* button(const RetailFrontFrame& f,const std::string& action){
    for(const auto& b:f.buttons)if(b.action==action)return &b;
    return nullptr;
}
inline const RetailFrontWidget* slider(const RetailFrontFrame& f,const std::string& binding){
    for(const auto& w:f.widgets)if(w.binding==binding&&w.kind==RetailFrontWidget::Kind::Slider)return &w;
    return nullptr;
}
inline const SpawnMenuDraw* text(const RetailFrontFrame& f,const std::string& key){
    for(const auto& d:f.draws)if(d.kind==SpawnMenuDraw::Kind::Text&&d.text==key)return &d;
    return nullptr;
}
// The Video page's own colours: grey frames, black fields, the olive tick, the white thumb.
inline constexpr std::array<float,4> frameGrey{.5468f,.5468f,.5468f,1},field{0,0,0,1},tick{.49219f,.53516f,.289f,1},thumb{1,1,1,1};
inline SpawnMenuDraw rectangle(float x,float y,float w,float h,std::array<float,4> rgba,float alpha){
    SpawnMenuDraw d;d.rectangle={x,y,w,h};d.rgba=rgba;d.rgba[3]*=alpha;return d;
}
inline SpawnMenuDraw words(float x,float y,float w,const std::string& s,bool centred,float alpha){
    SpawnMenuDraw d;d.kind=SpawnMenuDraw::Kind::Text;d.rectangle={x,y,w,20};d.text=s;d.font="standard6.dif";
    d.style=centred?"CenterAlignedStyle":"Style";d.alignment=centred?SpawnMenuDraw::Alignment::Center:SpawnMenuDraw::Alignment::Left;
    d.rgba={1,1,1,alpha};return d;
}
// A button drawn as SAVE is (its pictures and centred text), one button further along.
inline bool addButton(RetailFrontFrame& f,const std::string& action,const std::string& label){
    const auto* save=button(f,"Options/Video/SaveVideoOptions");if(!save)return false;
    const auto r=save->rectangle;const float along=r[2]-1; // the menu's buttons sit 108 apart
    std::vector<SpawnMenuDraw> copies;
    for(const auto& d:f.draws)if(at(r,d.rectangle[0],d.rectangle[1])){
        auto copy=d;copy.rectangle[0]+=along;
        if(copy.kind==SpawnMenuDraw::Kind::Text){copy.text=label;copy.localized=false;}
        if(const auto lit=copy.texture.find("_MC.");lit!=std::string::npos)copy.texture.replace(lit,4,"_N."); // as SAVE looks unlit
        copies.push_back(std::move(copy));
    }
    std::vector<RetailFrontFrame::AudioEvent> sounds;
    for(const auto& e:f.audioEvents)if(at(r,e.rectangle[0],e.rectangle[1])){auto copy=e;copy.rectangle[0]+=along;sounds.push_back(copy);}
    f.draws.insert(f.draws.end(),copies.begin(),copies.end());f.audioEvents.insert(f.audioEvents.end(),sounds.begin(),sounds.end());
    SpawnMenuButton b;b.action=action;b.rectangle=r;b.rectangle[0]+=along;f.buttons.push_back(b);
    return true;
}
}

// The Video page's MORE button.
inline bool addMoreVideoButton(RetailFrontFrame& video){
    if(!moreVideo::button(video,"Options/Video/Shadows")||!moreVideo::slider(video,"Options/Video/GraphicsQuality"))return false;
    return moreVideo::addButton(video,moreVideoAction,"MORE");
}

// The More page, made from the Video page's frame.
inline bool makeMoreVideoPage(RetailFrontFrame& f,const std::vector<MoreVideoRow>& rows){
    using namespace moreVideo;
    const auto* boxButton=button(f,"Options/Video/Shadows");const auto* quality=slider(f,"Options/Video/GraphicsQuality");
    const auto* save=button(f,"Options/Video/SaveVideoOptions");
    if(!boxButton||!quality||!save)return false;
    const auto box=boxButton->rectangle,track=quality->rectangle;const RetailFrontWidget model=*quality;
    const auto* shadowsLabel=text(f,"VIDEO_OPTIONS_SHADOWS");
    const float labelX=shadowsLabel?shadowsLabel->rectangle[0]:box[0]-162,firstY=track[1]-1;
    // Clear the left-hand panels, the right-hand panel's rows and DEFAULT (it resets the Video page).
    const std::array<float,4> left{0,firstY-45,labelX-14,370},right{labelX-10,firstY-12,800,280}; // the right-hand panel picture itself starts at 300
    const auto* reset=button(f,"Options/Controls/ShowControlsConfirmation");
    std::array<float,4> resetAt=reset?reset->rectangle:std::array<float,4>{0,0,0,0};
    resetAt[2]-=2; // the menu's buttons are 109 wide but 108 apart: SAVE starts inside DEFAULT
    auto cleared=[&](const std::array<float,4>& r){
        const float x=r[0],y=r[1];return at(left,x,y)||at(right,x,y)||(reset&&at(resetAt,x,y));
    };
    { // the pictures that stay, and the movies that play on them by their place in the list
        std::vector<SpawnMenuDraw> kept;std::map<size_t,std::string> movies;
        for(size_t i=0;i<f.draws.size();++i){
            if(cleared(f.draws[i].rectangle))continue;
            if(const auto movie=f.movies.find(i);movie!=f.movies.end())movies[kept.size()]=movie->second;
            kept.push_back(std::move(f.draws[i]));
        }
        f.draws=std::move(kept);f.movies=std::move(movies);
    }
    f.buttons.erase(std::remove_if(f.buttons.begin(),f.buttons.end(),[&](const SpawnMenuButton& b){return cleared(b.rectangle);}),f.buttons.end());
    f.widgets.erase(std::remove_if(f.widgets.begin(),f.widgets.end(),[&](const RetailFrontWidget& w){return cleared(w.rectangle);}),f.widgets.end());
    f.audioEvents.erase(std::remove_if(f.audioEvents.begin(),f.audioEvents.end(),[&](const auto& e){return cleared(e.rectangle);}),f.audioEvents.end());
    for(auto& d:f.draws)if(d.kind==SpawnMenuDraw::Kind::Text&&d.text=="VIDEO_OPTIONS"){d.text="MORE VIDEO OPTIONS";d.localized=false;}
    // The rows, 30 apart from the first slider's place: the same offsets as the Video page's own. More than
    // eight close up evenly, so the last and the note stay where eight leave them.
    const float pitch=rows.size()>8?std::floor(240.f/float(rows.size())):30.f;
    bool later=false;
    for(size_t i=0;i<rows.size();++i){
        const auto& row=rows[i];const float y=firstY+pitch*float(i),alpha=row.enabled?1.f:.6f;later|=row.nextMap;
        f.draws.push_back(words(labelX,y,160,row.label+(row.nextMap?" *":""),false,alpha));
        const int last=std::max(int(row.choices.size())-1,1),value=std::clamp(row.value,0,std::max(int(row.choices.size())-1,0));
        if(!row.slider&&row.choices.size()<=2){ // a box, ticked for the second choice, that clicks as the Video page's do
            const float bx=box[0],by=y-4;
            f.draws.push_back(rectangle(bx-1,by-1,box[2]+2,box[3]+2,frameGrey,alpha));f.draws.push_back(rectangle(bx,by,box[2],box[3],field,alpha));
            if(value==1)f.draws.push_back(rectangle(bx+4,y,9,9,tick,alpha));
            if(row.enabled){
                SpawnMenuButton b;b.action=row.binding;b.rectangle={bx,by,box[2],box[3]};b.numericWrites={{row.binding,float(1-value)}};f.buttons.push_back(b);
                f.audioEvents.push_back({RetailFrontFrame::AudioEvent::Kind::Press,b.rectangle,value==1?"Sound/PlayMenuUnCheck":"Sound/PlayMenuCheck"});
            }
        }else{ // a slider, and the chosen value's name beside it
            const float sx=track[0],sw=track[2],sy=y+1;
            f.draws.push_back(rectangle(sx-2,y-1,sw+8,11,frameGrey,alpha));f.draws.push_back(rectangle(sx-1,y,sw+6,9,field,alpha));
            f.draws.push_back(rectangle(sx-1+(sw+6-7)*float(value)/float(last),y+1,7,7,thumb,alpha));
            f.draws.push_back(rectangle(sx+79,y-5,55,19,frameGrey,alpha));f.draws.push_back(rectangle(sx+80,y-4,53,17,field,alpha));
            if(!row.choices.empty())f.draws.push_back(words(sx+83,y,48,row.choices[size_t(value)],true,alpha));
            if(row.enabled){auto w=model;w.binding=row.binding;w.action.clear();w.minimum=0;w.maximum=float(last);w.rectangle[1]=sy;w.integerValue=true;f.widgets.push_back(w);}
        }
    }
    if(later)f.draws.push_back(words(labelX,firstY+pitch*float(rows.size())+6,300,"* FROM THE NEXT MAP",false,.8f));
    return addButton(f,moreVideoBackAction,"BACK");
}
}
