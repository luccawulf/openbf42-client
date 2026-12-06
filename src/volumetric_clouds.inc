// SPDX-License-Identifier: GPL-3.0-or-later
// Volumetric clouds' maths: where the cloud is, how dense, and how it is lit. Written for this
// client. Compiled into the Metal shader text and, as plain C++, into tests/volumetric_clouds.cpp,
// the noise texture made when a map loads, and the PC preview tool. Each side supplies cloudVec2 and
// cloudVec3, so nothing in here needs a vector constructor.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
OPENBF42_VOLUMETRIC_CLOUDS(
inline float cloudSaturate(float x){return x<0.f?0.f:(x>1.f?1.f:x);}
inline float cloudMin(float a,float b){return a<b?a:b;}
inline float cloudMax(float a,float b){return a>b?a:b;}
inline float cloudFract(float x){return x-floor(x);}
inline float cloudMix(float a,float b,float t){return a+(b-a)*t;}
inline float cloudSmooth(float t){return t*t*(3.f-2.f*t);}
inline float cloudWrap(float x,float period){return x-period*floor(x/period);}

// A repeatable random number from 0 to 1 for a lattice point, without sine. The lattice wraps every
// `period` cells, so the noise made from it tiles.
inline float cloudHash(float x,float y,float z,float period){
    x=cloudWrap(x,period);y=cloudWrap(y,period);z=cloudWrap(z,period);
    float a=cloudFract(x*.1031f),b=cloudFract(y*.1030f),c=cloudFract(z*.0973f);
    float d=a*(c+33.33f)+b*(a+33.33f)+c*(b+33.33f);
    a+=d;b+=d;c+=d;
    return cloudFract((a+b)*c);
}
// Smooth value noise from 0 to 1, tiling every `period` cells.
inline float cloudValueNoise(float3 p,float period){
    float ix=floor(p.x),iy=floor(p.y),iz=floor(p.z);
    float fx=cloudSmooth(p.x-ix),fy=cloudSmooth(p.y-iy),fz=cloudSmooth(p.z-iz);
    float n000=cloudHash(ix,iy,iz,period),n100=cloudHash(ix+1.f,iy,iz,period);
    float n010=cloudHash(ix,iy+1.f,iz,period),n110=cloudHash(ix+1.f,iy+1.f,iz,period);
    float n001=cloudHash(ix,iy,iz+1.f,period),n101=cloudHash(ix+1.f,iy,iz+1.f,period);
    float n011=cloudHash(ix,iy+1.f,iz+1.f,period),n111=cloudHash(ix+1.f,iy+1.f,iz+1.f,period);
    float x00=cloudMix(n000,n100,fx),x10=cloudMix(n010,n110,fx),x01=cloudMix(n001,n101,fx),x11=cloudMix(n011,n111,fx);
    return cloudMix(cloudMix(x00,x10,fy),cloudMix(x01,x11,fy),fz);
}
// Cellular noise: 1 near a cell's random point, falling to 0 between points. It gives the puffs.
inline float cloudCells(float3 p,float period){
    float ix=floor(p.x),iy=floor(p.y),iz=floor(p.z),nearest=9.f;
    for(int k=-1;k<=1;++k)for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
        float cx=ix+float(i),cy=iy+float(j),cz=iz+float(k);
        float dx=cx+cloudHash(cx,cy,cz,period)-p.x;
        float dy=cy+cloudHash(cx+17.f,cy,cz,period)-p.y;
        float dz=cz+cloudHash(cx,cy+31.f,cz,period)-p.z;
        nearest=cloudMin(nearest,dx*dx+dy*dy+dz*dz);
    }
    return cloudSaturate(1.f-sqrt(nearest));
}
// The noise stored in the 3D texture, for one point of a cube `cells` wide (it tiles): billowing
// value noise for the shapes, worn down by cellular puffs.
inline float cloudBillow(float3 p,float cells){
    float shape=cloudValueNoise(p,cells)*.55f+cloudValueNoise(cloudVec3(p.x*2.f,p.y*2.f,p.z*2.f),cells*2.f)*.3f
        +cloudValueNoise(cloudVec3(p.x*4.f,p.y*4.f,p.z*4.f),cells*4.f)*.15f;
    float puffs=cloudCells(cloudVec3(p.x*.5f,p.y*.5f,p.z*.5f),cells*.5f)*.6f+cloudCells(p,cells)*.4f;
    return cloudSaturate(shape*.55f+puffs*.45f);
}

