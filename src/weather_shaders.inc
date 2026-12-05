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
// The drops on the lens (weather_lens.inc) over the whole view. size: x the view's width over its
// height, y the clock, z the rain, w how wet the lens has got (0 to 1). Premultiplied: a little white
// light and a bright glint over a darker rim, so each drop reads as water on the glass.
struct LensFrame {float4 size;};
struct LensOut {float4 position [[position]];float2 uv;};
vertex LensOut lensVertex(uint id [[vertex_id]]){
    const float2 xy=float2((id==1)?3.0f:-1.0f,(id==2)?3.0f:-1.0f);LensOut out;out.position=float4(xy,0,1);out.uv=float2(xy.x*.5f+.5f,.5f-xy.y*.5f);return out;
}
// One layer of drops in squares `cell` of the view's height across; salt keeps the layers apart.
float4 lensDrops(float2 p,float cell,float time,float rain,float salt){
    const float2 square=floor(p/cell),inside=p/cell-square;const float x=square.x+salt*101.0f,y=square.y;
    const float life=lensDropLife(x,y,time,rain);if(life<=0)return float4(0);
    const float2 at=lensDropPlace(x,y,time);const float size=lensDropSize(x,y,time)*sqrt(life);
    const float2 n=(inside-at)/size;const float r=length(n);if(r>=1)return float4(0);
    const float rim=smoothstep(.55f,1.0f,r)*(1-smoothstep(.92f,1.0f,r));
    const float glint=1-smoothstep(0.0f,.32f,length(n-float2(-.35f,-.38f)));
    const float dark=.32f*rim*life,light=(.07f+.55f*glint)*life;
    return float4(float3(light),dark+light);
}
fragment float4 lensFragment(LensOut in [[stage_in]],constant LensFrame& f [[buffer(0)]]){
    const float2 p=float2(in.uv.x*f.size.x,in.uv.y); // in the view's heights
    const float time=f.size.y,rain=f.size.z;
    float4 c=lensDrops(p,.085f,time,rain,0)+lensDrops(p,.045f,time*1.13f,rain,1);
    const float column=floor(p.x/.03f),across=fract(p.x/.03f)-.5f; // the running drops, in columns
    const float y=lensRunnerAt(column,time,rain);
    if(y>=0){
        const float sway=.12f*sin(p.y*40+column),dx=(across-sway)/.22f,dy=(p.y-y)/.018f;
        const float head=1-smoothstep(.6f,1.0f,length(float2(dx,dy)));
        const float trail=p.y<y&&p.y>y-.25f?(1-(y-p.y)/.25f)*(1-smoothstep(.2f,.5f,abs(across-sway))):0.0f;
        c+=float4(float3(.45f*head+.05f*trail),.25f*head+.06f*trail);
    }
    const float middle=smoothstep(.12f,.3f,length(in.uv-.5f)); // the sights stay clear
    return min(c,float4(1))*(middle*f.size.w);
}
)METAL"
