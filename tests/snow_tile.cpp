// SPDX-License-Identifier: GPL-3.0-or-later
// The snow's unevenness and the rough air. Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/snow_tile.cpp on a Mac.
#include "rough_air.hpp"
#include "snow_tile.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static void theTileRepeatsWithoutASeam(){
    const int n=128;const auto t=snowTile(n);auto at=[&](int x,int y,int c){return int(t[(size_t((y+n)%n)*n+size_t((x+n)%n))*2+size_t(c)]);};
    for(int c=0;c<2;++c){
        double inside=0,seam=0;for(int y=0;y<n;++y){for(int x=1;x<n;++x)inside+=std::abs(at(x,y,c)-at(x-1,y,c));seam+=std::abs(at(0,y,c)-at(n-1,y,c));}
        CHECK(seam/n<2*inside/(n*(n-1.)));
    }
}
static void everyDepthCoversItsShare(){
    const auto t=snowTile(128);size_t low=0,high=0;for(size_t i=0;i<t.size();i+=2){low+=t[i]<64;high+=t[i]>=192;}
    CHECK(low>3700&&low<4500&&high>3700&&high<4500); // a quarter each of 16384
}
static void calmAirLeavesThePlaneAlone(){
    CHECK(roughAirBump(12.5,0).pitch==0&&roughAirBump(12.5,.02f).roll==0);
    CHECK(airRoughness(0,weatherLook(Weather::Clear))==0&&airRoughness(0,weatherLook(Weather::Rain))<.1f);
    CHECK(airRoughness(1,weatherLook(Weather::Clear))==1&&airRoughness(0,weatherLook(Weather::Storm))>.2f);
}
static void cloudsShakeItWithoutThrowingIt(){
    float most=0;double drift=0;int bumps=0;bool in=false;
    for(int i=0;i<60*300;++i){
        const auto b=roughAirBump(i/60.,1);CHECK(std::fabs(b.pitch)<=.27f&&std::fabs(b.roll)<=.22f);most=std::max(most,std::fabs(b.pitch));drift+=b.pitch;
        const bool now=std::fabs(b.pitch)>.1f;bumps+=now&&!in;in=now;
    }
    CHECK(most>.15f);CHECK(std::fabs(drift/18000)<.01);CHECK(bumps>60&&bumps<400); // five minutes
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theTileRepeatsWithoutASeam);
    RUN(everyDepthCoversItsShare);
    RUN(calmAirLeavesThePlaneAlone);
    RUN(cloudsShakeItWithoutThrowingIt);
    std::cout<<"snow tile tests passed"<<std::endl;
}
