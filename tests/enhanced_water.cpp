// SPDX-License-Identifier: GPL-3.0-or-later
// The Enhanced water's maths, as the shader runs it, and the wave tile it reads.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/enhanced_water.cpp on a Mac.
#include "water_look.hpp"
#include "water_tile.hpp"
#include "water_tile_sampler.hpp"
#include "water_sky.hpp"
#include <simd/simd.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace water {
using simd::float2;using simd::float3;using simd::float4;using simd::normalize;using simd::dot;
using std::sin;using std::cos;using std::sqrt;using std::floor;using std::pow;using std::atan2;using std::asin;
inline float2 waterVec2(float x,float y){float2 v;v.x=x;v.y=y;return v;}
inline float3 waterVec3(float x,float y,float z){float3 v;v.x=x;v.y=y;v.z=z;return v;}
inline float4 waterVec4(float3 c,float w){float4 v;v.x=c.x;v.y=c.y;v.z=c.z;v.w=w;return v;}
#define OPENBF42_ENHANCED_WATER(...) __VA_ARGS__
#include "enhanced_water.inc"
#undef OPENBF42_ENHANCED_WATER
}
using namespace water;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}
static const float2 wind=waterVec2(.6f,.8f);
static float luma(float3 c){return c.x*.3f+c.y*.59f+c.z*.11f;}
static const std::vector<bf::Image>& waveTile(){static const auto tile=bf::waterWaveTile(256);return tile;}
// The surface as the shader puts it together: four samples of the tile, at the mipmap level the GPU picks.
static float4 surfaceAt(float2 xz,float footprint,float time=3.7f){
    float4 t[4];
    for(int i=0;i<4;++i){
        const float texels=footprint*waveTile()[0].width/waterLayerShape(i).z;
        t[i]=bf::sampleTile(waveTile(),waterLayerUV(xz,time,wind,i),std::log2(std::max(texels,1e-6f))+waterTileBias());
    }
    return waterSurfaceFrom(t[0],t[1],t[2],t[3],wind);
}
static float4 texelOf(const bf::Image& image,int x,int y){
    float4 t;for(int c=0;c<4;++c)t[c]=image.rgba[(size_t(y)*image.width+x)*4+c]/255.f;return t;
}

