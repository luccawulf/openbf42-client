// SPDX-License-Identifier: GPL-3.0-or-later
R"METAL(
struct NormalMapLight {float4 direction,ambient,diffuse,secondaryDirection,secondaryColor,specularPower;};
float3 normalMapUnit(float3 v){return v*rsqrt(max(dot(v,v),1e-12f));}
float3 mappedMeshColor(float3 albedo,float4 sample,float3 x,float3 y,float3 z,float3 toEye,
                       constant NormalMapLight& light){
    const float3 local=sample.rgb*2-1;
    const float3 n=normalMapUnit(x*local.x+y*local.y+z*local.z);
    const float incidence=saturate(dot(n,light.direction.xyz));
    const float3 illumination=saturate(2*(light.ambient.rgb+incidence*light.diffuse.rgb+
        saturate(dot(n,light.secondaryDirection.xyz))*light.secondaryColor.rgb));
    float3 rgb=albedo*illumination;
    if(incidence>0 && light.specularPower.w>0 && sample.a>0){
        const float3 h=normalMapUnit(light.direction.xyz+normalMapUnit(toEye));
        // A shortened filtered normal indicates unresolved variation within the
        // pixel. Broaden and attenuate its highlight as it recedes.
        const float coherence=min(length(local),1.f);
        const float power=light.specularPower.w;
        const float filtered=power*coherence/max(coherence+power*(1-coherence),.0001f);
        const float highlight=pow(saturate(dot(n,h)),max(1.f,filtered))*(1+filtered)/(1+power);
        rgb+=light.specularPower.rgb*(sample.a*highlight);
    }
    return rgb;
}
struct NormalMapBasis {float4 x,y,z;};
struct NormalMapOut {float4 position [[position]];float3 eye,x,y,z;float2 uv;};
vertex NormalMapOut mappedMeshVertex(uint id [[vertex_id]],device const Vertex* vertices [[buffer(0)]],
        constant float4x4& mvp [[buffer(1)]],constant float4x4& normals [[buffer(4)]],
        constant float4x4& view [[buffer(6)]],device const NormalMapBasis* basis [[buffer(8)]],
        constant float& trackOffset [[buffer(16)]]) {
    NormalMapOut out;const Vertex v=vertices[id];const auto axes=basis[id];
    out.position=mvp*v.position;out.eye=(view*v.position).xyz;
    out.x=(normals*axes.x).xyz;out.y=(normals*axes.y).xyz;out.z=(normals*axes.z).xyz;
    out.uv=v.uv.xy+float2(0,trackOffset);return out;
}
fragment float4 mappedMeshFragment(NormalMapOut in [[stage_in]],texture2d<float> albedoMap [[texture(0)]],
        texture2d<float> normalMap [[texture(3)]],texture2d<float> glossMap [[texture(11)]],
        constant float2& options [[buffer(6)]],constant float& opacity [[buffer(2)]],
        constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
        constant float& alphaRef [[buffer(5)]],constant NormalMapLight& light [[buffer(9)]],
        sampler filter [[sampler(0)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]){
    const float4 albedo=albedoMap.sample(filter,in.uv);
    if(albedo.a<=alphaRef)discard_fragment();
    float4 material=normalMap.sample(filter,in.uv);
    if(options.x>0)material.a=glossMap.sample(filter,in.uv).a;
    const float3 rgb=mappedMeshColor(albedo.rgb,material,in.x,in.y,in.z,-in.eye,light);
    const float4 color=float4(rgb,opacity*(options.y>0?albedo.a:1.f));
    return worldFog(nightShade(color,in.position,in.eye.z,night),in.position,in.eye.z,fogRange,fogColor,air);
}
)METAL"
