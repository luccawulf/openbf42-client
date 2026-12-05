// SPDX-License-Identifier: GPL-3.0-or-later
// The weather's rain on the GPU (weather.hpp, weather_draw.inc): streaks falling round the eye, each
// placed by its own number and the clock alone, in a box that wraps round the eye as it moves, so
// nothing is sent each frame but the camera. After the rain of ThatZaliaSGuy's (ZaliaS's) weather
// for Battlefield 1943 Reborn (NativeXRenderer's sky.cpp, MIT), as quads instead of a full-screen pass.
R"METAL(
// viewProjection: the world as drawn to the screen; eye: xyz, w the seconds since the map loaded;
// fall: xyz the way the rain falls (leaning with the wind), w a streak's length; colour: rgb, a how
// strong; box: x the field's half width, y its half height, z the share of the streaks that fall
// (the rain's strength), w how near the eye the streaks fade out.
struct RainFrame {float4x4 viewProjection;float4 eye,fall,colour,box;};
struct RainOut {float4 position [[position]];float across;float alpha;};
float rainHash(uint n,uint salt){
    n=n*747796405u+salt*2891336453u;n=((n>>((n>>28u)+4u))^n)*277803737u;return float((n>>22u)^n)/4294967296.0f;
}
vertex RainOut rainVertex(uint vid [[vertex_id]],uint iid [[instance_id]],constant RainFrame& f [[buffer(0)]]){
    RainOut out;out.position=float4(0,0,2,1);out.across=0;out.alpha=0; // behind the eye: not drawn
    if(rainHash(iid,9)>f.box.z)return out; // lighter rain: fewer of the streaks
    const float3 size=float3(f.box.x*2,f.box.y*2,f.box.x*2);
    const float speed=9+2*rainHash(iid,4);
    float3 p=float3(rainHash(iid,1),rainHash(iid,2),rainHash(iid,3))*size+f.fall.xyz*(f.eye.w*speed);
    p-=size*floor((p-f.eye.xyz)/size+.5f); // the box round the eye
    const float3 toEye=f.eye.xyz-p;const float distance=length(toEye);
    const float3 side=normalize(cross(f.fall.xyz,toEye+float3(1e-3f,0,0)))*(.006f+distance*.0012f); // wider far off, so far streaks don't shimmer
    const bool right=(vid&1u)!=0,top=vid>=2;
    const float3 at=(top?p-f.fall.xyz*f.fall.w:p)+(right?side:-side);
    out.position=f.viewProjection*float4(at,1);out.across=right?1:-1;
    // Fading in near the eye, and towards the box's sides, top and bottom alike, so none pops in as it wraps.
    const float edge=max(length(toEye.xz)/f.box.x,abs(toEye.y)/f.box.y);
    const float near=saturate((distance-f.box.w)/1.5f),far=saturate((1-edge)/.4f);
    out.alpha=f.colour.a*near*far*(top?.15f:1.f); // the head brightest, the tail fading up
    return out;
}
fragment float4 rainFragment(RainOut in [[stage_in]],constant RainFrame& f [[buffer(0)]]){
    return float4(f.colour.rgb,in.alpha*(1-abs(in.across)));
}
// The drops on the lens (weather_lens.hpp works them out once a frame), each drawn as a small square:
// a drop (x, y, radius, how much of it) or a running drop (its column's middle and its head, minus
// the column's width, the column's number), in the view's heights. size: x the view's width over its
// height, y how wet the lens has got (0 to 1). Premultiplied: a little white light and a bright glint
// over a darker rim, so each drop reads as water on the glass.
struct LensFrame {float4 size;};
struct LensOut {float4 position [[position]];float2 at;float4 drop;};
vertex LensOut lensVertex(uint vid [[vertex_id]],uint iid [[instance_id]],constant LensFrame& f [[buffer(0)]],const device float4* drops [[buffer(1)]]){
    const float4 d=drops[iid];const bool runner=d.z<0;
    const float2 corner=float2((vid&1u)?1.0f:-1.0f,vid>=2?1.0f:-1.0f);
    const float2 reach=runner?float2(-d.z*.5f,.135f):float2(d.z);
    const float2 middle=runner?float2(d.x,d.y-.115f):d.xy; // a running drop's square reaches up its trail
    LensOut out;out.at=middle+corner*reach;out.drop=d;
    out.position=float4(out.at.x/f.size.x*2-1,1-out.at.y*2,0,1);
    return out;
}
fragment float4 lensFragment(LensOut in [[stage_in]],constant LensFrame& f [[buffer(0)]]){
    const float4 d=in.drop;float4 c=float4(0);
    if(d.z>0){
        const float2 n=(in.at-d.xy)/d.z;const float r=length(n);if(r>=1)discard_fragment();
        const float rim=smoothstep(.55f,1.0f,r)*(1-smoothstep(.92f,1.0f,r));
        const float glint=1-smoothstep(0.0f,.32f,length(n-float2(-.35f,-.38f)));
        const float dark=.32f*rim*d.w,light=(.07f+.55f*glint)*d.w;
        c=float4(float3(light),dark+light);
    }else{
        const float width=-d.z,across=(in.at.x-d.x)/width; // -0.5 to 0.5 of its column
        const float sway=.12f*sin(in.at.y*40+d.w),dx=(across-sway)/.22f,dy=(in.at.y-d.y)/.018f;
        const float head=1-smoothstep(.6f,1.0f,length(float2(dx,dy)));
        const float trail=in.at.y<d.y&&in.at.y>d.y-.25f?(1-(d.y-in.at.y)/.25f)*(1-smoothstep(.2f,.5f,abs(across-sway))):0.0f;
        c=float4(float3(.45f*head+.05f*trail),.25f*head+.06f*trail);
    }
    const float middle=smoothstep(.12f,.3f,length(float2(in.at.x/f.size.x,in.at.y)-.5f)); // the sights stay clear
    return min(c,float4(1))*(middle*f.size.y);
}
)METAL"
