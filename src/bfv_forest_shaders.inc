// SPDX-License-Identifier: GPL-3.0-or-later
R"METAL(
struct BfvForestPose {float4x4 matrix;float4 fade;};
vertex Out bfvForestVertex(uint id [[vertex_id]],uint instance [[instance_id]],device const Vertex* vertices [[buffer(0)]],
    constant float4x4& mvp [[buffer(1)]],constant float4* light [[buffer(3)]],constant float4* material [[buffer(4)]],
    constant float4x4& view [[buffer(6)]],device const BfvForestPose* poses [[buffer(7)]]) {
    const Vertex v=vertices[id];const BfvForestPose p=poses[instance];
    const float4 pos=p.matrix*v.position;
    // The cross products on inclines leave an orthogonal basis with unequal
    // axis lengths. Apply its inverse transpose to the mesh normal.
    const float3 x=p.matrix[0].xyz,y=p.matrix[1].xyz,z=p.matrix[2].xyz;
    const float3 normal=x*(v.color.x/max(dot(x,x),1e-12f))+y*(v.color.y/max(dot(y,y),1e-12f))
                        +z*(v.color.z/max(dot(z,z),1e-12f));
    const float3 N=normal*rsqrt(max(dot(normal,normal),1e-12f));
    const float incidence=max(0.f,dot(N,light[0].xyz));
    float3 lit=material[2].xyz+light[1].xyz*material[1].xyz+light[2].xyz*material[0].xyz*incidence;
    if(incidence>0 && material[3].w>0){
        const float3 E=light[4].xyz-pos.xyz;
        const float3 H=light[0].xyz+E*rsqrt(max(dot(E,E),1e-12f));
        const float highlight=pow(saturate(dot(N,H)*rsqrt(max(dot(H,H),1e-12f))),material[3].w);
        lit+=light[3].xyz*material[3].xyz*highlight;
    }
    Out out;out.position=mvp*pos;out.fogDepth=(view*pos).z;out.uv=v.uv;
    out.color=float4(material[0].w>0?saturate(lit):float3(1),p.fade.x);
    return out;
}
fragment float4 bfvForestFragment(Out in [[stage_in]],texture2d<float> tex [[texture(0)]],sampler filter [[sampler(0)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],constant float& alphaRef [[buffer(5)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    float4 color=tex.sample(filter,in.uv.xy);
    color.a*=in.color.a;
    if(color.a<=max(0.f,alphaRef))discard_fragment();
    return worldFog(nightShade(float4(airDusted(color.rgb*in.color.rgb,air),color.a),in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
struct BfvForestNormalFrame {float4 x,y,z;};
struct BfvForestLitOut {
    float4 position [[position]];
    float2 uv;
    float fogDepth,fade;
    float3 axisX,axisY,axisZ,toEye;
};
vertex BfvForestLitOut bfvMappedForestVertex(uint id [[vertex_id]],uint instance [[instance_id]],
    device const Vertex* vertices [[buffer(0)]],constant float4x4& mvp [[buffer(1)]],
    constant float4* light [[buffer(3)]],constant float4x4& view [[buffer(6)]],
    device const BfvForestPose* poses [[buffer(7)]],device const BfvForestNormalFrame* frames [[buffer(8)]]) {
    const BfvForestPose pose=poses[instance];
    const float4 pos=pose.matrix*vertices[id].position;
    // The BFV generator keeps these instance axes mutually perpendicular.
    // Carry the whole local normal frame through the inverse transpose so
    // signed and differently scaled incline axes survive interpolation.
    const float3 x=pose.matrix[0].xyz,y=pose.matrix[1].xyz,z=pose.matrix[2].xyz;
    const float3x3 normals(x/max(dot(x,x),1e-12f),y/max(dot(y,y),1e-12f),z/max(dot(z,z),1e-12f));
    const BfvForestNormalFrame frame=frames[id];
    BfvForestLitOut out;
    out.position=mvp*pos;out.fogDepth=(view*pos).z;out.uv=vertices[id].uv.xy;out.fade=pose.fade.x;
    out.axisX=normals*frame.x.xyz;out.axisY=normals*frame.y.xyz;out.axisZ=normals*frame.z.xyz;
    out.toEye=light[4].xyz-pos.xyz;
    return out;
}
fragment float4 bfvMappedForestFragment(BfvForestLitOut in [[stage_in]],texture2d<float> colorMap [[texture(0)]],
    texture2d<float> normalMap [[texture(3)]],texture2d<float> glossMap [[texture(11)]],
    sampler filter [[sampler(0)]],constant NormalMapLight& light [[buffer(9)]],constant uint& hasGloss [[buffer(6)]],
    constant float4& fogRange [[buffer(3)]],constant float4& fogColor [[buffer(4)]],
    constant float& alphaRef [[buffer(5)]],device const NightFrame& night [[buffer(12)]],constant AtmosphereFrame& air [[buffer(17)]]) {
    const float4 albedo=colorMap.sample(filter,in.uv);
    const float alpha=albedo.a*in.fade;
    if(alpha<=max(0.f,alphaRef))discard_fragment();
    float4 material=normalMap.sample(filter,in.uv);
    if(hasGloss!=0)material.a=glossMap.sample(filter,in.uv).a;
    const float3 lit=mappedMeshColor(albedo.rgb,material,in.axisX,in.axisY,in.axisZ,in.toEye,light);
    return worldFog(nightShade(float4(airDusted(lit,air),alpha),in.position,in.fogDepth,night),in.position,in.fogDepth,fogRange,fogColor,air);
}
)METAL"
