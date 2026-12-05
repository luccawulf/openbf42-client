// SPDX-License-Identifier: GPL-3.0-or-later
// The lens flare on every map (0.15.0). Desert Combat Neo brings its own picture of the flare's parts
// (mod_sky_effects.hpp); for the other maps the client draws one here: eight soft white shapes, the
// colours coming from each map's own sun LensFlare (Wake Island: five rings and two coronas). A map
// with none (Aberdeen) gets a standard one after Wake's. No art from anyone else.
// docs/superpowers/specs/2026-12-05-ios-weather-design.md (0.15.0)
#pragma once
#include <simd/simd.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace bf {
namespace FlareCell {constexpr unsigned Glow=0,Aura=1,Ring=2,Disc=3,Hexagon=4,Dot=5,Star=6,Streak=7;}
struct FlareAtlas {unsigned width=0,height=0,columns=0,rows=0;std::vector<uint8_t> rgba;};
// One part as the map authored it: its texture's name, a corona (on the sun) or a flare (along the line
// through the middle of the view), its size, its colour (0 to 255), and its place on that line.
struct FlarePart {std::string texture;bool corona=false;simd::float2 size{1,1};simd::float4 color{255,255,255,255};float scale=1;bool hasScale=false;};
// As ModSkyEffects::Element: radius in view heights times 0.055, colour 0 to 1, place on the line (1
// the sun, 0 the middle, -1 opposite), the atlas cell.
struct SunFlareElement {simd::float2 size;simd::float4 color;float position;unsigned cell;};

// The eight shapes, 128 pixels a cell, white with the shape in alpha.
inline FlareAtlas makeFlareAtlas(){
    FlareAtlas a;a.columns=4;a.rows=2;const unsigned cell=128;a.width=cell*a.columns;a.height=cell*a.rows;
    a.rgba.assign(size_t(a.width)*a.height*4,0);
    auto smooth=[](float e0,float e1,float x){float t=std::clamp((x-e0)/(e1-e0),0.f,1.f);return t*t*(3-2*t);};
    auto bump=[](float x,float at,float width){const float d=(x-at)/width;return std::exp(-d*d);};
    for(unsigned c=0;c<8;++c)for(unsigned j=0;j<cell;++j)for(unsigned i=0;i<cell;++i){
        const float x=(float(i)+.5f)/float(cell)*2-1,y=(float(j)+.5f)/float(cell)*2-1,r=std::sqrt(x*x+y*y);
        const float edge=1-smooth(.86f,.98f,r); // every shape gone before its cell's edge
        float v=0;
        switch(c){
        case FlareCell::Glow:{const float f=std::max(0.f,1-r);v=bump(r,0,.12f)+.55f*f*f*f;break;}
        case FlareCell::Aura:{const float f=std::max(0.f,1-r);v=.8f*f*f;break;}
        case FlareCell::Ring:v=.9f*bump(r,.74f,.06f)+.06f*(r<.74f?1.f:0.f);break;
        case FlareCell::Disc:v=.32f*(1-smooth(.78f,.86f,r))+.3f*bump(r,.83f,.04f);break;
        case FlareCell::Hexagon:{const float ax=std::fabs(x),ay=std::fabs(y),h=std::max(ax*.866f+ay*.5f,ay);
            v=.3f*(1-smooth(.72f,.78f,h))+.25f*bump(h,.76f,.03f);break;}
        case FlareCell::Dot:v=bump(r,0,.28f);break;
        case FlareCell::Star:{const float t=std::atan2(y,x),f=std::max(0.f,1-r);
            v=(std::pow(std::fabs(std::cos(3*t)),60.f)+.6f*std::pow(std::fabs(std::cos(3*t+.52f)),90.f))*f*f+.5f*bump(r,0,.1f);break;}
        case FlareCell::Streak:{const float f=std::max(0.f,1-std::fabs(x));v=bump(y,0,.05f)*f*f;break;}
        }
        const size_t p=(size_t((c/a.columns)*cell+j)*a.width+(c%a.columns)*cell+i)*4;
        a.rgba[p]=a.rgba[p+1]=a.rgba[p+2]=255;a.rgba[p+3]=uint8_t(std::lround(255*std::clamp(v*edge,0.f,1.f)));
    }
    return a;
}
// Which shape an authored part gets: the retail flare's textures by name (ring3 a little dot, ring4 a
// disc, ring5 a ring, sunflare a glow), a corona the glow or the wide aura, anything else in turn.
inline unsigned sunFlareCell(const std::string& texture,bool corona,float size,size_t index){
    if(corona)return size>=4?FlareCell::Aura:FlareCell::Glow;
    std::string n=texture;for(auto& ch:n)ch=char(std::tolower(static_cast<unsigned char>(ch)));
    auto has=[&](const char* w){return n.find(w)!=std::string::npos;};
    if(has("ring3"))return FlareCell::Dot;
    if(has("ring4"))return FlareCell::Disc;
    if(has("ring5"))return FlareCell::Ring;
    if(has("hex")||has("ring"))return FlareCell::Hexagon;
    if(has("star")||has("burst"))return FlareCell::Star;
    if(has("streak"))return FlareCell::Streak;
    if(has("sunflare")||has("glow"))return FlareCell::Glow;
    const unsigned turn[3]={FlareCell::Disc,FlareCell::Hexagon,FlareCell::Ring};return turn[index%3];
}
// The map's parts as drawn, or, with none it can draw, the standard flare (Wake's, and two ghosts).
inline std::vector<SunFlareElement> sunFlareElements(const std::vector<FlarePart>& parts){
    std::vector<SunFlareElement> out;
    for(size_t i=0;i<parts.size();++i){
        const auto& p=parts[i];if(!(p.size.x>0)||!(p.size.y>0)||!(p.color.w>0))continue;
        out.push_back({p.size,p.color/255.f,p.corona||!p.hasScale?1.f:p.scale,sunFlareCell(p.texture,p.corona,p.size.x,i)});
    }
    if(!out.empty())return out;
    auto e=[](float size,simd::float4 colour,float at,unsigned cell){return SunFlareElement{simd::float2{size,size},colour,at,cell};};
    return {e(2,simd::float4{1,1,.78f,.88f},1,FlareCell::Glow),e(5,simd::float4{1,.59f,0,.39f},1,FlareCell::Aura),
            e(.5f,simd::float4{1,1,1,.78f},1,FlareCell::Dot),e(.3f,simd::float4{1,1,1,.6f},1.5f,FlareCell::Disc),
            e(3,simd::float4{1,1,1,.2f},-1.5f,FlareCell::Ring),e(2,simd::float4{1,1,1,.2f},-2,FlareCell::Ring),
            e(.8f,simd::float4{.8f,.9f,1,.25f},-.6f,FlareCell::Hexagon),e(.5f,simd::float4{1,.9f,.8f,.2f},-.25f,FlareCell::Disc)};
}
}
