// SPDX-License-Identifier: GPL-3.0-or-later
// The cloud field the app builds from a map's cloud picture, with the look the user chose, fitted
// under the map's flight ceiling.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/cloud_field.cpp on a Mac.
#include "cloud_field.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>

static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-3f){return std::fabs(a-b)<by;}

static bf::MapCloudLayer wakeLayer(){bf::MapCloudLayer l;l.height=3500;l.tiling=8;l.speed[0]=-.03f;l.speed[1]=.015f;return l;}
static std::vector<float> onePatch(){std::vector<float> a(256*256,0.f);for(int y=100;y<140;++y)for(int x=100;x<140;++x)a[y*256+x]=1;return a;}
static const auto field=bf::CloudField::make(onePatch(),256,wakeLayer(),1000,{},16); // small noise keeps the test quick
static const float k=300.f/1375; // the layer's thickness over the approved one
// Places in the field, from its hills: they are laid out again over a square several pictures wide.
static std::pair<float,float> where(const bf::CloudField& f,int i,int j){return {(i+.5f)/f.hillsSize*f.hillsPeriod,(j+.5f)/f.hillsSize*f.hillsPeriod};}
static float hillAtTexel(const bf::CloudField& f,int i,int j){i=(i%f.hillsSize+f.hillsSize)%f.hillsSize;j=(j%f.hillsSize+f.hillsSize)%f.hillsSize;return f.hills[size_t(j)*f.hillsSize+i];}
static std::pair<float,float> peak(const bf::CloudField& f){
    size_t best=0;for(size_t k=0;k<f.hills.size();++k)if(f.hills[k]>f.hills[best])best=k;
    return where(f,int(best%f.hillsSize),int(best/f.hillsSize));
}
static std::pair<float,float> clearOfHills(const bf::CloudField& f){ // no hill within 16 texels
    for(int j=0;j<f.hillsSize;j+=8)for(int i=0;i<f.hillsSize;i+=8){
        bool clear=true;for(int y=-16;y<=16&&clear;++y)for(int x=-16;x<=16&&clear;++x)clear=hillAtTexel(f,i+x,j+y)<=0;
        if(clear)return where(f,i,j);
    }
    return {-1,-1};
}
static void theLayerSitsUnderTheCeiling(){ // 40% to 70% of the game's 1,000 m, every size scaled with it
    CHECK(near(field.bottom(),400));CHECK(near(field.top(),700));CHECK(near(field.scale,k));
    CHECK(near(field.tile,10500*k,.5f));CHECK(near(field.driftX,-12*k));CHECK(near(field.driftZ,6*k));
    CHECK(near(field.extinction,.015f/k,1e-4f));CHECK(near(field.fadeStart,10000*k,.5f));CHECK(near(field.fadeEnd,60000*k,.5f));
    CHECK(near(field.shapePeriod,2214*k,.1f));CHECK(near(field.detailPeriod,474*k,.1f));
    CHECK(near(field.hillsPeriod,field.tile*4,.5f));CHECK(field.hillsSize==1024&&field.hills.size()==size_t(1024)*1024);
}
static void aLowCeilingScalesTheClouds(){
    const auto low=bf::CloudField::make(onePatch(),256,wakeLayer(),500,{},16);const float lk=150.f/1375;
    CHECK(near(low.bottom(),200));CHECK(near(low.top(),350));CHECK(near(low.tile,10500*lk,.5f));
    const auto none=bf::CloudField::make(onePatch(),256,wakeLayer(),0,{},16); // nonsense: the game's own ceiling
    CHECK(near(none.bottom(),400));CHECK(near(none.top(),700));
}
static void aModsLayerKeepsItsOwnHeights(){ // Desert Combat Neo's Wake names a base and a top (OpenBF42 248)
    const auto f=bf::CloudField::between(onePatch(),256,8,{-.03f,.015f},180,420,{},16);const float s=240.f/1375;
    CHECK(near(f.bottom(),180));CHECK(near(f.top(),420));CHECK(near(f.scale,s));CHECK(near(f.extinction,.015f/s,1e-4f));
    CHECK(near(f.tile,12*300/8.f,.5f));CHECK(near(f.hillsPeriod,f.tile*4,.5f)); // as its flat layer has it, at the middle
    CHECK(near(f.driftX,.03f*f.tile));CHECK(near(f.driftZ,-.015f*f.tile));
    const auto [x,z]=peak(f);float most=0;for(int i=1;i<10;++i)most=std::max(most,f.densityAt(x,180+24.f*i,z,0));CHECK(most>0);
}
static void aModsNonsenseMakesNoClouds(){
    CHECK(bf::CloudField::between(onePatch(),256,8,{0,0},420,180,{},16).hills.empty());CHECK(bf::CloudField::between(onePatch(),256,0,{0,0},180,420,{},16).hills.empty());
    CHECK(bf::CloudField::between(onePatch(),256,8,{0,0},NAN,420,{},16).hills.empty());
}
static void theMapsCloudHeightNoLongerMatters(){ // the picture's tile follows the ceiling, not the 3,500 m it names
    auto high=wakeLayer();high.height=9000;
    CHECK(near(bf::CloudField::make(onePatch(),256,high,1000,{},16).tile,field.tile,.5f));
}
static void noCloudOutsideTheSlab(){const auto [x,z]=peak(field);CHECK(field.densityAt(x,390,z,0)==0);CHECK(field.densityAt(x,701,z,0)==0);}
static void aPatchMakesACloud(){const auto [x,z]=peak(field);auto open=field;open.clearShare=0;float most=0; // no clear stretch over it by chance
    for(float y=410;y<690;y+=6){for(float d=-40;d<=40;d+=20)most=std::max(most,open.densityAt(x+d,y,z-d,0));}
    CHECK(most>0);}
