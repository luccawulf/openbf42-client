// SPDX-License-Identifier: GPL-3.0-or-later
// Volumetric clouds on the GPU: a reduced-size pass that marches each ray through the cloud slab
// and builds on the last frame's result, and the composite that lays it over the sky. The density
// is sampled exactly as CloudField::densityAt does it (src/cloud_field.hpp).
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
R"METAL(
// right/up: the camera's axes divided by the projection's scale; forward.w the steps; eye.w the
// time; prevRight/prevUp: last frame's axes times the projection's scale, prevForward.w the weight
// of this frame's sample (1 after a reset); sun.w extinction; sunColour.w the frame number;
// slab (bottom, top, fade start, fade end); coverage (the hills' period, drift x, drift z, clear share);
// noise (puff period, wisp period, clear period, thickness); extra (fill, fill period, how far
// inside a cloud the camera is from 0 to 1, the room kept clear around the camera);
// depthTerms: the projection's columns 2 and 3, z and w (c2z, c2w, c3z, c3w); prevEye: where last
// frame's camera was, w the seconds of wind since; jitter: this frame's move of the rays within their pixel, in the screen's -1 to 1
// units (x, y, 0, 0).
struct CloudMarchFrame {float4 right,up,forward,eye,prevRight,prevUp,prevForward,sun,sunColour,ambient,slab,coverage,noise,extra,depthTerms,prevEye,jitter;};
// The march writes the clouds' light and transmittance, and how far along the ray they start.
struct CloudMarchOut {float4 light [[color(0)]];float distance [[color(1)]];};
struct CloudScreenOut {float4 position [[position]];float3 ray;float2 uv;};
constexpr sampler cloudRepeat(coord::normalized,address::repeat,filter::linear);
constexpr sampler cloudClamp(coord::normalized,address::clamp_to_edge,filter::linear);
vertex CloudScreenOut cloudScreenVertex(uint id [[vertex_id]],constant CloudMarchFrame& f [[buffer(0)]]) {
    float2 xy=float2((id==1)?3.0:-1.0,(id==2)?3.0:-1.0);
    return {float4(xy,0,1),f.forward.xyz+xy.x*f.right.xyz+xy.y*f.up.xyz,float2(xy.x*.5+.5,.5-xy.y*.5)};
}
// detail below 0 samples the wisps; the light march passes 0.5 instead.
float cloudFieldDensity(float3 p,constant CloudMarchFrame& f,texture2d<float> hills,texture3d<float> noise,float detail){
    const float h=(p.y-f.slab.x)/f.noise.w;if(h<=0||h>=1)return 0;
    const float3 q=float3(p.x-f.coverage.y*f.eye.w,p.y,p.z-f.coverage.z*f.eye.w);
    const float hill=hills.sample(cloudRepeat,q.xz/f.coverage.x).r;
    const float fillNoise=f.extra.x>0?noise.sample(cloudRepeat,float3(q.x/f.extra.y,.61,q.z/f.extra.y)).r:0;
    if(hill<=0&&cloudFill(fillNoise,f.extra.x)<=0)return 0;
    const float clear=noise.sample(cloudRepeat,float3(q.x/f.noise.z,.37,q.z/f.noise.z)).r;
    const float shape=noise.sample(cloudRepeat,q/f.noise.x).r;
    if(detail<0)detail=noise.sample(cloudRepeat,q/f.noise.y+float3(.31,.17,.53)).r;
    return cloudPointDensity(hill,fillNoise,f.extra.x,clear,f.coverage.w,shape,detail,h);
}
// The planes' holes (CloudWakes in cloud_field.hpp): count.x pieces of path, each from a.xyz to b.xyz,
// a.w wide either side, as strong as b.w.
struct CloudWakes {float4 count;float4 a[16];float4 b[16];};
// This frame's raw clouds; the smoothing pass (cloudResolveFragment) builds the steady picture.
// From any height the ray reaches the fade's end, so the far clouds stay when a plane climbs into the
// layer; inside it the steps are closest together by the eye; long rays get more steps.
fragment CloudMarchOut cloudMarchFragment(CloudScreenOut in [[stage_in]],constant CloudMarchFrame& f [[buffer(0)]],
                                   constant CloudWakes& wakes [[buffer(1)]],
                                   texture2d<float> hills [[texture(0)]],texture3d<float> noise [[texture(1)]]) {
    const float3 ray=normalize(in.ray+f.jitter.x*f.right.xyz+f.jitter.y*f.up.xyz),eye=f.eye.xyz;
    const float2 span=cloudSlabSpan(eye.y,ray.y,f.slab.x,f.slab.y,f.slab.w);
    CloudAccumulation a;a.light=float3(0);a.transmittance=1;a.covered=0;
    float firstHit=0,surface=0; // where the cloud starts: its first sample, and where it turns solid
    if(span.y>span.x){
        const float spanLength=span.y-span.x;const int fewest=max(int(f.forward.w),1);
        const int steps=cloudMarchSteps(spanLength,f.noise.w,fewest,cloudMostSteps(fewest));
        const float jitter=cloudJitter(in.position.x,in.position.y,f.sunColour.w);
        const float phase=cloudPhase(dot(ray,f.sun.xyz)),ext=f.sun.w,lightStep=f.noise.w/10.0;
        // The planes' holes this ray passes through (at most the 8 nearest), and the stretch of it each can touch.
        uint passes=0u;const int pieces=min(int(wakes.count.x),8);float2 reach[8];
        for(int k=0;k<8;++k) // a fixed count, unrolled: reach[] stays in registers
            if(k<pieces&&cloudSegmentsDistance(eye+ray*span.x,eye+ray*span.y,wakes.a[k].xyz,wakes.b[k].xyz)<wakes.a[k].w){
                passes|=1u<<uint(k);reach[k]=cloudWakeWindow(eye,ray,wakes.a[k].xyz,wakes.b[k].xyz,wakes.a[k].w);
            }
        for(int i=0;i<steps&&a.transmittance>.02;++i){ // the steps closest together at the near end, from any height
            const float u=(float(i)+jitter)/float(steps);
            const float t=cloudMarchAt(u,span.x,span.y),dt=max(spanLength*2*u/float(steps),1.0);
            const float3 p=eye+ray*t;
            float d=cloudFieldDensity(p,f,hills,noise,-1.0);if(d<=0)continue;
            float cut=1; // how much cloud the holes leave here; only those whose stretch this step is in look
            if(passes!=0u){
                for(int k=0;k<8;++k)if(((passes>>uint(k))&1u)&&t>=reach[k].x&&t<=reach[k].y)
                    cut*=cloudWakeCut(cloudSegmentDistance(p,wakes.a[k].xyz,wakes.b[k].xyz),wakes.a[k].w,wakes.b[k].w);
                d*=cut;if(d<=0)continue;
            }
            if(firstHit==0)firstHit=t;
            const float keep=exp(-d*ext*dt),fade=cloudHorizonFade(t,f.slab.z,f.slab.w); // far clouds fade by their own distance
            if(fade*(1-keep)<=1e-4){a.transmittance*=keep;continue;} // too faint to light
            float depth=0,along=0; // four growing steps towards the sun, reaching the slab's height
            for(int j=1;j<=4;++j){
                const float seg=lightStep*float(j);const float3 q=p+f.sun.xyz*(along+seg*.5);along+=seg;
                if(q.y>f.slab.y)break;
                depth+=cloudFieldDensity(q,f,hills,noise,.5)*seg;
            }
            depth*=cut; // in a hole, the way to the sun is as open as the hole is here
            const float h=cloudSaturate((p.y-f.slab.x)/f.noise.w);
            const float3 s=f.sunColour.rgb*(cloudSunlight(depth*ext,d)*phase+cloudMultipleScatter(depth*ext))+f.ambient.rgb*(.7+.3*h);
            a=cloudAddStep(a,s,keep,fade);
            if(surface==0&&a.transmittance<.95)surface=t;
        }
        if(a.covered>1e-4)a.light=float3(cloudShoulder(a.light.r/a.covered),cloudShoulder(a.light.g/a.covered),cloudShoulder(a.light.b/a.covered))*a.covered;
    }
    return {float4(a.light,1-a.covered),surface>0?surface:firstHit};
}
// The smoothing pass: this frame's raw clouds over the last frames', found where the last camera saw
// this pixel's cloud and kept within what this frame shows around the pixel (its neighbours' average,
// give or take 1.25 times their spread), so a cloud that has moved leaves no trail while each frame
// counts for little, and the rays' moves within their pixels add up to finer detail.
fragment CloudMarchOut cloudResolveFragment(CloudScreenOut in [[stage_in]],constant CloudMarchFrame& f [[buffer(0)]],
                                            texture2d<float> current [[texture(0)]],texture2d<float> currentDistance [[texture(1)]],
                                            texture2d<float> history [[texture(2)]],texture2d<float> historyDistance [[texture(3)]]) {
    const int2 at=int2(in.position.xy),last=int2(int(current.get_width())-1,int(current.get_height())-1);
    float4 sum=float4(0),squares=float4(0);
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){const float4 c=current.read(uint2(clamp(at+int2(x,y),int2(0),last)));sum+=c;squares+=c*c;}
    const float4 mean=sum/9,sigma=sqrt(max(squares/9-mean*mean,float4(0)));
    const float4 spread=float4(cloudClipSpread(sigma.r),cloudClipSpread(sigma.g),cloudClipSpread(sigma.b),cloudClipSpread(sigma.a));
    CloudMarchOut out={current.read(uint2(at)),currentDistance.read(uint2(at)).r};
    if(f.prevForward.w>=1)return out; // a fresh start
    const float3 ray=normalize(in.ray); // the pixel's centre, which the saved picture stands for (not this frame's moved ray)
    const float3 wind=float3(f.coverage.y,0,f.coverage.z)*f.prevEye.w; // the clouds have drifted this far since the last frame
    const float3 v=out.distance>0?f.eye.xyz+ray*out.distance-wind-f.prevEye.xyz:ray; // a ray with no cloud: as if endlessly far
    const float2 uv=cloudPreviousScreen(v,f.prevRight.xyz,f.prevUp.xyz,f.prevForward.xyz);
    if(any(uv<0)||any(uv>1))return out; // off the last frame's screen
    const float before=historyDistance.sample(cloudClamp,uv).r; // how far the cloud the last frame saw there was
    float4 kept=history.sample(cloudClamp,uv);
    kept=float4(cloudClipToNeighbours(kept.r,mean.r,spread.r),cloudClipToNeighbours(kept.g,mean.g,spread.g),
                cloudClipToNeighbours(kept.b,mean.b,spread.b),cloudClipToNeighbours(kept.a,mean.a,spread.a));
    const float fromLast=out.distance>0?length(v):0.0f,share=cloudHistoryShare(f.prevForward.w,fromLast,before);
    out.light=mix(kept,out.light,share);
    if(out.distance>0)out.distance=before>0?mix(cloudDistanceNow(before,fromLast,out.distance),out.distance,share):out.distance;
    else out.distance=out.light.a<.999?before:0; // none this frame: the last one's, while it still shows
    return out;
}
// Volumetric sky: Clean: the sky in the map's own colours by height, with its sun, drawn with
// cloudVertex (the first three float4 are the same rays) instead of the painted sky box.
struct CleanSkyFrame {float4 right,up,forward,sun,sunColour,below;float4 bands[90];};
fragment float4 cleanSkyFragment(CloudOut in [[stage_in]],constant CleanSkyFrame& f [[buffer(0)]]) {
    const float3 ray=normalize(in.ray);
    const float elevation=asin(clamp(ray.y,-1.0,1.0))*57.2957795;
    float3 c=f.below.rgb;
    if(elevation>=0){const float x=clamp(elevation-.5,0.0,89.0);const int i=int(x);c=mix(f.bands[i].rgb,f.bands[min(i+1,89)].rgb,x-float(i));}
    const float s=max(0.0,dot(ray,f.sun.xyz));
    return float4(c+f.sunColour.rgb*(pow(s,800.0)*3.0+pow(s,16.0)*.1),1);
}
// rgb is the cloud's light and a how much of what is behind still shows: blended as src + dst x src.a.
// Drawn after the solid world and the water with the depth test: the cloud gets the depth of where
// it starts, so the ground, buildings and vehicles in front of a cloud hide it and the ones behind
// it don't. Clouds past the game's far plane stay just in front of the empty sky. Nothing in the
// room around the camera is covered (the cockpit, the player's own plane), and inside a cloud its
// fog covers everything past that room, so the march fades out there.
struct CloudCompositeOut {float4 colour [[color(0)]];float depth [[depth(any)]];};
fragment CloudCompositeOut cloudCompositeFragment(CloudScreenOut in [[stage_in]],constant CloudMarchFrame& f [[buffer(20)]],
                                                  texture2d<float> clouds [[texture(20)]],texture2d<float> distances [[texture(21)]]) {
    const float4 c=clouds.sample(cloudClamp,in.uv);const float outside=1-f.extra.z;
    const float4 seen=float4(c.rgb*outside,1-(1-c.a)*outside);if(seen.a>.999)discard_fragment();
    const float along=cloudCompositeAlong(distances.sample(cloudClamp,in.uv).r,f.extra.w),viewZ=along/max(length(in.ray),1e-4);
    const float depth=along>0?cloudDepth(viewZ,f.depthTerms.x,f.depthTerms.y,f.depthTerms.z,f.depthTerms.w):0;
    return {seen,clamp(depth,1e-9,1.0)};
}
)METAL"
