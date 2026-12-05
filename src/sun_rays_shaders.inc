// SPDX-License-Identifier: GPL-3.0-or-later
// Sun rays (0.15.0, sun_rays.hpp and sun_rays_draw.inc): the sky's mark, the walk toward the sun, and
// the rays laid over the next frame.
R"METAL(
struct SunRayOut {float4 position [[position]];float2 uv;};
// A triangle over the whole view at the far plane (0 in the reversed depth).
vertex SunRayOut sunRayVertex(uint id [[vertex_id]]) {
    const float2 xy=float2((id==1)?3.0f:-1.0f,(id==2)?3.0f:-1.0f);
    return {float4(xy,0,1),float2(xy.x*.5f+.5f,.5f-xy.y*.5f)};
}
// Only where nothing was drawn (the depth test runs first, and leaves the sky): its mark, at half size.
[[early_fragment_tests]] fragment void sunRayMaskFragment(SunRayOut in [[stage_in]],texture2d<half,access::write> mask [[texture(0)]]) {
    const uint2 at=min(uint2(in.position.xy)/2u,uint2(mask.get_width()-1,mask.get_height()-1));
    mask.write(half4(1),at);
}
// sun: its place on the screen (0 to 1, y down), the view's width over its height, 1 for the rays through
// cloud gaps alone (laid over the open sky: the pixel's own cloud hides them, as clouds write no depth);
// march: steps, how far toward the sun they reach (1 all the way), how each step counts less than the
// last, 1 when the volumetric clouds' light is bound (its alpha the light let through).
struct SunRayFrame {float4 sun,march;};
fragment float4 sunRayFragment(SunRayOut in [[stage_in]],constant SunRayFrame& f [[buffer(0)]],
                               texture2d<float> mask [[texture(0)]],texture2d<float> clouds [[texture(1)]]) {
    constexpr sampler edge(coord::normalized,address::clamp_to_edge,filter::linear);
    const int steps=int(f.march.x);const float2 step=(f.sun.xy-in.uv)*(f.march.y/f.march.x);
    float2 p=in.uv;float weight=1,sum=0,total=0;
    for(int i=0;i<steps;++i){
        p+=step;float open=mask.sample(edge,p).r;
        if(f.march.w>0)open*=clouds.sample(edge,p).a;
        sum+=open*weight;total+=weight;weight*=f.march.z;
    }
    const float2 d=(in.uv-f.sun.xy)*float2(f.sun.z,1);
    float near=1/(1+dot(d,d)*6); // brightest by the sun
    if(f.sun.w>0&&f.march.w>0)near*=clouds.sample(edge,in.uv).a;
    return float4(sum/max(total,1e-4f)*near,0,0,1);
}
// colour: the rays' colour times their strength; shift.xy: where last frame's sun was minus where it is.
struct SunRayLay {float4 colour,shift;};
fragment float4 sunRayCompositeFragment(SunRayOut in [[stage_in]],constant SunRayLay& l [[buffer(0)]],texture2d<float> rays [[texture(0)]]) {
    constexpr sampler edge(coord::normalized,address::clamp_to_edge,filter::linear);
    const float r=rays.sample(edge,in.uv+l.shift.xy).r;
    return float4(l.colour.rgb*r,1);
}
)METAL"
