// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "royale_pack.hpp"
#include "spawn_menu.hpp"
#include <simd/simd.h>
#include <cmath>
#include <cstdio>
// Battle Royale's inventory on the screen: what lies within reach on the left, what one carries on the right. From
// RoyaleMine alone, in the HUD's own 800 by 600 units; a button's action is a request to the match (royaleAskOf).
namespace bf {
inline std::string royaleAction(RoyaleAsk::What what,int which=0,int count=0,uint32_t thing=0){
    return "Royale/"+std::to_string(int(what))+"/"+std::to_string(which)+"/"+std::to_string(count)+"/"+std::to_string(thing);
}
inline constexpr const char* royaleCloseAction="Royale/Close";
inline std::optional<RoyaleAsk> royaleAskOf(const std::string& action){
    int what=0,which=0,count=0;unsigned thing=0;
    if(std::sscanf(action.c_str(),"Royale/%d/%d/%d/%u",&what,&which,&count,&thing)!=4||what<=0||what>int(RoyaleAsk::What::Mend))return {};
    return RoyaleAsk{RoyaleAsk::What(what),uint8_t(which),uint16_t(count),uint32_t(thing)};
}
struct RoyaleInventoryLook {std::string font;simd::float2 mouse={-1,-1};float health=1;};
inline SpawnMenuFrame royaleInventory(const RoyaleMine& mine,const RoyaleInventoryLook& look){
    SpawnMenuFrame out;using Colour=std::array<float,4>;using Box=std::array<float,4>;using W=RoyaleAsk::What;
    const Colour white{1,1,1,1},grey{.62f,.66f,.7f,1},gold{1,.82f,.4f,1},green{.55f,.9f,.5f,1};
    const auto box=[&](Box r,Colour c){SpawnMenuDraw d;d.rectangle=r;d.rgba=c;out.draws.push_back(std::move(d));};
    const auto text=[&](Box r,std::string words,Colour c,const char* style="Style"){
        if(words.empty())return;
        SpawnMenuDraw d;d.kind=SpawnMenuDraw::Kind::Text;d.rectangle=r;d.style=style;d.font=look.font;d.textOutline=true;d.rgba=c;d.text=std::move(words);out.draws.push_back(std::move(d));
    };
    const auto picture=[&](Box r,const std::string& name,float strength=1){
        if(name.empty())return;SpawnMenuDraw d;d.rectangle=r;d.texture=name;d.rgba={1,1,1,strength};out.draws.push_back(std::move(d));
    };
    const auto over=[&](const Box& r){return look.mouse.x>=r[0]&&look.mouse.x<r[0]+r[2]&&look.mouse.y>=r[1]&&look.mouse.y<r[1]+r[3];};
    const auto press=[&](Box r,std::string action){SpawnMenuButton b;b.action=std::move(action);b.rectangle=r;out.buttons.push_back(std::move(b));};
    const auto button=[&](Box r,const std::string& words,std::string action,bool works=true){
        box(r,!works?Colour{.14f,.15f,.17f,.9f}:over(r)?Colour{.42f,.5f,.6f,1}:Colour{.25f,.3f,.37f,1});
        text({r[0],r[1]+(r[3]-16)*.5f,r[2],16},words,works?white:Colour{.45f,.47f,.5f,1},"CenterAlignedStyle");if(works)press(r,std::move(action));
    };
    const auto titleOf=[&](const RoyaleThing& t){
        if(t.arm.empty())return std::string(royaleSupplyTitle(t.supply));
        const auto i=mine.arms?mine.arms->find(t.arm):RoyaleArms::const_iterator{};return mine.arms&&i!=mine.arms->end()?i->second.title:t.arm;
    };
    const auto armOf=[&](const std::string& id)->const RoyaleArm*{if(!mine.arms||id.empty())return nullptr;const auto i=mine.arms->find(id);return i==mine.arms->end()?nullptr:&i->second;};
    const auto percent=[](float share){return std::to_string(int(std::lround(share*100)))+"%";};
    const Colour panel{.04f,.05f,.065f,.95f},row{.15f,.175f,.21f,1},lit{.26f,.32f,.4f,1},none{.085f,.095f,.11f,1};
    // Within reach.
    const float left=52,top=56,high=486;
    box({left,top,296,high},panel);text({left+10,top+7,200,18},"Nearby",gold);
    if(mine.near.empty())text({left+10,top+44,276,18},"Nothing within reach",grey);
    const size_t shown=mine.near.size()>11?10:mine.near.size();
    for(size_t n=0;n<shown;++n){
        const auto& near=mine.near[n];const Box r{left+6,top+32+float(n)*41,284,38};const auto* arm=armOf(near.thing.arm);
        box(r,!near.fits?none:over(r)?lit:row);
        if(arm)picture({r[0]+3,r[1]+3,64,32},arm->icon,near.fits?1.f:.45f);
        std::string many=arm?arm->use==RoyaleArm::Use::Throw?"x "+std::to_string(near.thing.count):"":
            near.thing.supply>=RoyaleSupply::Vest?percent(near.thing.left):near.thing.count>1?"x "+std::to_string(near.thing.count):"";
        if(!near.fits)many=near.thing.arm.empty()&&near.thing.supply>=RoyaleSupply::Vest?"yours is better":"full";
        text({r[0]+(arm?73.f:10.f),r[1]+11,200,16},titleOf(near.thing),near.fits?white:grey);
        text({r[0]+150,r[1]+11,126,16},many,near.fits?gold:grey,"RightAlignedStyle");
        if(near.fits)press(r,royaleAction(W::Take,0,0,near.number));
    }
    if(shown<mine.near.size())text({left+10,top+32+float(shown)*41+10,270,16},"and "+std::to_string(mine.near.size()-shown)+" more",grey);
    // What one carries.
    const float x=356,wide=392;
    box({x,top,wide,high},panel);text({x+10,top+7,200,18},"Your pack",gold);button({x+wide-80,top+4,74,25},"Close",royaleCloseAction);
    const auto& pack=mine.pack;
    const std::array<std::pair<RoyalePack::Place,const char*>,4> places{{{RoyalePack::First,"Gun"},{RoyalePack::Second,"Second gun"},{RoyalePack::Pistol,"Pistol"},{RoyalePack::Throw,"To throw"}}};
    const float half=(wide-18)*.5f;
    for(size_t n=0;n<places.size();++n){
        const auto& held=pack.held[places[n].first];const auto* arm=armOf(held.arm);
        const Box r{x+6+float(n%2)*(half+6),top+34+float(n/2)*84,half,80};
        box(r,arm?mine.inHand==int(places[n].first)?lit:row:none);
        text({r[0]+half-24,r[1]+5,18,16},std::to_string(RoyalePack::slots[places[n].first]),grey,"RightAlignedStyle");
        text({r[0]+8,r[1]+5,half-36,16},arm?arm->title:places[n].second,arm?white:grey);
        if(!arm)continue;
        picture({r[0]+6,r[1]+22,64,32},arm->icon);
        const bool loose=arm->ammo!=RoyaleAmmo::None;
        text({r[0]+8,r[1]+58,110,16},loose?std::to_string(held.count)+" / "+std::to_string(pack.rounds[size_t(arm->ammo)]):"x "+std::to_string(held.count),gold);
        button({r[0]+half-62,r[1]+46,56,29},"Drop",royaleAction(W::Put,places[n].first));
    }
    const float wornTop=top+204;
    for(int n=0;n<2;++n){
        const auto& worn=n?pack.helmet:pack.vest;const auto kind=RoyalePack::wearKind(n==1,worn.level);const Box r{x+6+float(n)*(half+6),wornTop,half,42};
        box(r,worn.level?row:none);text({r[0]+8,r[1]+6,120,16},worn.level?royaleSupplyTitle(kind):n?"No helmet":"No vest",worn.level?white:grey);
        if(!worn.level)continue;
        box({r[0]+8,r[1]+27,half-80,6},{1,1,1,.18f});box({r[0]+8,r[1]+27,(half-80)*std::clamp(worn.left,0.f,1.f),6},green);
        button({r[0]+half-62,r[1]+7,56,29},"Drop",royaleAction(W::PutSupply,int(kind),1));
    }
    const float stockTop=wornTop+48;
    const std::array<std::pair<RoyaleSupply,int>,6> stock{{{RoyaleSupply::Light,45},{RoyaleSupply::Rifle,30},{RoyaleSupply::Shells,10},{RoyaleSupply::Rockets,2},{RoyaleSupply::Bandage,1},{RoyaleSupply::FirstAid,1}}};
    for(size_t n=0;n<stock.size();++n){
        const auto kind=stock[n].first;const int have=pack.supply(kind);const Box r{x+6+float(n%2)*(half+6),stockTop+float(n/2)*42,half,38};
        box(r,have?row:none);const bool heals=kind>=RoyaleSupply::Bandage;
        text({r[0]+8,r[1]+3,half-(heals?112.f:70.f),16},kind==RoyaleSupply::FirstAid?"First aid":royaleSupplyTitle(kind),have?white:grey);text({r[0]+8,r[1]+19,60,16},std::to_string(have),have?gold:grey);
        if(!have)continue;
        if(heals)button({r[0]+half-106,r[1]+5,44,29},"Use",royaleAction(W::Mend,int(kind)),!mine.mending.going()&&RoyaleHealing::helps(kind,look.health));
        button({r[0]+half-(heals?58.f:62.f),r[1]+5,heals?52.f:56.f,29},"Drop",royaleAction(W::PutSupply,int(kind),stock[n].second));
    }
    const float foot=stockTop+132;
    text({x+10,foot,120,16},"Health",white);text({x+wide-70,foot,60,16},percent(look.health),white,"RightAlignedStyle");
    box({x+70,foot+5,wide-150,8},{1,1,1,.18f});box({x+70,foot+5,(wide-150)*std::clamp(look.health,0.f,1.f),8},look.health<.35f?Colour{1,.35f,.25f,1}:green);
    if(mine.mending.going()){
        const float to=RoyaleHealing::after(mine.mending.with,look.health);
        box({x+70+(wide-150)*look.health,foot+5,(wide-150)*std::max(0.f,to-look.health),8},{.55f,.9f,.5f,.4f});
        char left[16];std::snprintf(left,sizeof(left),"%.1f s",double(std::max(0.f,mine.mending.left)));
        text({x+10,foot+21,wide-20,16},std::string(royaleSupplyTitle(mine.mending.with))+": "+left,green);
    }else text({x+10,foot+21,wide-20,16},"Tap a thing to take it.  The match goes on!",grey);
    return out;
}
// While one plays: what protects him and what could mend him, and how far the mending is.
inline std::vector<SpawnMenuDraw> royaleWorn(const RoyaleMine& mine,const std::string& font,const std::array<float,2>& at){
    std::vector<SpawnMenuDraw> out;if(!mine.open)return out;
    const auto box=[&](std::array<float,4> r,std::array<float,4> c){SpawnMenuDraw d;d.rectangle=r;d.rgba=c;out.push_back(std::move(d));};
    const auto text=[&](std::array<float,4> r,std::string words,std::array<float,4> c,const char* style){
        SpawnMenuDraw d;d.kind=SpawnMenuDraw::Kind::Text;d.rectangle=r;d.style=style;d.font=font;d.textOutline=true;d.rgba=c;d.text=std::move(words);out.push_back(std::move(d));
    };
    float y=at[1];const auto worn=[&](const RoyalePack::Wear& w,bool head){
        if(!w.level)return;
        text({at[0],y-4,96,16},royaleSupplyTitle(RoyalePack::wearKind(head,w.level)),{.9f,.93f,.96f,1},"Style");
        box({at[0]+92,y,60,7},{0,0,0,.5f});box({at[0]+93,y+1,58*std::clamp(w.left,0.f,1.f),5},w.left<.3f?std::array<float,4>{1,.5f,.3f,1}:std::array<float,4>{.6f,.8f,1,1});y-=17;
    };
    worn(mine.pack.vest,false);worn(mine.pack.helmet,true);
    if(mine.mending.going()){
        const float done=1-std::clamp(mine.mending.left/std::max(.01f,mine.mending.lasts),0.f,1.f);
        text({250,452,300,16},royaleSupplyTitle(mine.mending.with),{.6f,.95f,.55f,1},"CenterAlignedStyle");
        box({320,472,160,8},{0,0,0,.55f});box({321,473,158*done,6},{.55f,.9f,.5f,1});
    }
    return out;
}
}