static void farFromThePatchThereIsNone(){const auto [x,z]=clearOfHills(field);CHECK(x>=0);for(float y=405;y<700;y+=10)CHECK(field.densityAt(x,y,z,0)==0);}
static void theCloudsDrift(){const auto [x,z]=peak(field);
    for(float y=420;y<690;y+=40)CHECK(near(field.densityAt(x,y,z,100),field.densityAt(x+12*k*100,y,z-6*k*100,0),1e-4f));}
static void wakesCoverIsTheApprovedAmount(){const auto a=bf::cloudAmount(.45f);CHECK(near(a.clearShare,.3f));CHECK(near(a.grow,10));CHECK(a.fill==0);
    const bf::CloudAmount d;CHECK(near(d.clearShare,.3f)&&near(d.grow,10)&&d.fill==0);} // the default is the same
static void moreCoverMeansMoreCloud(){
    const auto more=bf::cloudAmount(.7f),less=bf::cloudAmount(.1f);
    CHECK(more.clearShare<.3f&&more.grow>10&&more.fill>0);CHECK(less.clearShare>.3f&&less.grow<10&&less.fill==0);
    CHECK(bf::cloudAmount(0).clearShare<=.85f&&bf::cloudAmount(0).grow>=4);CHECK(bf::cloudAmount(1).fill==1&&bf::cloudAmount(1).grow<=30);
}
static void aFillMakesCloudBetweenPatches(){ // an overcast map: cloud where the picture has none
    auto overcast=bf::CloudField::make(onePatch(),256,wakeLayer(),1000,bf::cloudAmount(1),16);overcast.clearShare=0;
    const auto [f,g]=clearOfHills(overcast);CHECK(f>=0);float most=0;
    for(float x=0;x<overcast.fillPeriod;x+=overcast.fillPeriod/23)for(float y=420;y<690;y+=30)most=std::max(most,overcast.densityAt(f+x,y,g,0));
    CHECK(most>0);
}
static void theBufferFollowsTheScreen(){auto s=bf::cloudBuffer(2796,1290);CHECK(s.width==699&&s.height==322&&s.steps==32); // the iPhone 15 Pro Max too (0.19.0)
    s=bf::cloudBuffer(2388,1668);CHECK(s.width==597&&s.height==417&&s.steps==32); // the Vision Pro's M2 could not hold the half-size ones
    s=bf::cloudBuffer(3,3);CHECK(s.width==1&&s.height==1);}
