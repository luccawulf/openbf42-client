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
// shelter (0.24.0): the roofs' corner where the world is drawn (x, z), 1 over their size (0: none), and the
// height their texture starts at: nothing is drawn under one.
struct RainFrame {float4x4 viewProjection;float4 eye,fall,colour,box,shelter;};
struct RainOut {float4 position [[position]];float across;float alpha;};
bool rainSheltered(float3 p,float4 shelter,texture2d<float> roofs){
    if(shelter.z<=0)return false;
    const float2 uv=(p.xz-shelter.xy)*shelter.z;
    if(any(uv<=0)||any(uv>=1))return false;
    const float top=roofs.read(uint2(uv*float(roofs.get_width()))).r*1023.f+shelter.w; // shelterRange
    return p.y<top-.2f;
}
float rainHash(uint n,uint salt){
    n=n*747796405u+salt*2891336453u;n=((n>>((n>>28u)+4u))^n)*277803737u;return float((n>>22u)^n)/4294967296.0f;
}
vertex RainOut rainVertex(uint vid [[vertex_id]],uint iid [[instance_id]],constant RainFrame& f [[buffer(0)]],texture2d<float> roofs [[texture(0)]]){
    RainOut out;out.position=float4(0,0,2,1);out.across=0;out.alpha=0; // behind the eye: not drawn
    if(rainHash(iid,9)>f.box.z)return out; // lighter rain: fewer of the streaks
    const float3 size=float3(f.box.x*2,f.box.y*2,f.box.x*2);
    const float speed=9+2*rainHash(iid,4);
    float3 p=float3(rainHash(iid,1),rainHash(iid,2),rainHash(iid,3))*size+f.fall.xyz*(f.eye.w*speed);
    p-=size*floor((p-f.eye.xyz)/size+.5f); // the box round the eye
    if(rainSheltered(p,f.shelter,roofs))return out;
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
// Snow (0.24.0): soft flakes in the same box, each drifting its own way as it falls; in a blizzard the wind
// drives them along and draws them out. fall: xyz how fast they go, metres a second, w their size.
struct SnowOut {float4 position [[position]];float2 at;float alpha;};
vertex SnowOut snowVertex(uint vid [[vertex_id]],uint iid [[instance_id]],constant RainFrame& f [[buffer(0)]],texture2d<float> roofs [[texture(0)]]){
    SnowOut out;out.position=float4(0,0,2,1);out.at=0;out.alpha=0;
    if(rainHash(iid,9)>f.box.z)return out;
    const float3 size=float3(f.box.x*2,f.box.y*2,f.box.x*2);
    const float own=rainHash(iid,4),turn=6.2831853f*rainHash(iid,5),t=f.eye.w;
    const float3 go=f.fall.xyz*(.75f+.5f*own);
    float3 p=float3(rainHash(iid,1),rainHash(iid,2),rainHash(iid,3))*size+go*t;
    p+=float3(sin(t*(.9f+own)+turn),.35f*sin(t*1.7f+turn*2),cos(t*(.7f+.8f*own)+turn))*.28f;
    p-=size*floor((p-f.eye.xyz)/size+.5f);
    if(rainSheltered(p,f.shelter,roofs))return out;
    const float3 toEye=f.eye.xyz-p;const float distance=max(length(toEye),.01f);const float3 look=toEye/distance;
    const float across=f.fall.w*(.6f+.8f*rainHash(iid,6))+distance*.0011f; // never under a pixel, so none shimmer
    float3 along=go-look*dot(go,look);const float speed=length(along);
    along=speed>1e-3f?along/speed:normalize(cross(look,float3(0,1,.01f)));
    const float3 side=cross(along,look);
    const float2 corner=float2((vid&1u)!=0?1.f:-1.f,vid>=2?1.f:-1.f);
    const float3 at=p+side*(corner.x*across)+along*(corner.y*across*(1+speed*.22f));
    out.position=f.viewProjection*float4(at,1);out.at=corner;
    const float edge=max(length(toEye.xz)/f.box.x,abs(toEye.y)/f.box.y);
    out.alpha=f.colour.a*saturate((distance-f.box.w*.5f)/.8f)*saturate((1-edge)/.35f);
    return out;
}
fragment float4 snowFragment(SnowOut in [[stage_in]],constant RainFrame& f [[buffer(0)]]){
    const float d=dot(in.at,in.at);if(d>=1)discard_fragment();
    return float4(f.colour.rgb,in.alpha*(1-d));
}
fragment float4 rainFragment(RainOut in [[stage_in]],constant RainFrame& f [[buffer(0)]]){
    return float4(f.colour.rgb,in.alpha*(1-abs(in.across)));
}
)METAL"
