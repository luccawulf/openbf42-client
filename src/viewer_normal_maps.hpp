// SPDX-License-Identifier: GPL-3.0-or-later
struct NormalMapBasis {float4 x,y,z;};
struct NormalMapLight {float4 direction,ambient,diffuse,secondaryDirection,secondaryColor,specularPower;};
static NormalMapLight makeNormalMapLight(const bf::StandardMeshLighting& light,float3 sun,float3 secondary,
        float3 diffuse,float3 ambient,float3 emissive,float3 specular,float power) {
    // RaCommon doubles ambient and diffuse in the pixel shader. The BFV
    // material binder supplies both at half strength.
    return {simd_make_float4(sun,0),simd_make_float4((light.ambient*ambient+emissive)*.5f,0),
        simd_make_float4(light.diffuse*diffuse*.5f,0),simd_make_float4(secondary,0),
        simd_make_float4(light.secondaryDiffuse*diffuse*.5f,0),simd_make_float4(light.specular*specular,power)};
}
static bool hasMeshNormalFrame(const bf::MeshPart& part){
    return part.lighting&&!part.normalMap.empty()&&(part.worldSpaceNormal||part.tangentFrame.size()==part.vertices.size());
}
static NormalMapBasis meshNormalFrame(const bf::MeshPart& part,size_t i){
    if(part.worldSpaceNormal)return {{part.normalMapXSign,0,0,0},{0,1,0,0},{0,0,1,0}};
    return {simd_make_float4(part.tangentFrame[i].tangent,0),
            simd_make_float4(part.tangentFrame[i].bitangent,0),simd_make_float4(part.vertices[i].normal,0)};
}
static void appendNormalFrames(std::vector<NormalMapBasis>& frames,const bf::MeshPart& part,const float4x4& matrix){
    const float3x3 linear{matrix.columns[0].xyz,matrix.columns[1].xyz,matrix.columns[2].xyz};
    const auto transform=transpose(inverse(linear));
    for(size_t i=0;i<part.vertices.size();++i){
        const auto axes=meshNormalFrame(part,i);
        frames.push_back({simd_make_float4(transform*axes.x.xyz,0),simd_make_float4(transform*axes.y.xyz,0),
                          simd_make_float4(transform*axes.z.xyz,0)});
    }
}
static id<MTLBuffer> uploadNormalFrames(id<MTLDevice> device,const std::vector<NormalMapBasis>& frames){
    auto buffer=[device newBufferWithBytes:frames.data() length:frames.size()*sizeof(NormalMapBasis) options:MTLResourceStorageModeShared];
    bf::demand(buffer!=nil,"Cannot upload mesh normal frames");
    return buffer;
}
