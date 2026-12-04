// SPDX-License-Identifier: GPL-3.0-or-later
// The cloud field the app builds from a map's cloud picture, with the look the user chose.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/cloud_field.cpp on a Mac.
#include "cloud_field.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static bf::MapCloudLayer wakeLayer(){bf::MapCloudLayer l;l.height=3500;l.tiling=8;l.speed[0]=-.03f;l.speed[1]=.015f;return l;}
static std::vector<float> onePatch(){std::vector<float> a(256*256,0.f);for(int y=100;y<140;++y)for(int x=100;x<140;++x)a[y*256+x]=1;return a;}
static const auto field=bf::CloudField::make(onePatch(),256,wakeLayer(),16); // small noise keeps the test quick
static float atTexel(float px){return px/256*field.tile;}
static void theChosenNumbers(){CHECK(near(field.tile,10500,.5f));CHECK(near(field.bottom(),3225));CHECK(near(field.top(),4600));
    CHECK(near(field.driftX,-12));CHECK(near(field.driftZ,6));}
static void noCloudOutsideTheSlab(){const float c=atTexel(120);
    CHECK(field.densityAt(c,3200,c,0)==0);CHECK(field.densityAt(c,4601,c,0)==0);}
static void aPatchMakesACloud(){const float c=atTexel(120);auto open=field;open.clearShare=0;float most=0; // no clear stretch over it by chance
    for(float y=3300;y<4500;y+=25){for(float d=-200;d<=200;d+=100)most=std::max(most,open.densityAt(c+d,y,c-d,0));}
    CHECK(most>0);}
static void farFromThePatchThereIsNone(){const float f=atTexel(10);for(float y=3250;y<4600;y+=50)CHECK(field.densityAt(f,y,f,0)==0);}
static void theCloudsDrift(){const float c=atTexel(120);
    for(float y=3400;y<4400;y+=200)CHECK(near(field.densityAt(c,y,c,100),field.densityAt(c+12*100,y,c-6*100,0),1e-4f));}
static void theBufferFollowsTheScreen(){auto s=bf::cloudBuffer(2796,1290,true);CHECK(s.width==1398&&s.height==645&&s.steps==48);
    s=bf::cloudBuffer(2224,1668,false);CHECK(s.width==556&&s.height==417&&s.steps==32);s=bf::cloudBuffer(3,3,false);CHECK(s.width==1&&s.height==1);}
static void fogInsideACloud(){const bf::CloudFogValues map{75,450,.7f,.7f,.8f};const float white[3]={.9f,.9f,.9f};
    auto f=bf::fogInsideCloud(map,0,white);CHECK(f.start==75&&f.end==450&&f.r==.7f);
    f=bf::fogInsideCloud(map,1,white);CHECK(f.start==0&&f.end<=60&&near(f.r,.9f));
    f=bf::fogInsideCloud({0,40,0,0,0},1,white);CHECK(f.end<=40);
    const float half=bf::fogInsideCloud(map,.5f,white).end;CHECK(half<450&&half>60);}
static void aLargePictureIsShrunkFirst(){ // an HD cloud picture: the hills are made at 256, where the look was tuned
    std::vector<float> a(512*512,0.f);for(int y=200;y<280;++y)for(int x=200;x<280;++x)a[y*512+x]=1;
    const auto big=bf::CloudField::make(a,512,wakeLayer(),16);
    CHECK(big.pictureSize==256);CHECK(big.hills.size()==256*256);
    for(int i=0;i<256;++i)CHECK(near(big.hills[size_t(120)*256+i],field.hills[size_t(120)*256+i],.02f)); // the same patch at 256 gives the same hills
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theChosenNumbers);
    RUN(noCloudOutsideTheSlab);
    RUN(aPatchMakesACloud);
    RUN(farFromThePatchThereIsNone);
    RUN(theCloudsDrift);
    RUN(theBufferFollowsTheScreen);
    RUN(fogInsideACloud);
    RUN(aLargePictureIsShrunkFirst);
    std::cout<<"cloud field tests passed"<<std::endl;
}
