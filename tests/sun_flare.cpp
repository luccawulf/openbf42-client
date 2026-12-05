// SPDX-License-Identifier: GPL-3.0-or-later
// The lens flare on every map (0.15.0): the client's own picture of its parts, and each map's layout.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/sun_flare.cpp on a Mac.
#include "sun_flare.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

// Eight soft white shapes, each fading to nothing before its cell's edge, so none bleeds into the next.
static void theAtlasIsSoftAndEndsAtItsEdges(){
    const auto a=makeFlareAtlas();
    CHECK(a.width==512&&a.height==256&&a.columns==4&&a.rows==2&&a.rgba.size()==size_t(a.width)*a.height*4);
    const unsigned cell=a.width/a.columns;
    auto alpha=[&](unsigned x,unsigned y){return a.rgba[(size_t(y)*a.width+x)*4+3];};
    for(unsigned c=0;c<8;++c){
        const unsigned x0=(c%a.columns)*cell,y0=(c/a.columns)*cell;
        CHECK(alpha(x0,y0)==0&&alpha(x0+cell-1,y0+cell/2)==0&&alpha(x0+cell/2,y0)==0); // corners and edges clear
        unsigned most=0;for(unsigned y=y0;y<y0+cell;y+=4)for(unsigned x=x0;x<x0+cell;x+=4)most=std::max<unsigned>(most,alpha(x,y));
        CHECK(most>40); // something there
        CHECK(a.rgba[(size_t(y0+cell/2)*a.width+x0+cell/2)*4]==255); // white: the colour comes from the map
    }
    CHECK(alpha(cell/2,cell/2)>alpha(cell/2+cell/4,cell/2)); // the glow is brightest in its middle
}
// Wake Island's own sun flare (its SkyAndSun.con) keeps its sizes, colours and places along the line.
static void wakesPartsKeepTheirLayout(){
    std::vector<FlarePart> parts={
        {"ring5.tga",false,{3,3},{255,255,255,50},-1.5f,true},{"ring3.tga",false,{.5f,.5f},{255,255,255,200},1,true},
        {"ring4.tga",false,{.3f,.3f},{255,255,255,155},1.5f,true},{"ring5.tga",false,{2,2},{255,255,255,50},-2,true},
        {"ring5.tga",false,{0,0},{255,255,255,100},-2,true}, // size 0: nothing
        {"sunflare7.tga",true,{2,2},{255,255,200,225},1,true},{"sunflare9.tga",true,{5,5},{255,150,0,100},5,true}};
    const auto e=sunFlareElements(parts);CHECK(e.size()==6);
    CHECK(e[0].cell==FlareCell::Ring&&near(e[0].position,-1.5f)&&near(e[0].color.w,50/255.f)&&near(e[0].size.x,3));
    CHECK(e[1].cell==FlareCell::Dot&&near(e[1].position,1));CHECK(e[2].cell==FlareCell::Disc&&near(e[2].position,1.5f));
    CHECK(e[4].cell==FlareCell::Glow&&near(e[4].position,1)&&near(e[4].color.z,200/255.f));
    CHECK(e[5].cell==FlareCell::Aura&&near(e[5].position,1)); // a corona sits on the sun whatever its scale
}
// A map with no flare of its own (Aberdeen) gets the standard one, after Wake's, with a glow on the sun.
static void aMapWithoutAFlareGetsTheStandardOne(){
    const auto e=sunFlareElements({});CHECK(e.size()>=6);
    bool glow=false,across=false;for(const auto& x:e){glow|=x.cell==FlareCell::Glow&&near(x.position,1);across|=x.position<0;CHECK(x.cell<8&&x.size.x>0&&x.color.w>0);}
    CHECK(glow&&across);
}
static void anyTextureGetsACell(){
    CHECK(sunFlareCell("FOO.TGA",false,1,0)<8);CHECK(sunFlareCell("foo.tga",false,1,0)!=sunFlareCell("foo.tga",false,1,1));
    CHECK(sunFlareCell("anything",true,1,0)==FlareCell::Glow&&sunFlareCell("anything",true,6,0)==FlareCell::Aura);
    CHECK(sunFlareCell("Texture/Ring3.TGA",false,1,0)==FlareCell::Dot);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theAtlasIsSoftAndEndsAtItsEdges);
    RUN(wakesPartsKeepTheirLayout);
    RUN(aMapWithoutAFlareGetsTheStandardOne);
    RUN(anyTextureGetsACell);
    std::cout<<"sun flare tests passed"<<std::endl;
}
