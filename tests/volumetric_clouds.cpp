// SPDX-License-Identifier: GPL-3.0-or-later
// The volumetric clouds' maths, as the shader runs it.
// Needs <simd/simd.h>: clang++ -std=c++17 -Isrc tests/volumetric_clouds.cpp on a Mac.
#include "cloud_field.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
using namespace bf::clouds;
static const char* current="";
#define CHECK(x) do{if(!(x)){std::cerr<<"FAILED "<<current<<": " #x " (line "<<__LINE__<<")\n";std::exit(1);}}while(0)
static bool near(float a,float b,float by=1e-4f){return std::fabs(a-b)<by;}

static void zeroCoverageGivesNoDensity(){
    for(float h=.1f;h<1;h+=.2f)CHECK(cloudDensity(0,1,1,h)==0);
    CHECK(cloudDensity(1,.9f,.9f,.5f)>0);
}
static void densityIsZeroOutsideTheSlab(){CHECK(cloudDensity(1,1,1,-.1f)==0);CHECK(cloudDensity(1,1,1,1.1f)==0);CHECK(cloudDensity(1,1,1,1)==0);}
static void moreCoverageGivesMoreCloud(){CHECK(cloudDensity(.9f,.6f,.6f,.8f)>cloudDensity(.5f,.6f,.6f,.8f));} // near the top: deep inside, both are full
static void theDriftMovesTheCoverage(){
    const auto start=cloudCoverageUV(cloudVec2(100,200),0,cloudVec2(-.03f,.015f),2000);
    const auto later=cloudCoverageUV(cloudVec2(100,200),10,cloudVec2(-.03f,.015f),2000);
    CHECK(near(later.x-start.x,-.3f));CHECK(near(later.y-start.y,.15f));CHECK(near(start.x,.05f));
}
static void lightThroughMoreCloudIsDarker(){CHECK(cloudSunlight(2,1)<cloudSunlight(.5f,1));CHECK(cloudSunlight(0,1)>0);}
static void thePhaseIsBrighterTowardsTheSun(){
    CHECK(cloudPhase(1)>cloudPhase(0));CHECK(cloudPhase(-1)>0);CHECK(cloudPhase(1)>cloudPhase(-1));
}
static void theNoiseTilesAndStaysInRange(){
    const float cells=8;
    for(int i=0;i<40;++i){
        const auto p=cloudVec3(.37f*i,.91f*i+.2f,1.3f*i+.5f);
        const float n=cloudBillow(p,cells);CHECK(n>=0&&n<=1);
        CHECK(near(n,cloudBillow(cloudVec3(p.x+cells,p.y,p.z-cells),cells),1e-3f));
    }
}
static void theSlabIsFoundAlongARay(){
    auto s=cloudSlabSpan(0,1,3000,4000,1e5f);CHECK(near(s.x,3000,.01f));CHECK(near(s.y,4000,.01f)); // straight up
    s=cloudSlabSpan(3500,0,3000,4000,20000);CHECK(s.x==0);CHECK(near(s.y,20000)); // level, inside
    s=cloudSlabSpan(5000,-.5f,3000,4000,1e5f);CHECK(near(s.x,2000,.01f));CHECK(near(s.y,4000,.01f)); // from above
    s=cloudSlabSpan(0,-1,3000,4000,1e5f);CHECK(s.x==0&&s.y==0); // looking down from below
    s=cloudSlabSpan(0,.1f,3000,4000,10000);CHECK(s.x==0&&s.y==0); // the slab is farther than the ray goes
}
static void farCloudsFade(){CHECK(cloudHorizonFade(1000,5000,20000)==1);CHECK(cloudHorizonFade(30000,5000,20000)==0);CHECK(near(cloudHorizonFade(12500,5000,20000),.5f));}
static void theMiddleOfAPatchMakesATallHeap(){
    CHECK(cloudDensity(1,.5f,.5f,.8f)>0);   // neutral noise: the heap rises most of the way up the slab
    CHECK(cloudDensity(.3f,.5f,.5f,.5f)==0); // a weak patch stays a low heap
}
// 0.19.1: the tallest heaps used to rise past the slab's top and were cut off flat there. Their tops now
// ease in below it: unchanged up to .75, still rising (so the shape noise still billows them), never past .95.
static void theTopsEaseInBelowTheCeiling(){
    CHECK(near(cloudTopHeight(.5f),.5f));CHECK(near(cloudTopHeight(.75f),.75f));
    CHECK(cloudTopHeight(1.65f)<.951f);CHECK(cloudTopHeight(1.4f)<cloudTopHeight(1.6f));CHECK(cloudTopHeight(1.f)<cloudTopHeight(1.2f));
    CHECK(cloudTopHeight(.76f)-cloudTopHeight(.75f)>.009f); // no corner where the easing starts
    CHECK(cloudDensity(1,1,.5f,.96f)==0);  // the tallest heap stops below the slab's top
    CHECK(cloudDensity(1,1,.5f,.85f)>0);
}
static void theShapeNoiseBillowsTheTop(){CHECK(cloudDensity(.7f,.8f,.5f,.6f)>0);CHECK(cloudDensity(.7f,.2f,.5f,.6f)==0);}
static void deepCloudStillGetsSomeLight(){
    CHECK(cloudMultipleScatter(10)>.05f);CHECK(cloudMultipleScatter(10)<cloudMultipleScatter(1));
    CHECK(cloudMultipleScatter(10)>cloudSunlight(10,1)); // light bounced around inside outlasts the direct light
    CHECK(cloudMultipleScatter(20)>.15f); // under a thick cloud: a little grey, not dark
}
static std::vector<float> squarePatch(int size,int from,int to){
    std::vector<float> a(size*size,0.f);for(int y=from;y<to;++y)for(int x=from;x<to;++x)a[y*size+x]=1;return a;
}
static void noPictureMakesNoHills(){for(float v:cloudHills(std::vector<float>(64*64,0.f),64,4))CHECK(v==0);}
static void aPatchBecomesASmoothHill(){
    const auto hills=cloudHills(squarePatch(64,20,44),64,4);
    auto at=[&](int x,int y){return hills[y*64+x];};
    CHECK(near(at(32,32),1,1e-3f));                            // highest, 1, in the middle
    CHECK(at(32,32)>at(26,32)&&at(26,32)>at(20,32)&&at(20,32)>at(14,32)); // falling towards the edge and past it
    CHECK(at(20,32)>.2f&&at(20,32)<.8f);                       // the patch's edge is a slope, not a step
    for(int x=1;x<64;++x)CHECK(std::fabs(at(x,32)-at(x-1,32))<.15f); // nowhere a cliff
}
static void hillsWrapAroundLikeTheTiledPicture(){
    const auto hills=cloudHills(squarePatch(64,0,6),64,3);
    CHECK(hills[3*64+62]>.05f);CHECK(hills[62*64+3]>.05f); // spills over the far edges
    CHECK(hills[32*64+32]<1e-3f);
}
static void theNoiseIsStretchedToTheFullRange(){
    std::vector<float> v{.3f,.5f,.4f,.6f};cloudStretch(v);
    CHECK(near(v[0],0));CHECK(near(v[3],1));CHECK(near(v[1],2.f/3));CHECK(v[2]<v[1]);
    std::vector<float> flat(5,.4f);cloudStretch(flat);for(float x:flat)CHECK(x==0);
}
static void theBaseIsRoughened(){CHECK(cloudDensity(1,.2f,.5f,.05f)==0);CHECK(cloudDensity(1,.9f,.5f,.05f)>0);} // the noise lifts parts of the flat base
static void theUndersideRoundsUpTowardsTheEdge(){
    CHECK(cloudDensity(1,.5f,.5f,.12f)>0);   // the middle of a cloud sits low, near the base
    CHECK(cloudDensity(.4f,.5f,.5f,.12f)==0); // towards its edge the underside has curved up off the base
    CHECK(cloudDensity(.4f,.5f,.5f,.35f)>0);  // and the cloud is there higher up
}
static void growingMakesPatchesWider(){
    const auto plain=cloudHills(squarePatch(64,28,36),64,2),grown=cloudHills(squarePatch(64,28,36),64,2,4);
    CHECK(grown[32*64+40]>plain[32*64+40]+.3f); // four pixels past the patch's edge there is now cloud
    CHECK(near(grown[32*64+32],1,1e-3f));       // still 1 in the middle
    CHECK(grown[32*64+50]<.05f);                // and it has not spread far
}
static void brightTopsKeepTheirShading(){
    CHECK(cloudShoulder(.5f)==.5f);CHECK(cloudShoulder(0)==0); // ordinary brightness is left alone
    CHECK(cloudShoulder(3)<1);CHECK(cloudShoulder(1.5f)<cloudShoulder(2)); // bright parts roll off below white,
    CHECK(cloudShoulder(2)-cloudShoulder(1.5f)>.02f);                    // still apart, so their shading shows
}
// cloudPointDensity(hill, fill noise, fill, clear noise, clear share, shape, detail, h)
static void theClearStretchesRemoveCloud(){CHECK(cloudPointDensity(1,0,0,0,.3f,.5f,.5f,.5f)==0);CHECK(cloudPointDensity(1,0,0,1,.3f,.5f,.5f,.5f)>0);CHECK(cloudPointDensity(1,0,0,1,0,.5f,.5f,.5f)==cloudDensity(1,.5f,.5f,.5f));}
static void aFillMakesCloudWithoutAHill(){CHECK(cloudPointDensity(0,1,1,1,0,.5f,.5f,.5f)>0);CHECK(cloudPointDensity(0,1,0,1,0,.5f,.5f,.5f)==0);CHECK(cloudPointDensity(0,0,1,1,0,.5f,.5f,.5f)==0);}
// Inside the slab a level ray would reach the horizon in steps wider than a cloud: it stays near,
// with its steps closest together by the eye.
// From inside the cloud layer the march still reaches the horizon, so the far clouds don't vanish
// when a plane climbs into the layer; a long ray (towards the horizon) gets more steps, up to a limit.
static void theLayerIsMarchedToTheHorizonFromInsideIt(){
    const auto span=cloudSlabSpan(550,.01f,400,700,13090);CHECK(near(span.x,0)&&near(span.y,13090,.5f));
    CHECK(cloudMarchSteps(span.y-span.x,300,32,cloudMostSteps(32))==64);
}
// 0.19.1: the longest rays (towards the horizon) take twice the fewest steps, not three times.
static void theLongestRaysTakeTwiceTheFewest(){CHECK(cloudMostSteps(32)==64);CHECK(cloudMostSteps(24)==48);CHECK(cloudMostSteps(1)==2);}
static void longerRaysGetMoreSteps(){
    CHECK(cloudMarchSteps(300,300,32,96)==32);CHECK(cloudMarchSteps(2400,300,32,96)==32);
    CHECK(cloudMarchSteps(4000,300,32,96)==54);CHECK(cloudMarchSteps(1e6f,300,32,96)==96);
}
// The smoothing pass keeps last frames' picture only within what this frame's neighbourhood shows,
// so a cloud that has moved leaves no trail even though each frame counts for little.
static void theHistoryIsKeptWithinTheNeighbourhood(){
    CHECK(near(cloudClipToNeighbours(.5f,.4f,.2f),.5f));CHECK(near(cloudClipToNeighbours(.9f,.4f,.2f),.6f));CHECK(near(cloudClipToNeighbours(0,.4f,.2f),.2f));
}
static void insideTheStepsStartClose(){
    CHECK(cloudMarchAt(0,100,8100)==100);CHECK(near(cloudMarchAt(1,100,8100),8100,.01f));
    CHECK(cloudMarchAt(.1f,100,8100)-cloudMarchAt(0,100,8100)<cloudMarchAt(1,100,8100)-cloudMarchAt(.9f,100,8100));
}
// The cloud's depth for the depth test, from its distance along the view axis, with the client's
// reversed projection (near 1, far 0): columns 2 and 3's z and w terms.
static void theCloudsDepthFollowsTheReversedProjection(){
    const float n=.05f,f=1000,c2z=n/(n-f),c2w=1,c3z=n*f/(f-n),c3w=0;
    CHECK(near(cloudDepth(n,c2z,c2w,c3z,c3w),1,1e-4f));CHECK(near(cloudDepth(f,c2z,c2w,c3z,c3w),0,1e-4f));
    CHECK(cloudDepth(100,c2z,c2w,c3z,c3w)>cloudDepth(500,c2z,c2w,c3z,c3w)); // nearer is greater
}
// The composite gives a cloud the depth where it starts, but never nearer than the room kept clear
// around the camera, and none where there is no cloud.
static void theCompositeKeepsClearAroundTheCamera(){
    CHECK(cloudCompositeAlong(5,40)==40);CHECK(cloudCompositeAlong(300,40)==300);CHECK(cloudCompositeAlong(0,40)==0);
}
// The last frame's picture is looked up where the last camera saw this frame's cloud point, so the
// clouds stay put when a plane flies past them. The last camera here sits at the origin looking
// down +z, its axes already times a 90 degree view's scale (1).
static void aCloudPointIsFoundWhereTheLastCameraSawIt(){
    const float3 right=cloudVec3(1,0,0),up=cloudVec3(0,1,0),forward=cloudVec3(0,0,1);
    auto uv=cloudPreviousScreen(cloudVec3(0,0,100),right,up,forward);CHECK(near(uv.x,.5f)&&near(uv.y,.5f));
    uv=cloudPreviousScreen(cloudVec3(50,0,100),right,up,forward);CHECK(near(uv.x,.75f)&&near(uv.y,.5f));
    uv=cloudPreviousScreen(cloudVec3(0,50,100),right,up,forward);CHECK(near(uv.x,.5f)&&near(uv.y,.25f)); // up is the top of the picture
    uv=cloudPreviousScreen(cloudVec3(0,0,-100),right,up,forward);CHECK(uv.x<0); // behind it: no history
}
// Each pixel's first step moves through the step evenly from frame to frame, so a few frames fill
// it in instead of leaving random gaps (which shimmer).
static void theJitterCoversTheStepEvenly(){
    for(float px=0;px<60;px+=7){
        std::vector<float> seen;for(int frame=0;frame<16;++frame){const float j=cloudJitter(px,3,float(frame));CHECK(j>=0&&j<1);seen.push_back(j);}
        std::sort(seen.begin(),seen.end());float gap=seen.front()+1-seen.back();
        for(size_t i=1;i<seen.size();++i)gap=std::max(gap,seen[i]-seen[i-1]);
        CHECK(gap<.15f);
    }
}
// Where the last frame saw a cloud at a very different distance at this point (a near cloud that has
// moved off a far one), this frame counts for more. A small difference (the march's own step) keeps
// the usual share, and so does a cloud on one side only: thin far wisps come and go from frame to
// frame, and the neighbourhood clip already keeps a cloud that has gone from trailing.
static void whatTheLastFrameSawElsewhereDoesNotTrail(){
    CHECK(near(cloudHistoryShare(.15f,500,520),.15f));   // the same cloud
    CHECK(near(cloudHistoryShare(.15f,500,0),.15f));    // a cloud where the sky was
    CHECK(near(cloudHistoryShare(.15f,0,500),.15f));    // the sky where a cloud was
    CHECK(near(cloudHistoryShare(.15f,0,0),.15f));      // sky both times
    CHECK(near(cloudHistoryShare(.15f,3000,300),1));    // a far cloud out from behind a near one
    CHECK(near(cloudHistoryShare(.15f,300,3000),1));    // a near cloud moved over a far one
    CHECK(cloudHistoryShare(.15f,900,300)>.15f&&cloudHistoryShare(.15f,900,300)<1);
}
// Far clouds fade out by their distance the way a thin veil would: a cloud at half fade covers half
// as much of the sky as it would close by, however thick it is, and keeps its own colour.
static CloudAccumulation marchThrough(int steps,float keep,float fade){
    CloudAccumulation a;a.light=cloudVec3(0,0,0);a.transmittance=1;a.covered=0;
    for(int i=0;i<steps;++i)a=cloudAddStep(a,cloudVec3(.8f,.8f,.8f),keep,fade);
    return a;
}
static void farCloudsFadeLikeAVeil(){
    const auto near=marchThrough(12,.6f,1),half=marchThrough(12,.6f,.5f);
    CHECK(near.covered>.99f);CHECK(::near(half.covered,.5f*near.covered,1e-3f));
    CHECK(::near(half.light.x/half.covered,near.light.x/near.covered,1e-3f)); // the same colour, only less of it
    CHECK(::near(half.transmittance,near.transmittance,1e-6f)); // inside, the cloud is just as thick
    const auto gone=marchThrough(12,.6f,0);CHECK(gone.covered==0&&gone.light.x==0);
}
// The last frames' distance to a cloud was measured from the last camera: moved to this one, a plane
// flying at a cloud doesn't see it further away than it is.
static void aSavedDistanceIsMovedToThisCamera(){
    CHECK(near(cloudDistanceNow(110,110,100),100));CHECK(near(cloudDistanceNow(500,505,500),495));
}
// The neighbourhood clip keeps a little room even where this frame's neighbours all agree, so a far
// wisp that no ray hit this frame doesn't blink out.
static void theClipKeepsALittleRoom(){
    CHECK(near(cloudClipSpread(0),.08f));CHECK(near(cloudClipSpread(.2f),.25f));
}
// The march's tests for the planes' holes: how far a point is from a piece of path, and how close a
// ray's stretch through the layer comes to one, so a ray only looks at the pieces it passes.
static void aPointsDistanceFromAPieceOfPath(){
    const float3 a=cloudVec3(0,0,0),b=cloudVec3(10,0,0);
    CHECK(near(cloudSegmentDistance(cloudVec3(5,3,0),a,b),3));CHECK(near(cloudSegmentDistance(cloudVec3(-4,3,0),a,b),5));
    CHECK(near(cloudSegmentDistance(cloudVec3(10,0,0),a,b),0));
}
static void aRaysClosestPassToAPieceOfPath(){
    const float3 a=cloudVec3(-10,5,20),b=cloudVec3(10,5,20); // across the ray, 5 above it, 20 ahead
    CHECK(near(cloudSegmentsDistance(cloudVec3(0,0,0),cloudVec3(0,0,100),a,b),5,1e-3f));
    CHECK(near(cloudSegmentsDistance(cloudVec3(0,0,30),cloudVec3(0,0,100),a,b),cloudSegmentDistance(cloudVec3(0,0,30),a,b),1e-3f)); // it starts past it
    CHECK(near(cloudSegmentsDistance(cloudVec3(0,0,0),cloudVec3(0,0,100),cloudVec3(0,0,50),cloudVec3(0,0,60)),0,1e-3f)); // along the ray
}
static void aHoleClearsTheCloudAlongThePath(){
    CHECK(near(cloudWakeCut(0,20,1),0));CHECK(near(cloudWakeCut(25,20,1),1));CHECK(near(cloudWakeCut(0,20,0),1));
    CHECK(cloudWakeCut(15,20,1)>0&&cloudWakeCut(15,20,1)<1);
}
// Where along a ray a hole can touch it (0.16.0): outside that stretch the ray is always further than
// the hole's radius from its piece of path, so a step there needn't look; the closest pass is inside.
static void aHoleOnlyMattersAlongItsStretchOfTheRay(){
    const float3 eye=cloudVec3(3,-2,1),ray=cloudVec3(0,0,1);
    const float3 a=cloudVec3(-10,5,40),b=cloudVec3(10,8,70);const float r=12;
    const auto w=cloudWakeWindow(eye,ray,a,b,r);CHECK(w.x<w.y);
    for(float t=-50;t<200;t+=.5f){
        const float d=cloudSegmentDistance(cloudVec3(eye.x+ray.x*t,eye.y+ray.y*t,eye.z+ray.z*t),a,b);
        if(t<w.x||t>w.y)CHECK(d>r);
    }
    float best=1e9f,at=0;for(float t=0;t<200;t+=.25f){const float d=cloudSegmentDistance(cloudVec3(eye.x,eye.y,eye.z+t),a,b);if(d<best){best=d;at=t;}}
    CHECK(at>=w.x&&at<=w.y);
}
int main(){
#define RUN(test) current=#test;test()
    RUN(zeroCoverageGivesNoDensity);
    RUN(densityIsZeroOutsideTheSlab);
    RUN(moreCoverageGivesMoreCloud);
    RUN(theDriftMovesTheCoverage);
    RUN(lightThroughMoreCloudIsDarker);
    RUN(thePhaseIsBrighterTowardsTheSun);
    RUN(theNoiseTilesAndStaysInRange);
    RUN(theSlabIsFoundAlongARay);
    RUN(farCloudsFade);
    RUN(theMiddleOfAPatchMakesATallHeap);
    RUN(theShapeNoiseBillowsTheTop);
    RUN(theTopsEaseInBelowTheCeiling);
    RUN(deepCloudStillGetsSomeLight);
    RUN(noPictureMakesNoHills);
    RUN(aPatchBecomesASmoothHill);
    RUN(hillsWrapAroundLikeTheTiledPicture);
    RUN(theNoiseIsStretchedToTheFullRange);
    RUN(theBaseIsRoughened);
    RUN(theClearStretchesRemoveCloud);
    RUN(aFillMakesCloudWithoutAHill);
    RUN(theLayerIsMarchedToTheHorizonFromInsideIt);
    RUN(longerRaysGetMoreSteps);
    RUN(theLongestRaysTakeTwiceTheFewest);
    RUN(theHistoryIsKeptWithinTheNeighbourhood);
    RUN(insideTheStepsStartClose);
    RUN(theCloudsDepthFollowsTheReversedProjection);
    RUN(theUndersideRoundsUpTowardsTheEdge);
    RUN(growingMakesPatchesWider);
    RUN(brightTopsKeepTheirShading);
    RUN(theCompositeKeepsClearAroundTheCamera);
    RUN(aCloudPointIsFoundWhereTheLastCameraSawIt);
    RUN(theJitterCoversTheStepEvenly);
    RUN(farCloudsFadeLikeAVeil);
    RUN(aSavedDistanceIsMovedToThisCamera);
    RUN(theClipKeepsALittleRoom);
    RUN(aPointsDistanceFromAPieceOfPath);
    RUN(aRaysClosestPassToAPieceOfPath);
    RUN(aHoleClearsTheCloudAlongThePath);
    RUN(aHoleOnlyMattersAlongItsStretchOfTheRay);
    RUN(whatTheLastFrameSawElsewhereDoesNotTrail);
    std::cout<<"volumetric cloud tests passed"<<std::endl;
}
