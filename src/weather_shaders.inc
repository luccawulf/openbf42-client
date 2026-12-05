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
)METAL"