// 0.19.1: the steps follow the last measured cloud pass: fewer (2 a frame, never below 24) while it takes over
// 9 ms, back up (2 a frame, to the full 32) once it is under 6 ms, held in between and with no new measurement.
static void theStepsFollowTheCloudsCost(){
    CHECK(bf::cloudStepsAfter(32,4.f,32)==32);  // cheap: the full count
    CHECK(bf::cloudStepsAfter(32,12.f,32)==30); // slow: two fewer
    CHECK(bf::cloudStepsAfter(25,20.f,32)==24); // never below 24
    CHECK(bf::cloudStepsAfter(24,20.f,32)==24);
    CHECK(bf::cloudStepsAfter(28,7.5f,32)==28); // in between: held
    CHECK(bf::cloudStepsAfter(26,3.f,32)==28);  // cheap again: two more
    CHECK(bf::cloudStepsAfter(31,3.f,32)==32);  // never above the full count
    CHECK(bf::cloudStepsAfter(28,-1.f,32)==28); // no new measurement: held
}
// 0.27.1: still slow at the fewest steps, they are drawn coarser, and finer again after three quick seconds.
static void thePictureFollowsTheCloudsCost(){
    bf::CloudPace p;for(int i=0;i<7;++i)p.after(24,50.f,32);CHECK(p.divisor==4);p.after(24,50.f,32);CHECK(p.divisor==6);
    for(int i=0;i<8;++i)p.after(24,20.f,32);CHECK(p.divisor==8);for(int i=0;i<40;++i)p.after(24,20.f,32);CHECK(p.divisor==8);
    for(int i=0;i<179;++i)p.after(32,2.f,32);CHECK(p.divisor==8);p.after(32,-1.f,32);p.after(32,2.f,32);CHECK(p.divisor==6);
    for(int i=0;i<400;++i)p.after(32,5.f,32);CHECK(p.divisor==6);for(int i=0;i<400;++i)p.after(32,2.f,32);CHECK(p.divisor==4);
    for(int i=0;i<100;++i)p.after(30,50.f,32);CHECK(p.divisor==4); // the steps go first
    const auto s=bf::cloudBuffer(2388,1668,8);CHECK(s.width==298&&s.height==208);
}
static void fogInsideACloud(){const bf::CloudFogValues map{75,450,.7f,.7f,.8f};const float white[3]={.9f,.9f,.9f};
    auto f=bf::fogInsideCloud(map,0,white);CHECK(f.start==75&&f.end==450&&f.r==.7f);
    f=bf::fogInsideCloud(map,1,white);CHECK(f.start==0&&f.end<=60&&near(f.r,.9f));
    f=bf::fogInsideCloud({0,40,0,0,0},1,white);CHECK(f.end<=40);
    const float half=bf::fogInsideCloud(map,.5f,white).end;CHECK(half<450&&half>60);}
