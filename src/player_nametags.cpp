// SPDX-License-Identifier: GPL-3.0-or-later
#include "player_nametags.hpp"
#include <cmath>
#include <cstdio>
#include <sstream>
#include <algorithm>
#pragma STDC FP_CONTRACT OFF
namespace bf {
// Nametags::draw 0x5c00c4..0x5c03c8 uses the observer's class and
// the target's current station, with a root fallback for shared armor.
int originalTagCondition(int kit,bool friendly,bool soldier,float hp,float maximum,float critical){
    if(!friendly||kit!=(soldier?3:4))return -1;
    const float base=soldier?0:critical;
    if(!(maximum>base)||!std::isfinite(hp)||!std::isfinite(maximum)||!std::isfinite(base))return -1;
    return int(100.*double(std::clamp((hp-base)/(maximum-base),0.f,1.f)));
}
void PlayerNameTags::request(int player,unsigned message,int observerKit,bool friendly){
    if(!friendly||player<0)return;
    // Radio::outputLocalMessage 0x43c854,0x43c92c. Each request has its
    // own start time and survives exactly 25 seconds (0x556b3c..0x556ba0).
    if(message==40&&observerKit==3)players[player].medic=25;
    if(message==54&&observerKit==4)players[player].engineer=25;
}
float PlayerNameTags::update(float dt,int local) {
    demand(std::isfinite(dt)&&dt>=0,"Invalid name-tag update interval");
    elapsed_+=dt;if(!drawn_)return 0;
    const float elapsed=elapsed_;elapsed_=0;drawn_=false;
    for(auto& [id,state]:players)if(id!=local){
        if(state.medic>=0)state.medic-=elapsed;
        if(state.engineer>=0)state.engineer-=elapsed;
        state.hold=std::max(0.f,std::fma(-2.f,elapsed,state.hold));
        state.exposure=std::max(0.f,state.exposure-elapsed/10.f);
    }
    return elapsed;
}
void PlayerNameTags::expose(int player,float dt) {
    demand(std::isfinite(dt)&&dt>=0,"Invalid name-tag exposure interval");
    auto& state=players[player];state.exposure=std::min(1.f,state.exposure+dt);
}
NameTagRanges originalNameTagRanges(float normal,float aim,float preferredNormal,float preferredAim) {
    demand(std::isfinite(normal)&&std::isfinite(aim)&&normal>=0&&aim>=0&&
        std::isfinite(preferredNormal)&&std::isfinite(preferredAim)&&preferredNormal>=0&&preferredAim>=0,"Invalid name-tag ranges");
    return {std::min(normal,preferredNormal),std::min(aim,preferredAim)};
}
NameTagRanges originalNameTagSettings(const std::string& script) {
    float normal=50,aim=300;bool block=false;std::istringstream lines(script);std::string line;
    while(std::getline(lines,line)){
        std::istringstream words(line);std::string key;words>>key;
        for(auto& c:key)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
        if(key=="beginrem"){block=true;continue;}if(key=="endrem"){block=false;continue;}if(block)continue;
        float* value=key=="game.servernametagdistance"?&normal:key=="game.servernametagdistancescope"?&aim:nullptr;
        if(value)demand(bool(words>>*value),"Invalid server name-tag setting");
    }
    return originalNameTagRanges(normal,aim);
}
int originalNameTagAlpha(PlayerNameTagState& state,float distance,bool friendly,NameTagRanges ranges,bool force) {
    demand(std::isfinite(distance)&&distance>=0,"Invalid name-tag distance");
    if(force)return 255;
    if(distance>ranges.aim||ranges.aim==0)return 0;
    const float inverseAim=1.f/ranges.aim;
    const float threshold=float(.1*double(float(distance*inverseAim)));
    if(state.exposure>threshold){state.exposure=threshold;state.hold=1.f;}
    auto fade=[&](float inverse){return float(255.f*float(std::cos(double(std::clamp(float(float(1.5f*distance)*inverse),-1000.f,1000.f)))));};
    const float aim=fade(inverseAim)*state.hold;
    if(!friendly)return state.hold==0?0:int(aim);
    const float normal=distance<=ranges.normal&&ranges.normal>0?fade(1.f/ranges.normal):0.f;
    return int(std::max(normal,aim));
}
uint32_t originalNameTagTeamColor(unsigned team){constexpr uint32_t colors[]={0,0xff2828,0x1030ff};return colors[team%3];}
RenderFont RenderFont::parse(const std::string& text) {
    RenderFont font;std::istringstream input(text);std::string line;
    auto next=[&](){demand(bool(std::getline(input,line)),"Truncated original render font");if(!line.empty()&&line.back()=='\r')line.pop_back();};
    next();char texture[1024]{};demand(std::sscanf(line.c_str(),"Texture = %1023s",texture)==1,"Invalid render-font texture");font.texture=texture;
    auto number=[&](const char* format,int& out){next();demand(std::sscanf(line.c_str(),format,&out)==1,"Invalid render-font declaration");};
    number("TextureWidth = %d",font.atlasWidth);number("TextureHeight = %d",font.atlasHeight);
    number("BetweenWidth = %d",font.between);number("SpaceWidth = %d",font.space);number("Height = %d",font.height);
    int test=0,blend=0;number("AlphaTest = %d",test);number("AlphaBlend = %d",blend);font.alphaTest=test!=0;font.alphaBlend=blend!=0;
    demand(font.atlasWidth>0&&font.atlasHeight>0&&font.height>=0,"Invalid render-font dimensions");next();
    while(std::getline(input,line)){
        char glyph=0;float x=0,y=0,right=0;
        if(std::sscanf(line.c_str(),"%c %f %f %f",&glyph,&x,&y,&right)!=4)break;
        demand(std::isfinite(x)&&std::isfinite(y)&&std::isfinite(right),"Nonfinite render-font glyph");
        font.glyphs[static_cast<unsigned char>(glyph)]={x/float(font.atlasWidth),y/float(font.atlasHeight),float(1.0+double(float(right-x)))};
    }
    return font;
}
int RenderFont::width(std::string_view text)const {
    int result=0;for(unsigned char c:text)result+=c==' '?space:between+int(glyphs[c].width);return result;
}
std::vector<RenderFontQuad> RenderFont::layout(std::string_view text,float x,float y)const {
    std::vector<RenderFontQuad> result;result.reserve(text.size());
    for(unsigned char c:text){
        if(c==' '){x+=float(space);continue;}const auto& g=glyphs[c];
        result.push_back({x,y,g.width,float(height),{g.u,g.v,g.u+g.width/float(atlasWidth),g.v+float(height)/float(atlasHeight)}});
        x+=g.width+float(between);
    }
    return result;
}
}
