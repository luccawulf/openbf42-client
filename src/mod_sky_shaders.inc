// SPDX-License-Identifier: GPL-3.0-or-later
R"METAL(
struct CloudFrame {float4 right,up,forward,layer;};
struct CloudOut {float4 position [[position]];float3 ray;};
vertex CloudOut cloudVertex(uint id [[vertex_id]],constant CloudFrame& f [[buffer(0)]]) {
    float2 xy=float2((id==1)?3.0:-1.0,(id==2)?3.0:-1.0);
    return {float4(xy,0,1),f.forward.xyz+xy.x*f.right.xyz+xy.y*f.up.xyz};
}
fragment float4 cloudFragment(CloudOut in [[stage_in]],constant CloudFrame& f [[buffer(0)]],
                             texture2d<float> density [[texture(0)]],sampler filter [[sampler(0)]]) {
    float3 ray=normalize(in.ray);
    if(ray.y*f.layer.z<=0) return float4(0);
    float2 uv=f.layer.xy+ray.xz*(f.layer.z/ray.y);
    float thickness=density.sample(filter,uv).a;
    float alpha=f.layer.w*smoothstep(.12,.38,abs(ray.y))*smoothstep(.07,.84,thickness);
    return float4(mix(float3(.89,.91,.94),float3(.99,.99,1),thickness),alpha);
}
// Dawn over the painted sky (0.15.0): warm at the horizon, darker blue up high, brightest toward the
// sun. horizon.w how much of it; sun.xyz the sun's direction, w its glow.
struct DawnSky {float4 horizon,zenith,sun;};
fragment float4 dawnSkyFragment(CloudOut in [[stage_in]],constant DawnSky& d [[buffer(1)]]) {
    const float3 ray=normalize(in.ray);const float up=saturate(ray.y);
    float3 c=mix(d.horizon.rgb,d.zenith.rgb,smoothstep(0.0f,.45f,up));
    const float glow=pow(saturate(dot(ray,d.sun.xyz)),6.0f)*d.sun.w;
    return float4(c+d.horizon.rgb*glow,saturate(d.horizon.w*(1-.35f*smoothstep(0.0f,.7f,up))+.25f*glow));
}
// volumetric: 1 when the volumetric clouds' light is bound (texture 2), its transmittance read at the sun.
struct OpticsSample {float2 cloudUV;float cloudOpacity,volumetric;float2 sunUV,unused;};
fragment float4 opticsFragment(MenuOut in [[stage_in]],texture2d<float> atlas [[texture(0)]],
                               texture2d<float> clouds [[texture(1)]],texture2d<float> volumetric [[texture(2)]],constant OpticsSample& s [[buffer(0)]]) {
    constexpr sampler clamped(coord::normalized,address::clamp_to_edge,filter::linear);
    constexpr sampler repeated(coord::normalized,address::repeat,filter::linear);
    float cover=s.cloudOpacity*smoothstep(.07,.84,clouds.sample(repeated,s.cloudUV).a);
    const float seen=s.volumetric>0?mix(1.0f,volumetric.sample(clamped,s.sunUV).a,s.volumetric):1.0f;
    return float4(in.color.rgb,in.color.a*atlas.sample(clamped,in.uv).a*(1-cover)*seen);
}
)METAL"