// Where along a ray the slab of cloud is: the entry and exit distances, both 0 when it misses.
inline float2 cloudSlabSpan(float originY,float directionY,float bottom,float top,float farthest){
    if(abs(directionY)<1e-5f)return originY>=bottom&&originY<=top?cloudVec2(0.f,farthest):cloudVec2(0.f,0.f);
    float a=(bottom-originY)/directionY,b=(top-originY)/directionY;
    float enter=cloudMax(cloudMin(a,b),0.f),leave=cloudMin(cloudMax(a,b),farthest);
    return leave>enter?cloudVec2(enter,leave):cloudVec2(0.f,0.f);
}
// Where the map's cloud picture is sampled: tiled `tile` metres wide, drifting `drift` tiles a second.
inline float2 cloudCoverageUV(float2 xz,float time,float2 drift,float tile){
    return cloudVec2(xz.x/tile+drift.x*time,xz.y/tile+drift.y*time);
}
// The map's picture as coverage: the same soft edge the client gives its flat cloud layer.
inline float cloudCoverage(float alpha){float t=cloudSaturate((alpha-.07f)/(.84f-.07f));return cloudSmooth(t);}
// x moved from the range [from, 1] onto [0, 1], clamped.
inline float cloudRemap(float x,float from,float to){return cloudSaturate((x-from)/cloudMax(to-from,1e-4f));}
// The density at a point, h being the height through the slab (0 at the base, 1 at the top).
// `coverage` is the map's picture made into smooth hills (cloud_coverage.hpp): each patch becomes a
// cloud whose top follows its hill, tallest in the middle and rounded down to its edge. Its underside
// sits near the base in the middle and curves up towards the edge, so from below a cloud is rounded
// rather than a cut-off disc. The shape noise makes both surfaces puffy, the detail noise wears the
// soft fringe into wisps, and the hill's foot is cut so no thin haze spreads around a cloud.
// How high a heap's top reaches through the slab, from its raw height: as it is up to .75, then easing in
// towards .95, so the tallest heaps keep a rounded, billowing top instead of being cut off flat at the
// slab's top (0.19.1).
inline float cloudTopHeight(float raw){return raw<=.75f?raw:.75f+.2f*(1.f-exp(-(raw-.75f)/.2f));}
inline float cloudDensity(float coverage,float shape,float detail,float h){
    if(coverage<=0.f||h<=0.f||h>=1.f)return 0.f;
    float heap=pow(cloudSaturate((coverage-.08f)/.92f),.6f); // a dome, not a cone
    float above=cloudTopHeight(heap*(.35f+1.3f*shape))-h;     // below the puffy top
    float below=h-((1.f-heap)*.35f+(1.f-shape)*.14f);         // above the lumpy underside
    float body=cloudSaturate(cloudMin(above/.15f,below/.08f));
    return cloudRemap(body,(1.f-detail)*.4f,1.f);
}
// How many steps a ray takes through `spanLength` metres of the layer: one every quarter of its
// thickness, at least `fewest`, at most `most`, so the long rays towards the horizon (from inside
// the layer, out to the fade's end) are sampled as finely as the short ones.
inline int cloudMarchSteps(float spanLength,float thickness,int fewest,int most){
    int steps=int(ceil(spanLength/cloudMax(thickness*.25f,1.f)));
    return steps<fewest?fewest:(steps>most?most:steps);
}
// The most steps a ray takes: twice the fewest (0.19.1; three times took up to 25 ms on an iPhone 15 Pro Max
// looking at the horizon through the layer).
inline int cloudMostSteps(int fewest){return fewest*2;}
// Where step u (0 to 1) falls along a ray from inside the layer: closest together by the eye, so the
// clouds around a plane flying through them are sampled finely.
inline float cloudMarchAt(float u,float enter,float leave){return enter+(leave-enter)*u*u;}
// The smoothing pass keeps last frames' picture within this frame's neighbourhood: its average,
// give or take its spread; the spread is 1.25 times the neighbours' standard deviation, but never
// below .08, so a far wisp that no ray hit this frame doesn't blink out.
inline float cloudClipToNeighbours(float value,float mean,float spread){return cloudMin(cloudMax(value,mean-spread),mean+spread);}
inline float cloudClipSpread(float sigma){return cloudMax(sigma*1.25f,.08f);}
// The last frames' distance to a cloud, measured from the last camera, moved to this one: the point
// is `fromLast` from the last camera and `fromNow` from this one.
inline float cloudDistanceNow(float before,float fromLast,float fromNow){return before-(fromLast-fromNow);}
// A march's running totals: the light gathered, how much light still comes through the cloud itself,
// and how much of what is behind the (faded) cloud covers.
struct CloudAccumulation {float3 light;float transmittance,covered;};
// One step that keeps `keep` of the light passing through it, lit `s`. A far cloud fades by `fade` as a
// thin veil would: its light and how much it covers scale with it, while inside the cloud the light
// still dims at its full thickness, so a cloud at half fade covers half as much, in its own colour.
inline CloudAccumulation cloudAddStep(CloudAccumulation a,float3 s,float keep,float fade){
    const float part=a.transmittance*(1.f-keep)*fade;
    a.light=a.light+s*part;a.covered+=part;a.transmittance*=keep;return a;
}
// The depth a cloud at view distance z gets in the depth buffer, from the projection's columns 2
// and 3 (their z and w terms): with the client's reversed projection, near is 1 and far 0.
inline float cloudDepth(float z,float c2z,float c2w,float c3z,float c3w){return (c2z*z+c3z)/cloudMax(c2w*z+c3w,1e-6f);}
// Clear stretches of sky: where the large-scale noise is below the share, the hills are cleared,
// with a soft edge, so about that share of the sky has no cloud.
inline float cloudClearMask(float noise,float share){return cloudSmooth(cloudSaturate((noise-(share-.12f))/.24f));}
// A cloudier sky than the picture's (Clean sky, matched clouds): a field of cloud-sized patches where
// the fill noise is high, as strong as `fill`.
inline float cloudFill(float fillNoise,float fill){return fill*cloudSmooth(cloudSaturate((fillNoise-.55f)/.2f));}
// The density at a point from what was sampled there: the hill under it, the fill noise, the
// large-scale noise for the clear stretches, and the shape and detail noise. The app's CPU and GPU
// both end here.
inline float cloudPointDensity(float hill,float fillNoise,float fill,float clearNoise,float share,float shape,float detail,float h){
    return cloudDensity(cloudMax(hill,cloudFill(fillNoise,fill))*cloudClearMask(clearNoise,share),shape,detail,h);
}
// Henyey–Greenstein phase: how much light leaves towards the viewer, cosAngle being the cosine
// between the view ray and the light.
inline float cloudHenyeyGreenstein(float cosAngle,float g){
    float g2=g*g;return (1.f-g2)/(12.566371f*pow(cloudMax(1.f+g2-2.f*g*cosAngle,1e-4f),1.5f));
}
// Two lobes: a bright silver edge towards the sun, a soft glow away from it. Scaled so light scattered
// evenly in every direction counts 1, the brightness of a white surface in the sun.
inline float cloudPhase(float cosAngle){
    return 12.566371f*cloudMix(cloudHenyeyGreenstein(cosAngle,-.2f),cloudHenyeyGreenstein(cosAngle,.6f),.4f);
}
// Light reaching a point through `depth` of cloud towards the sun (Beer–Lambert), with the dark rim
// that thin edges facing away from the sun show (the "powder" term).
inline float cloudSunlight(float depth,float density){
    return exp(-depth)*cloudMix(1.f,1.f-exp(-density*4.f),.5f);
}
// Sunlight that has bounced around inside the cloud: it fades far more slowly with depth than the
// direct light, so the shaded sides and the undersides are light grey rather than dark.
inline float cloudMultipleScatter(float depth){return exp(-depth*.08f);}
// The cloud's colour, softly held below white: up to .6 it is left alone, above that it rolls off
// towards 1, so the sunlit tops keep their shading instead of clipping to flat white.
inline float cloudShoulder(float x){return x<=.6f?x:.6f+.4f*(1.f-exp(-(x-.6f)/.4f));}
// The composite's distance for a cloud that starts `along` metres along the ray: never nearer than
// the room kept clear around the camera (cloudClearAround), and 0 (no depth) where there is no cloud.
inline float cloudCompositeAlong(float along,float clearAround){return along>0.f?cloudMax(along,clearAround):0.f;}
// Where in last frame's picture (0 to 1 across, 0 at the top) the last camera saw a point `v` away
// from it, its axes times the projection's scale; below 0 when the point was behind it.
inline float2 cloudPreviousScreen(float3 v,float3 right,float3 up,float3 forward){
    float z=v.x*forward.x+v.y*forward.y+v.z*forward.z;
    if(z<=1e-3f)return cloudVec2(-1.f,-1.f);
    float x=(v.x*right.x+v.y*right.y+v.z*right.z)/z,y=(v.x*up.x+v.y*up.y+v.z*up.z)/z;
    return cloudVec2(x*.5f+.5f,.5f-y*.5f);
}
// Where in its first step a pixel's march starts this frame: a fixed random offset for the pixel,
// moved on by the golden ratio each frame, so a few frames cover the step evenly.
inline float cloudJitter(float x,float y,float frame){return cloudFract(cloudHash(x,y,0.f,4096.f)+frame*.618034f);}
// This frame's share of the running picture at a pixel, `expected` being how far from the last
// camera this frame's cloud point is and `before` how far the cloud the last frame saw there was
// (0: none). Where the last frame saw something else there (a near cloud that has moved off the sky
// or a far cloud, or a cloud now gone), this frame counts for more, so nothing trails behind a
// cloud; a difference within the march's own step keeps the usual share, and so does a cloud on one
// side only (thin far wisps come and go from frame to frame; the smoothing pass's neighbourhood clip
// keeps a cloud that has gone from trailing).
inline float cloudHistoryShare(float share,float expected,float before){
    if(expected<=0.f||before<=0.f)return share; // a cloud on one side only: the neighbourhood clip keeps it from trailing
    float ratio=cloudMax(expected,before)/cloudMax(cloudMin(expected,before),1.f);
    return cloudMix(share,1.f,cloudSaturate((ratio-2.f)/2.f));
}
// Planes through the clouds (0.14.0, after Battlefield 1943 Reborn's D234 by ZaliaS): a plane's path
// carves a hole. How far a point is from a piece of path; how close a ray's stretch through the layer
// comes to one (the closest points of two segments), so a ray only looks at the pieces it passes; and
// how much cloud a hole leaves at a distance from its path: none in its middle, all at its edge, and
// all again as `strength` falls while it closes.
inline float cloudDot(float3 a,float3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline float cloudSegmentDistance(float3 p,float3 a,float3 b){
    float3 ab=b-a,ap=p-a;float len2=cloudDot(ab,ab);float t=len2>0.f?cloudSaturate(cloudDot(ap,ab)/len2):0.f;
    float3 d=ap-ab*t;return sqrt(cloudDot(d,d));
}
inline float cloudSegmentsDistance(float3 p0,float3 p1,float3 a,float3 b){
    float3 d1=p1-p0,d2=b-a,r=p0-a;
    float A=cloudDot(d1,d1),E=cloudDot(d2,d2),F=cloudDot(d2,r),s=0.f,t=0.f;
    if(A<=1e-6f&&E>1e-6f)t=cloudSaturate(F/E);
    else if(A>1e-6f){
        float C=cloudDot(d1,r);
        if(E<=1e-6f)s=cloudSaturate(-C/A);
        else{
            float B=cloudDot(d1,d2),denom=A*E-B*B;
            s=denom>1e-9f?cloudSaturate((B*F-C*E)/denom):0.f;
            t=(B*s+F)/E;
            if(t<0.f){t=0.f;s=cloudSaturate(-C/A);}
            else if(t>1.f){t=1.f;s=cloudSaturate((B-C)/A);}
        }
    }
    float3 d=(p0+d1*s)-(a+d2*t);return sqrt(cloudDot(d,d));
}
// The stretch of a ray (from `eye` along the unit `ray`) a hole of `radius` round the piece a to b can
// touch: the piece's ends projected onto the ray, widened by the radius. Beyond it every point of the
// ray is further than the radius from every point of the piece (0.16.0: steps outside skip the hole).
inline float2 cloudWakeWindow(float3 eye,float3 ray,float3 a,float3 b,float radius){
    float ta=cloudDot(a-eye,ray),tb=cloudDot(b-eye,ray);
    return cloudVec2(cloudMin(ta,tb)-radius,cloudMax(ta,tb)+radius);
}
inline float cloudWakeCut(float distance,float radius,float strength){
    float keep=cloudSmooth(cloudSaturate((distance-radius*.6f)/cloudMax(radius*.4f,1e-3f)));
    return 1.f-(1.f-keep)*cloudSaturate(strength);
}
// Far clouds fade out towards the horizon instead of ending in a hard line.
inline float cloudHorizonFade(float distance,float start,float end){return cloudSaturate((end-distance)/cloudMax(end-start,1.f));}
)
