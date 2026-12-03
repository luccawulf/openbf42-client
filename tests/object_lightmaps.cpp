// SPDX-License-Identifier: GPL-3.0-or-later
// Runs on any machine: g++ -std=c++17 -Isrc tests/object_lightmaps.cpp
#include "object_lightmaps.hpp"
#include <cstdlib>
#include <iostream>

using namespace bf;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static std::vector<uint8_t> targa(int width,int height,uint8_t descriptor){ // indexed, 8 bits, with a 24-bit palette
    std::vector<uint8_t> b(18+768+size_t(width)*height);b[1]=1;b[2]=1;b[6]=1;b[7]=24;
    b[12]=uint8_t(width);b[13]=uint8_t(width>>8);b[14]=uint8_t(height);b[15]=uint8_t(height>>8);b[16]=8;b[17]=descriptor;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)b[18+768+size_t(y)*width+x]=uint8_t(y*10+x);
    return b;
}
static void filesAreNamedAfterTheModelAndItsPlace(){ // coordinates lose their fraction
    CHECK(objectLightmapFile("bf1942/levels/el_alamein/","Afr_House1_Ste_Closed_m1",1416.9f,39.2f,1851.5f)==
        "bf1942/levels/el_alamein/objectlightmaps/afr_house1_ste_closed_m1_1416-39-1851.tga");
    CHECK(objectLightmapFile("a/","b",-.7f,-3.9f,0)=="a/objectlightmaps/b_0--3-0.tga");
}
static void rowsComeOutTopFirst(){
    auto up=decodeObjectLightmap(targa(4,2,8),4);CHECK(up.size()==16);CHECK(up[0]==10);CHECK(up[3]==13);CHECK(up[15]==3);
    auto down=decodeObjectLightmap(targa(4,2,32),4);CHECK(down[0]==0);CHECK(down[15]==13);
}
static void smallerMapsFillTheLayer(){
    const auto map=decodeObjectLightmap(targa(2,2,32),4);CHECK(map[0]==0);CHECK(map[1]==0);CHECK(map[2]==1);CHECK(map[15]==11);
}
static void brokenFilesAreSkipped(){
    CHECK(decodeObjectLightmap({},4).empty());auto b=targa(4,4,8);b.pop_back();CHECK(decodeObjectLightmap(b,4).empty());
    b=targa(4,4,8);b[2]=2;CHECK(decodeObjectLightmap(b,4).empty());b=targa(0,4,8);CHECK(decodeObjectLightmap(b,4).empty());
}
static void palettesOfBothKindsAndNone(){
    std::vector<uint8_t> pal(24+1024);pal[24+4*255]=240;pal[24+4*255+1]=228;pal[24+4*255+2]=186;
    auto p=decodeLightmapPalette(pal,true);CHECK(p[255*4]==240&&p[255*4+1]==228&&p[255*4+2]==186&&p[255*4+3]==255);
    std::vector<uint8_t> act(768);act[3*7+1]=9;p=decodeLightmapPalette(act,false);CHECK(p[7*4+1]==9);
    CHECK(decodeLightmapPalette({1,2,3},true).empty());
}
static void aLayerAndItsCoordinateShareOneNumber(){
    for(const int layer:{0,1,243})for(const float u:{0.f,.0098f,.5f,.9902f,1.f}){
        const float packed=packLightmap(layer,u);const float found=std::floor(packed*.5f);
        CHECK(int(found)-1==layer);CHECK(std::fabs(packed-found*2-.5f-u)<1e-3f);
        for(const float edge:{-.4f,.4f})CHECK(int(std::floor((packed+edge)*.5f))-1==layer); // edges drawn with antialiasing reach a little further
    }
    CHECK(packLightmap(3,7)<=9.5f&&packLightmap(3,-7)>=8.5f);CHECK(packLightmap(-1,.5f)==0);
    CHECK(lightmapRow(3,.25f)==.25f);CHECK(lightmapRow(-1,.25f)==0); // other shaders read both numbers as terrain detail
}

int main(){
#define RUN(test) current=#test;test()
    RUN(filesAreNamedAfterTheModelAndItsPlace);
    RUN(rowsComeOutTopFirst);
    RUN(smallerMapsFillTheLayer);
    RUN(brokenFilesAreSkipped);
    RUN(palettesOfBothKindsAndNone);
    RUN(aLayerAndItsCoordinateShareOneNumber);
    std::cout<<"6 lightmap tests passed"<<std::endl;
}