static void aLargePictureIsShrunkFirst(){ // an HD cloud picture: the hills are made at 256, where the look was tuned
    std::vector<float> a(512*512,0.f);for(int y=200;y<280;++y)for(int x=200;x<280;++x)a[y*512+x]=1;
    const auto big=bf::CloudField::make(a,512,wakeLayer(),1000,{},16);
    CHECK(big.pictureSize==256);CHECK(big.hillsSize==1024);
    for(int i=0;i<1024;++i)CHECK(near(big.hills[size_t(480)*1024+i],field.hills[size_t(480)*1024+i],.02f)); // the same patch at 256 gives the same hills
}
// The picture repeats every tile: read as it is, the same clouds would line up picture after picture.
// Laid out again, the patch lands in different places (or turned) from one picture to the next.
static void theCloudsDontLineUpPictureAfterPicture(){
    const float first=hillAtTexel(field,120,120);int differ=0;
    for(int j=0;j<4;++j)for(int i=0;i<4;++i)if(std::fabs(hillAtTexel(field,120+256*i,120+256*j)-first)>.1f)++differ;
    CHECK(differ>=4);
}
// The square they are laid out over still tiles, without a seam where it meets the next copy.
static void theLayoutTilesWithoutASeam(){
    const int n=field.hillsSize;float inside=0,seam=0;
    for(int j=0;j<n;j+=3)for(int i=0;i+1<n;++i)inside=std::max(inside,std::fabs(hillAtTexel(field,i+1,j)-hillAtTexel(field,i,j)));
    for(int j=0;j<n;++j)seam=std::max({seam,std::fabs(hillAtTexel(field,0,j)-hillAtTexel(field,n-1,j)),std::fabs(hillAtTexel(field,j,0)-hillAtTexel(field,j,n-1))});
    CHECK(seam<=inside*1.5f+1e-3f);
}
// About as much cloud as the picture has: the layout moves the clouds, it doesn't add or take away.
static void theLayoutKeepsTheAmountOfCloud(){
    const auto plain=cloudHills(onePatch(),256,13,10);double a=0,b=0;
    for(float h:plain){a+=h;}
    for(float h:field.hills){b+=h;}
    a/=plain.size();b/=field.hills.size();
    CHECK(b>a*.8&&b<a*1.2);
}
// Planes through the clouds: each plane's path kept every half second, and the pieces of it in the
// cloud layer handed to the march to carve holes, nearest the eye first.
static void aPlanesPathThroughTheLayerCarvesAHole(){
    bf::CloudWakes wakes;
    for(int i=0;i<=40;++i)wakes.add(7,simd::float3{float(i)*20,550,0},i*.25); // 10 s at 80 m/s through the layer
    const auto pieces=wakes.segments(10,400,700,simd::float3{0,500,0},16);
    CHECK(!pieces.empty()&&pieces.size()<=16);
    for(const auto& p:pieces){CHECK(p.a.y==550&&p.b.y==550);CHECK(p.radius>=12&&p.strength>0&&p.strength<=1);}
    CHECK(simd::length(pieces.front().a)<=simd::length(pieces.back().a)); // nearest first
    const auto none=wakes.segments(10,800,900,simd::float3{0,500,0},16);CHECK(none.empty()); // not in that layer
}
static void aHoleWidensThenCloses(){
    CHECK(bf::cloudWakeRadius(0)==12);CHECK(bf::cloudWakeRadius(10)>bf::cloudWakeRadius(1));
    CHECK(bf::cloudWakeStrength(5)==1);CHECK(bf::cloudWakeStrength(30)>0&&bf::cloudWakeStrength(30)<1);CHECK(bf::cloudWakeStrength(46)==0);
    bf::CloudWakes wakes;wakes.add(1,simd::float3{0,550,0},0);wakes.add(1,simd::float3{40,550,0},.5);
    CHECK(wakes.segments(60,400,700,simd::float3{0,500,0},16).empty()); // closed after 45 s
    wakes.forget(60);CHECK(wakes.trails()==0);
}
// The piece a plane is flying along now isn't cut yet: the plane's own camera would see every ray
// pass it, and the hole opens a moment behind it anyway.
// The hole opens half a second behind the plane (0.16.0, the user: "delayed by half a second"), over a
// quarter of a second rather than all at once.
static void theNewestPieceWaits(){
    bf::CloudWakes wakes;wakes.add(3,simd::float3{0,550,0},0);wakes.add(3,simd::float3{40,550,0},.5);
    CHECK(wakes.segments(.9,400,700,simd::float3{0,550,0},16).empty()); // 0.4 s behind: not yet
    const auto opening=wakes.segments(1.1,400,700,simd::float3{0,550,0},16);CHECK(opening.size()==1);
    CHECK(opening.front().strength>0&&opening.front().strength<1);
    const auto open=wakes.segments(1.5,400,700,simd::float3{0,550,0},16);CHECK(open.size()==1&&open.front().strength==1);
    CHECK(bf::cloudWakeStrength(.4)==0&&bf::cloudWakeStrength(.6)>0&&bf::cloudWakeStrength(.6)<1&&bf::cloudWakeStrength(.8)==1);
}
static void manyPlanesKeepTheNearest(){
    bf::CloudWakes wakes;
    for(uint64_t plane=0;plane<6;++plane)for(int i=0;i<=20;++i)wakes.add(plane,simd::float3{float(i)*20,550,float(plane)*500},i*.5);
    const auto pieces=wakes.segments(10,400,700,simd::float3{0,550,0},16);
    CHECK(pieces.size()==16);for(const auto& p:pieces)CHECK(p.a.z<1);   // all from the plane nearest the eye
}
// The running picture keeps most of the last frames, inside the layer too: the clouds are found
// where the last camera saw them, so moving near them no longer means throwing the picture away.
static void theRunningPictureKeepsMostOfTheLastFrames(){
    CHECK(bf::VolumetricCloudLook::historyShare<=.1f); // the same inside the layer and outside it, so nothing changes at its edges
}
// Each frame's rays are moved within their pixel, over eight frames covering it evenly, so the
// small cloud picture builds up finer detail instead of its edges crawling.
static void theRaysMoveAcrossTheirPixelEvenly(){
    std::vector<float> xs,ys;
    for(uint32_t frame=0;frame<8;++frame){const auto o=bf::cloudSubPixelOffset(frame);CHECK(o[0]>=-.5f&&o[0]<.5f&&o[1]>=-.5f&&o[1]<.5f);xs.push_back(o[0]);ys.push_back(o[1]);}
    std::sort(xs.begin(),xs.end());std::sort(ys.begin(),ys.end());
    for(size_t i=1;i<8;++i){CHECK(xs[i]-xs[i-1]<=.13f);CHECK(ys[i]-ys[i-1]<=.26f);}
    CHECK(bf::cloudSubPixelOffset(3)==bf::cloudSubPixelOffset(11)); // eight frames, then again
}
// Inside a cloud the view is the cloud's own white, whatever colour the map's fog is (a desert's beige).
static float luma(const float c[3]){return .2126f*c[0]+.7152f*c[1]+.0722f*c[2];}
static void theInsideOfACloudIsWhiteNotTheMapsFog(){
    const float lit[3]={.74f,.70f,.61f},sun[3]={1,1,1};
    const auto c=bf::cloudInsideColour(lit,sun);
    CHECK(near(c[0],c[1],.01f)&&near(c[1],c[2],.01f));CHECK(near(luma(c.data()),luma(lit),.01f));
}
static void aLowSunStillWarmsTheInside(){ // a sunset map's clouds glow warm, though less than its sun
    const float lit[3]={.6f,.6f,.6f},sun[3]={1,.7f,.4f};
    const auto c=bf::cloudInsideColour(lit,sun);
    CHECK(c[0]>c[2]);CHECK(c[0]/c[2]<1/.4f);CHECK(near(luma(c.data()),luma(lit),.01f));
}
// A respawn or a new view puts the camera somewhere else: the clouds start afresh instead of
// blending in the old ones. A fast plane's move from one frame to the next is not a jump.
static void aJumpingCameraStartsTheCloudsAfresh(){
    CHECK(!bf::cloudCameraJumped(7));CHECK(bf::cloudCameraJumped(500));
}
// The clouds are never drawn in front of the room around the camera: the cockpit, and the player's
// own plane seen from behind, a bomber's too.
static void theCloudsKeepClearOfYourOwnVehicle(){
    CHECK(bf::cloudClearAround(0)>=30);CHECK(bf::cloudClearAround(10)==bf::cloudClearAround(0));CHECK(bf::cloudClearAround(75)==75);
}
// Flying back through a hole: the fog of the cloud you're in clears there too (0.15.0), but not in
// the piece you fly along now, so flying into a cloud still fills the view.
static void aHoleClearsTheCloudAroundYou(){
    bf::CloudWakes wakes;wakes.add(3,simd::float3{0,550,0},0);wakes.add(3,simd::float3{40,550,0},.5);wakes.add(3,simd::float3{80,550,0},1);
    CHECK(wakes.cutAt(simd::float3{20,550,0},3)<.01f);CHECK(wakes.cutAt(simd::float3{20,550,200},3)==1);
    CHECK(wakes.cutAt(simd::float3{20,550,0},.9)==1); // nothing yet half a second behind
}
int main(){
#define RUN(test) current=#test;test()
    RUN(theLayerSitsUnderTheCeiling);
    RUN(aLowCeilingScalesTheClouds);
    RUN(aModsLayerKeepsItsOwnHeights);
    RUN(aModsNonsenseMakesNoClouds);
    RUN(theMapsCloudHeightNoLongerMatters);
    RUN(noCloudOutsideTheSlab);
    RUN(aPatchMakesACloud);
    RUN(farFromThePatchThereIsNone);
    RUN(theCloudsDrift);
    RUN(wakesCoverIsTheApprovedAmount);
    RUN(moreCoverMeansMoreCloud);
    RUN(aFillMakesCloudBetweenPatches);
    RUN(theBufferFollowsTheScreen);
    RUN(theStepsFollowTheCloudsCost);
    RUN(thePictureFollowsTheCloudsCost);
    RUN(fogInsideACloud);
    RUN(aLargePictureIsShrunkFirst);
    RUN(theRunningPictureKeepsMostOfTheLastFrames);
    RUN(aPlanesPathThroughTheLayerCarvesAHole);
    RUN(aHoleWidensThenCloses);
    RUN(manyPlanesKeepTheNearest);
    RUN(theNewestPieceWaits);
    RUN(aHoleClearsTheCloudAroundYou);
    RUN(theRaysMoveAcrossTheirPixelEvenly);
    RUN(theCloudsDontLineUpPictureAfterPicture);
    RUN(theLayoutTilesWithoutASeam);
    RUN(theLayoutKeepsTheAmountOfCloud);
    RUN(theInsideOfACloudIsWhiteNotTheMapsFog);
    RUN(aLowSunStillWarmsTheInside);
    RUN(theCloudsKeepClearOfYourOwnVehicle);
    RUN(aJumpingCameraStartsTheCloudsAfresh);
    std::cout<<"cloud field tests passed"<<std::endl;
}