static void theTileRepeatsSeamlessly(){ // across its edges it changes no more than between any two neighbours
    const auto& tile=waveTile()[0];const int n=int(tile.width);
    for(int c=0;c<4;++c){
        int inside=0,edge=0;
        for(int a=0;a<n;++a)for(int b=0;b+1<n;++b){
            inside=std::max(inside,std::abs(int(tile.rgba[(size_t(a)*n+b)*4+c])-int(tile.rgba[(size_t(a)*n+b+1)*4+c])));
            inside=std::max(inside,std::abs(int(tile.rgba[(size_t(b)*n+a)*4+c])-int(tile.rgba[(size_t(b+1)*n+a)*4+c])));
        }
        for(int a=0;a<n;++a){
            edge=std::max(edge,std::abs(int(tile.rgba[(size_t(a)*n+n-1)*4+c])-int(tile.rgba[(size_t(a)*n)*4+c])));
            edge=std::max(edge,std::abs(int(tile.rgba[(size_t(n-1)*n+a)*4+c])-int(tile.rgba[size_t(a)*4+c])));
        }
        CHECK(edge<=inside+1);
    }
}
static void theTileSlopeIsItsHeightsRateOfChange(){ // so the light falls on the waves the heights describe
    const auto& tile=waveTile()[0];const int n=int(tile.width);
    for(int y=0;y<n;y+=7)for(int x=0;x<n;x+=5){
        const auto here=waterTileTexel(texelOf(tile,x,y));
        const float du=(waterTileTexel(texelOf(tile,(x+1)%n,y)).x-waterTileTexel(texelOf(tile,(x+n-1)%n,y)).x)*n/2;
        const float dv=(waterTileTexel(texelOf(tile,x,(y+1)%n)).x-waterTileTexel(texelOf(tile,x,(y+n-1)%n)).x)*n/2;
        CHECK(near(here.y,du,.03f));CHECK(near(here.z,dv,.03f));
    }
}
static void theTileMipmapsKeepTheSlopeTooSmallToDraw(){ // as a variance, which roughens the reflection instead
    const auto& levels=waveTile();
    CHECK(levels.size()==9&&levels.back().width==1);
    float worstAtFull=0;
    for(int y=0;y<256;y+=3)for(int x=0;x<256;x+=3)worstAtFull=std::max(worstAtFull,waterTileTexel(texelOf(levels[0],x,y)).w);
    CHECK(worstAtFull<.003f); // every wave is drawn at full size
    const auto whole=waterTileTexel(texelOf(levels.back(),0,0));
    CHECK(std::fabs(whole.y)<.01f&&std::fabs(whole.z)<.01f); // one texel for the whole tile: no slope left,
    CHECK(near(whole.w,bf::waterTileSlopeVariance,.0015f));     // all of it unseen
    for(const auto& level:levels)for(uint32_t y=0;y<level.height;y+=3)for(uint32_t x=0;x<level.width;x+=3)CHECK(waterTileTexel(texelOf(level,x,y)).w>=0);
}
static void theTileReadsBackAsWritten(){ // the shader decodes the bytes the way water_tile.hpp encodes them
    float4 t;
    t.x=bf::waterTileByte(.5f+.1f/(2*bf::waterTileSlopeRange))/255.f;t.y=bf::waterTileByte(.5f-.2f/(2*bf::waterTileSlopeRange))/255.f;
    t.z=bf::waterTileByte(.5f+.004f/(2*bf::waterTileHeightRange))/255.f;t.w=bf::waterTileByte(.3f/bf::waterTileRmsRange)/255.f;
    const auto d=waterTileTexel(t);
    CHECK(near(d.x,.004f,1e-4f));CHECK(near(d.y,.1f,.003f));CHECK(near(d.z,-.2f,.003f));CHECK(near(d.w,.09f-.05f,.003f));
}
static void eachLayerTurnsWithTheWind(){
    for(int i=0;i<4;++i){
        const auto shape=waterLayerShape(i);const float2 d=waterTurnBy(wind,shape.x,shape.y);
        // Going one tile length along the layer's direction is one whole tile on.
        const auto a=waterLayerUV(waterVec2(10,20),0,wind,i),b=waterLayerUV(waterVec2(10+d.x*shape.z,20+d.y*shape.z),0,wind,i);
        CHECK(near(b.x-a.x,1,1e-3f));CHECK(near(b.y-a.y,0,1e-3f));
        // A slope along the tile's u becomes a slope along that direction.
        float4 t;t.x=bf::waterTileByte(.5f+.2f/(2*bf::waterTileSlopeRange))/255.f;t.y=t.z=.5f;t.w=bf::waterTileByte(.2f/bf::waterTileRmsRange)/255.f;
        const auto s=waterLayer(t,wind,i);
        CHECK(near(s.y,.2f*shape.w*d.x,.01f));CHECK(near(s.z,.2f*shape.w*d.y,.01f));
    }
    const auto later=waterLayerUV(waterVec2(10,20),10,wind,0),now=waterLayerUV(waterVec2(10,20),0,wind,0);
    CHECK(later.x<now.x); // the waves run downwind: the same place sees the tile further back
}
static void theWeatherTileIsSmoothAndSeamless(){ // gusts and patches, no jumps, from calm to rough
    const auto levels=bf::waterWeatherTile(128,16);const auto& tile=levels[0];const int n=int(tile.width);
    CHECK(levels.size()==8&&levels.back().width==1);
    int low=255,high=0,inside=0,edge=0;
    for(int y=0;y<n;++y)for(int x=0;x<n;++x)for(int c=0;c<2;++c){
        const int v=tile.rgba[(size_t(y)*n+x)*4+c];low=std::min(low,v);high=std::max(high,v);
        const int across=std::abs(v-int(tile.rgba[(size_t(y)*n+(x+1)%n)*4+c])),down=std::abs(v-int(tile.rgba[(size_t((y+1)%n)*n+x)*4+c]));
        (x+1<n?inside:edge)=std::max(x+1<n?inside:edge,across);(y+1<n?inside:edge)=std::max(y+1<n?inside:edge,down);
    }
    CHECK(low<64&&high>192);CHECK(inside<80);CHECK(edge<=inside+1);
}
static void reflectionGrowsTowardsTheHorizon(){
    CHECK(near(waterFresnel(1),.02f));CHECK(near(waterFresnel(0),1));CHECK(waterFresnel(.2f)>waterFresnel(.6f));
    CHECK(waterFresnel(-1)==waterFresnel(0)); // seen from below the plane of a tilted wave
}
static void foamOnlyAtTheShore(){
    CHECK(waterFoam(16,.4f,1,0)==0);CHECK(waterFoam(30,.1f,1,3)==0);   // away from land
    CHECK(waterFoam(2,3,1,0)==0);CHECK(waterFoam(5,8,.5f,2)==0);       // deep water
    CHECK(waterFoam(0,0,1,0)>.3f);CHECK(waterFoam(1,-.5f,.6f,1)>0);   // at the water's edge, also where it meets dry ground
    for(int i=0;i<100;++i){const float f=waterFoam(i*.2f,i*.05f,(i%7)/6.f,i*.3f);CHECK(f>=0&&f<=1);}
}
static void theSkyIsItsPicturesAverageColour(){ // what the water reflects overhead
    bf::Image sky;sky.width=2;sky.height=1;sky.rgba={255,0,0,255, 0,0,255,255};
    const auto c=bf::averageColour(sky);CHECK(near(c.x,.5f,.01f));CHECK(near(c.y,0));CHECK(near(c.z,.5f,.01f));
    CHECK(bf::averageColour(bf::Image{}).x==0);
}
static void theHueIsTheTexturesColourMadeRicher(){ // same brightness, stronger colour
    const auto grey=waterVec3(.55f,.58f,.58f),teal=waterVec3(.52f,.59f,.58f);
    const auto hue=bf::waterHue(grey,teal);const auto plain=grey*teal;
    CHECK(near(luma(hue),luma(plain),.01f));CHECK(hue.y-hue.x>plain.y-plain.x);CHECK(hue.x>=0&&hue.y>=0&&hue.z>=0);
    const auto flat=bf::waterHue(waterVec3(.5f,.5f,.5f),waterVec3(.5f,.5f,.5f));CHECK(near(flat.x,.25f)&&near(flat.y,.25f)); // grey stays grey
}
static void theWavesRunWithTheMapsWater(){
    const auto w=bf::waterWind(waterVec2(3,4));CHECK(near(w.x,.6f));CHECK(near(w.y,.8f));
    const auto still=bf::waterWind(waterVec2(0,0));CHECK(near(still.x*still.x+still.y*still.y,1)); // no direction: a fixed one
}
static void eachMapKeepsItsPalette(){ // hue from its textures, tint from its shallow and deep colours
    const auto hue=waterVec3(.29f,.34f,.32f),shallow=waterVec3(.95f,1,.85f),deep=waterVec3(.5f,.5f,.5f);
    const auto top=waterBodyColour(hue,shallow,deep,6,0);CHECK(near(top.x/top.z,(.29f*.95f)/(.32f*.85f))); // same colour,
    CHECK(luma(top)>1.4f*luma(hue*shallow)); // but brighter: sunlight scattered back up from shallow water
    const auto mid=waterBodyColour(hue,shallow,deep,6,6);CHECK(near(mid.y,.34f*.5f));
    const auto bottom=waterBodyColour(hue,shallow,deep,6,60);CHECK(luma(bottom)<luma(mid));CHECK(bottom.x>=0&&bottom.y>=0&&bottom.z>=0);
}
static void seeThroughAsTheMapSays(){ // the original's depth alpha, per pixel
    CHECK(waterAlpha(-1,3,.1f)==.1f);CHECK(waterAlpha(1.5f,3,.1f)==.5f);CHECK(waterAlpha(9,3,.1f)==1);
    CHECK(waterAlpha(.2f,0,.5f)==1);CHECK(waterAlpha(0,0,.5f)==0);
}
// One shading call with the test's usual map: a teal hue, grey tints, a sun up and to the side.
static float4 shade(float depth,float shore,float4 surface,float2 weather,float pattern,float3 view,float footprint,float alphaDepth=1.5f,float shallowAlpha=.2f){
    const auto hue=waterVec3(.29f,.34f,.32f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.3f,.7f,.5f));
    return waterShade(hue,tint,tint,5,alphaDepth,shallowAlpha,depth,shore,surface,weather,pattern,view,footprint,3.7f,1,sun,
        waterVec3(1,1,1),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f),waterVec4(waterVec3(0,0,0),0));
}
// The reflected sky's picture, made when the map loads: x round the horizon from +z through +x,
// y from overhead (0) down to the horizon (1). The shader reads it where the picture was made.
static void theSkyPictureGoesRoundTheSky(){
    auto uv=waterSkyPictureUV(waterVec3(0,0,1));CHECK(std::fabs(uv.x-.5f)<1e-4f&&std::fabs(uv.y-1)<1e-4f);
    uv=waterSkyPictureUV(waterVec3(1,0,0));CHECK(std::fabs(uv.x-.75f)<1e-4f);
    uv=waterSkyPictureUV(waterVec3(0,1,0));CHECK(uv.y<1e-4f);
    for(float x:{.1f,.37f,.62f,.9f})for(float y:{.05f,.4f,.8f,.97f}){
        const auto d=bf::waterSkyPictureDirection(x,y);const auto back=waterSkyPictureUV(waterVec3(d.x,d.y,d.z));
        CHECK(std::fabs(back.x-x)<1e-4f&&std::fabs(back.y-y)<1e-4f);CHECK(std::fabs(simd::length(d)-1)<1e-4f);
    }
}
static void theSkyPictureHoldsTheSkyItWasMadeFrom(){ // a sky that is red towards +x, green overhead
    const auto picture=bf::makeWaterSkyPicture(64,16,[](simd::float3 d){return simd::float3{d.x>0?d.x:0.f,d.y,0};});
    CHECK(picture.size()==64*16*4);
    auto at=[&](int x,int y,int c){return picture[(size_t(y)*64+x)*4+c];};
    CHECK(at(48,15,0)>230&&at(48,15,1)<40); // the horizon towards +x: red
    CHECK(at(10,0,1)>240);CHECK(at(10,0,3)==255); // overhead: green, and solid
}
// The water reflects the eye's view mirrored in its surface, never below the horizon.
static void theWaterMirrorsTheView(){
    const auto flat=waterNormalAndSea(10,waterVec4(waterVec3(.5f,0,0),0),waterVec2(.5f,.5f),1);
    const auto mirror=waterReflection(flat,waterVec4(waterVec3(.5f,0,0),0),waterVec3(0,.5f,.8660254f));
    CHECK(std::fabs(mirror.x)<1e-4f&&std::fabs(mirror.y-.5f)<1e-4f&&std::fabs(mirror.z+.8660254f)<1e-4f);CHECK(mirror.w>0);
}
// Given the sky's picture there, the water reflects it instead of the fog-to-sky blend.
// Rain on the water: rings spreading where drops land, none without rain, small enough to stay ripples.
static void rainRingsTheWater(){
    float most=0;int rippled=0;
    for(float x=0;x<6;x+=.07f)for(float z=0;z<6;z+=.07f){
        CHECK(waterRainRings(waterVec2(x,z),12.3f,0).x==0);
        const auto s=waterRainRings(waterVec2(x,z),12.3f,1);const float size=std::sqrt(s.x*s.x+s.y*s.y);
        most=std::max(most,size);rippled+=size>.01f;CHECK(size<=.3f);
    }
    CHECK(most>.05f&&rippled>20);
}
static void theWaterReflectsTheSkyPicture(){
    const auto hue=waterVec3(.29f,.34f,.32f),tint=waterVec3(.9f,.9f,.9f),sun=normalize(waterVec3(.3f,.7f,.5f));
    const float3 view=normalize(waterVec3(0,.05f,1));const float4 surface=waterVec4(waterVec3(.5f,0,0),0);
    auto with=[&](float4 picture){return waterShade(hue,tint,tint,5,1.5f,.2f,20,100,surface,waterVec2(.5f,.5f),.3f,view,3,3.7f,1,sun,
        waterVec3(0,0,0),waterVec3(.8f,.8f,.8f),waterVec3(.4f,.4f,.4f),waterVec3(.7f,.7f,.7f),waterVec3(.5f,.6f,.8f),picture);};
    const auto red=with(waterVec4(waterVec3(1,0,0),1)),plain=with(waterVec4(waterVec3(0,0,0),0));
    CHECK(red.x>plain.x+.15f&&red.y<plain.y-.3f); // mostly sky at a glancing view, a little of the water
}
static void shadingStaysInRange(){
    for(int i=0;i<300;++i){
        const auto view=normalize(waterVec3(std::sin(i*.1f),.05f+(i%10)*.1f,std::cos(i*.1f)));
        const float footprint=.002f+(i%7)*.3f;
        const auto c=shade((i%40)*.5f-2,(i%33)*1.f,surfaceAt(waterVec2(i*3.1f,i*1.7f),footprint),waterVec2((i%5)/4.f,(i%3)/2.f),(i%9)/8.f,view,footprint);
        CHECK(std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.z)&&std::isfinite(c.w));
        CHECK(c.x>=0&&c.y>=0&&c.z>=0&&c.w>=0&&c.w<=1);
    }
    const auto flat=waterVec4(waterVec3(0,0,0),0);
    const auto down=shade(.1f,20,flat,waterVec2(.5f,.5f),.5f,waterVec3(0,1,0),.01f);
    CHECK(down.w<.5f); // looking down into shallow water away from the surf, the sand shows through
    const auto clear=shade(1,20,flat,waterVec2(.5f,.5f),.5f,waterVec3(0,1,0),.01f,3);
    CHECK(clear.w>.37f); // a metre deep, even on a map whose water stays clear to 3 m, the water's colour shows
}
static void distantFoamDoesNotFlicker(){ // seen from far out, the foam's pattern evens out in the mipmaps
    float low=1,high=0;
    for(int i=0;i<40;++i){
        const auto xz=waterVec2(i*.9f,i*1.3f);
        const float footprint=40;
        float4 t[4];for(int k=0;k<4;++k)t[k]=bf::sampleTile(waveTile(),waterLayerUV(xz,0,wind,k),std::log2(footprint*256/waterLayerShape(k).z)+waterTileBias());
        const auto c=shade(.3f,1,surfaceAt(xz,footprint),waterVec2(.5f,.5f),waterFoamPattern(t[2],t[3]),normalize(waterVec3(.2f,.05f,1)),footprint);
        low=std::min(low,c.w);high=std::max(high,c.w);
    }
    CHECK(high-low<.2f);
}
static void aboveDryGroundTheMapDecides(){ // a map whose water fades out at the edge keeps doing so
    const auto c=shade(-.5f,0,surfaceAt(waterVec2(3,4),.01f),waterVec2(.5f,.5f),.5f,normalize(waterVec3(0,.1f,1)),.01f,1.5f,0);
    CHECK(c.w<.05f);
}
static void farAwayTheDetailBecomesRoughness(){ // smaller waves leave the drawn slope and join the unseen variance
    float nearSlope=0,farSlope=0,nearUnseen=0,farUnseen=0;
    for(int i=0;i<200;++i){
        const auto p=waterVec2(i*7.3f,i*-3.1f);
        const auto a=surfaceAt(p,.02f),b=surfaceAt(p,30);
        nearSlope+=a.y*a.y+a.z*a.z;farSlope+=b.y*b.y+b.z*b.z;nearUnseen+=a.w;farUnseen+=b.w;
    }
    CHECK(farSlope<.2f*nearSlope);CHECK(farUnseen>5*nearUnseen);
    CHECK(near((farSlope+farUnseen)/200,(nearSlope+nearUnseen)/200,.006f)); // the same roughness in all, only drawn or not
}
static void farAwayTheSwellIsSoft(){ // seen low over the sea, a few hundred metres out: no bright stripes
    float low=1,high=0;
    for(int i=0;i<300;++i){
        const auto c=shade(30,32,surfaceAt(waterVec2(500+.37f*i,300+1.9f*i),2.5f),waterVec2(.5f,.5f),.5f,normalize(waterVec3(.3f,.1f,-1)),2.5f);
        low=std::min(low,luma(waterVec3(c.x,c.y,c.z)));high=std::max(high,luma(waterVec3(c.x,c.y,c.z)));
    }
    CHECK(high-low<.2f);
}
// How well the slopes at 256 places spread over 750 m match the same places moved by 60 to
// 300 m (1 is a perfect repeat). A handful of straight waves repeats almost exactly, which shows as
// one lattice across the whole sea.
static float bestRepeat(float footprint){
    float2 at[256],here[256];
    for(int i=0;i<256;++i){
        at[i]=waterVec2(47.f*(i%16)+3.1f*(i/16),47.f*(i/16)-2.3f*(i%16));const auto s=surfaceAt(at[i],footprint);here[i]=waterVec2(s.y,s.z);
    }
    float best=0;
    for(float sx=-300;sx<=300;sx+=10)for(float sz=-300;sz<=300;sz+=10){
        if(sx*sx+sz*sz<60*60)continue;
        float both=0,first=0,second=0;
        for(int i=0;i<256;++i){
            const auto s=surfaceAt(waterVec2(at[i].x+sx,at[i].y+sz),footprint);const auto moved=waterVec2(s.y,s.z);
            both+=dot(here[i],moved);first+=dot(here[i],here[i]);second+=dot(moved,moved);
        }
        best=std::max(best,both/std::sqrt(first*second+1e-20f));
    }
    return best;
}
static void theSeaDoesNotRepeat(){ // close by and far away, where only the longer waves are left
    CHECK(bestRepeat(.05f)<.5f);CHECK(bestRepeat(1.5f)<.5f);
}
// The same within a 64 m patch: how well the slopes at 256 places match the same places moved by
// 10 to 50 m. Two or three waves crossing would make a small lattice of bright spots there.
static float bestRepeatNearby(float2 corner,float footprint){
    float2 here[256];
    for(int i=0;i<256;++i){const auto s=surfaceAt(waterVec2(corner.x+4.f*(i%16),corner.y+4.f*(i/16)),footprint);here[i]=waterVec2(s.y,s.z);}
    float best=0;
    for(float sx=-50;sx<=50;sx+=4)for(float sz=-50;sz<=50;sz+=4){
        if(sx*sx+sz*sz<10*10)continue;
        float both=0,first=0,second=0;
        for(int i=0;i<256;++i){
            const auto s=surfaceAt(waterVec2(corner.x+4.f*(i%16)+sx,corner.y+4.f*(i/16)+sz),footprint);const auto moved=waterVec2(s.y,s.z);
            both+=dot(here[i],moved);first+=dot(here[i],here[i]);second+=dot(moved,moved);
        }
        best=std::max(best,both/std::sqrt(first*second+1e-20f));
    }
    return best;
}
static void noPatchOfSeaRepeatsItself(){ // close by, and a few hundred metres out
    for(int patch=0;patch<2;++patch){
        const auto corner=waterVec2(137.f*patch-300,91.f*patch+40);
        CHECK(bestRepeatNearby(corner,.05f)<.5f);CHECK(bestRepeatNearby(corner,1)<.5f);
    }
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theTileRepeatsSeamlessly);
    RUN(theTileSlopeIsItsHeightsRateOfChange);
    RUN(theTileMipmapsKeepTheSlopeTooSmallToDraw);
    RUN(theTileReadsBackAsWritten);
    RUN(eachLayerTurnsWithTheWind);
    RUN(theWeatherTileIsSmoothAndSeamless);
    RUN(reflectionGrowsTowardsTheHorizon);
    RUN(foamOnlyAtTheShore);
    RUN(theSkyIsItsPicturesAverageColour);
    RUN(theWavesRunWithTheMapsWater);
    RUN(theHueIsTheTexturesColourMadeRicher);
    RUN(eachMapKeepsItsPalette);
    RUN(seeThroughAsTheMapSays);
    RUN(shadingStaysInRange);
    RUN(distantFoamDoesNotFlicker);
    RUN(aboveDryGroundTheMapDecides);
    RUN(farAwayTheDetailBecomesRoughness);
    RUN(farAwayTheSwellIsSoft);
    RUN(theSeaDoesNotRepeat);
    RUN(noPatchOfSeaRepeatsItself);
    RUN(theSkyPictureGoesRoundTheSky);
    RUN(theSkyPictureHoldsTheSkyItWasMadeFrom);
    RUN(theWaterMirrorsTheView);
    RUN(theWaterReflectsTheSkyPicture);
    RUN(rainRingsTheWater);
    std::cout<<"25 water tests passed"<<std::endl;
}
