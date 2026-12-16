// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Shared by the six authored near/far canopy meshes. The GPU reads one
// immutable set of transforms per submission, including across overlapping LODs.
struct BfvForestPose {
    float4x4 matrix;
    float4 fade;
};
struct BfvForestDraw {
    struct MaterialBatch : DrawBatch {float3 ambient,selfIllum;};
    struct Geometry {std::vector<MaterialBatch> batches;std::array<std::vector<BfvForestPose>,2> visible;};
    struct Tree {size_t near,far,transition;float radius;float4x4 matrix;};
    struct Patch {
        float3 origin;
        bf::GeometryBounds bounds={float3(INFINITY),float3(-INFINITY)};
        std::vector<Tree> trees;
    };
    std::vector<Geometry> geometry;
    std::vector<Patch> patches;
    id<MTLRenderPipelineState> solid=nil,blended=nil,mappedSolid=nil,mappedBlended=nil;
    size_t nearCount=0,farCount=0;
    bool hidden=false,resident=false;

    void preparePipelines(id<MTLDevice> device,id<MTLLibrary> library,MTLRenderPipelineDescriptor* base){
        MTLRenderPipelineDescriptor* d=[base copy];
        d.vertexFunction=[library newFunctionWithName:@"bfvForestVertex"];
        d.fragmentFunction=[library newFunctionWithName:@"bfvForestFragment"];
        NSError* error=nil;
        solid=[device newRenderPipelineStateWithDescriptor:d error:&error];
        if(!solid)throw std::runtime_error(error.localizedDescription.UTF8String);
        auto color=d.colorAttachments[0];
        color.blendingEnabled=YES;
        color.sourceRGBBlendFactor=MTLBlendFactorSourceAlpha;
        color.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        color.sourceAlphaBlendFactor=MTLBlendFactorOne;
        color.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        blended=[device newRenderPipelineStateWithDescriptor:d error:&error];
        if(!blended)throw std::runtime_error(error.localizedDescription.UTF8String);
        d.vertexFunction=[library newFunctionWithName:@"bfvMappedForestVertex"];
        d.fragmentFunction=[library newFunctionWithName:@"bfvMappedForestFragment"];
        mappedBlended=[device newRenderPipelineStateWithDescriptor:d error:&error];
        if(!mappedBlended)throw std::runtime_error(error.localizedDescription.UTF8String);
        color.blendingEnabled=NO;
        mappedSolid=[device newRenderPipelineStateWithDescriptor:d error:&error];
        if(!mappedSolid)throw std::runtime_error(error.localizedDescription.UTF8String);
    }

    template<class Texture,class NormalTexture>
    void load(id<MTLDevice> device,const bf::Scene& scene,const bf::Terrain& terrain,Texture&& texture,NormalTexture&& normalTexture){
        if(!scene.bfvForest)return;
        const float width=scene.bfvForest->patchSize;
        std::map<std::string,size_t> meshes;
        std::map<std::pair<int,int>,size_t> cells;
        std::map<std::string,id<MTLTexture>> images;
        std::map<std::string,id<MTLTexture>> normalImages;
        auto meshIndex=[&](const std::string& name){
            const auto [it,added]=meshes.emplace(name,geometry.size());
            if(!added)return it->second;
            auto& result=geometry.emplace_back();
            for(const auto& part:scene.meshes.at(name).parts){
                if(part.indices.empty())continue;
                MaterialBatch batch;
                std::vector<Vertex> verts;verts.reserve(part.vertices.size());
                for(const auto& v:part.vertices)verts.push_back({simd_make_float4(v.position,1),simd_make_float4(v.normal,0),
                    {v.uv.x,v.uv.y,0,0},{}});
                auto& tex=images[part.texture];if(!tex)tex=texture(part.texture);
                batch.texture=tex;
                if(hasMeshNormalFrame(part)){
                    auto [image,added]=normalImages.try_emplace(part.normalMap,nil);
                    if(added)image->second=normalTexture(part.normalMap);
                    if((batch.normalTexture=image->second)){
                        std::vector<NormalMapBasis> frames;frames.reserve(part.vertices.size());
                        for(size_t i=0;i<part.vertices.size();++i)frames.push_back(meshNormalFrame(part,i));
                        batch.normalFrame=uploadNormalFrames(device,frames);
                        bf::demand(batch.normalFrame!=nil,"Cannot upload BFV forest normal-map frames");
                        if(!part.glossMap.empty()){
                            auto [gloss,newGloss]=normalImages.try_emplace(part.glossMap,nil);
                            if(newGloss)gloss->second=normalTexture(part.glossMap);
                            batch.glossTexture=gloss->second;
                        }
                    }
                }
                batch.vertices=[device newBufferWithBytes:verts.data() length:verts.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
                batch.indices=[device newBufferWithBytes:part.indices.data() length:part.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
                bf::demand(batch.vertices&&batch.indices&&tex,"Cannot upload BFV canopy geometry or texture");
                batch.count=part.indices.size();batch.transparent=part.transparent;batch.depthWrite=part.depthWrite;
                batch.twoSided=part.twoSided;batch.alphaTestRef=part.alphaTest?part.alphaTestRef:-1.f;
                batch.materialDiffuse=part.materialDiffuse;batch.directionalLighting=part.lighting;
                batch.ambient=part.materialAmbient;batch.selfIllum=part.selfIllum;
                batch.lightingSpecular=part.lightingSpecular;batch.materialSpecular=part.materialSpecular;
                batch.materialSpecularPower=part.materialSpecularPower;
                result.batches.push_back(batch);
            }
            return it->second;
        };
        for(const auto& instance:scene.instances){
            if(!instance.bfvForest)continue;
            const auto& node=*instance.bfvForest;
            const auto [cell,added]=cells.emplace(std::pair{node.patchX,node.patchZ},patches.size());
            if(added){
                const float x=node.patchX*width,z=node.patchZ*width;
                auto& p=patches.emplace_back();
                p.origin={x,terrain.facetedCollisionSurfaceAt(x+width*.5f,z+width*.5f).height,z};
            }
            auto& p=patches[cell->second];
            p.trees.push_back({meshIndex(instance.mesh),meshIndex(node.farMesh),meshIndex(node.farMesh+"#transition"),node.radius,instance.matrix});
            // Combined bounds retain tilted, scaled trees on either side of the
            // generating cell and independently authored bounds of both LODs.
            for(const auto* key:{&instance.mesh,&node.farMesh}){
                const auto& b=scene.meshes.at(*key).bounds;
                for(int corner=0;corner<8;++corner){
                    const auto v=instance.matrix*float4{corner&1?b.maximum.x:b.minimum.x,
                        corner&2?b.maximum.y:b.minimum.y,corner&4?b.maximum.z:b.minimum.z,1};
                    p.bounds.minimum=simd_min(p.bounds.minimum,v.xyz);p.bounds.maximum=simd_max(p.bounds.maximum,v.xyz);
                }
            }
        }
    }

    void draw(id<MTLRenderCommandEncoder> enc,id<MTLDevice> device,id<MTLDepthStencilState> depth,
              id<MTLDepthStencilState> readDepth,const bf::BfvForestSettings& settings,
              float3 eye,float extent,const float4x4& mvp,const float4x4& view,float zoom,
              const bf::StandardMeshLighting& lighting,bool normalMaps){
        nearCount=farCount=0;
        if(hidden||patches.empty())return;
        const auto offset=float3{extent*.5f,0,extent*.5f};
        auto clip=mvp;clip.columns[3]=mvp*simd_make_float4(-offset,1);
        for(auto& mesh:geometry)for(auto& group:mesh.visible)group.clear();
        const float nearRange=settings.viewDistance*settings.closeDistPercentage*settings.closeDistLodFactor*zoom;
        for(const auto& p:patches){
            // BFV 0x75dc00 compares the four corners at the terrain height
            // under the centre of the patch. The vertical component is weighted .2.
            if(boundsOutsideClip(p.bounds,clip))continue;
            if(!resident){
                const float2 delta=simd_abs(eye.xz-p.origin.xz);
                const float2 toCorner=simd_min(delta,simd_abs(eye.xz-(p.origin.xz+settings.patchSize)));
                const float dy=(eye.y-p.origin.y)*.2f;
                const float d=std::sqrt(simd_length_squared(toCorner)+dy*dy)/settings.viewDistance;
                // OverGrowthPatch::render (0x71d7c0) accepts the common patch
                // fade argument but submits a literal opacity of one.
                if(d>=1.f)continue;
            }
            for(const auto& tree:p.trees){
                float ratio=0,t=1;
                if(!resident){
                    const float radius=nearRange+tree.radius;
                    ratio=simd_distance_squared(eye,tree.matrix.columns[3].xyz)/(radius*radius);
                    // 0x71c235..0x71c471 uses squared distances and two folded
                    // ramps. Both geometries draw at the midpoint of the transition.
                    t=ratio>=1?0.f:settings.closeDistFade>0?std::min(1.f,(1.f-ratio)/settings.closeDistFade):1.f;
                }
                BfvForestPose pose{tree.matrix,{}};
                pose.matrix.columns[3].xyz-=offset;
                if(t>0){
                    pose.fade.x=std::min(2.f*t,1.f);
                    geometry[tree.near].visible[pose.fade.x<1.f].push_back(pose);++nearCount;
                }
                if(t<1){
                    pose.fade.x=std::min(2.f*(1.f-t),1.f);
                    // The individual M2 keeps its own material until the near
                    // render loop hands it off to the shared overgrowth shader.
                    auto& model=geometry[ratio<1.f?tree.transition:tree.far];
                    model.visible[pose.fade.x<1.f].push_back(pose);++farCount;
                }
            }
        }
        if(!nearCount&&!farCount)return;
        [enc setVertexBytes:&mvp length:sizeof(mvp) atIndex:1];
        [enc setVertexBytes:&view length:sizeof(view) atIndex:6];
        [enc setFrontFacingWinding:MTLWindingClockwise];
        const float4 light[]={simd_make_float4(lighting.sunDirection,0),simd_make_float4(lighting.ambient+lighting.globalAmbient,0),
                              simd_make_float4(lighting.diffuse,0),simd_make_float4(lighting.specular,0),simd_make_float4(eye-offset,1)};
        [enc setVertexBytes:light length:sizeof(light) atIndex:3];
        // One immutable buffer per submission. Further frames may prepare while Metal draws.
        auto poses=[device newBufferWithLength:(nearCount+farCount)*sizeof(BfvForestPose)
                     options:MTLResourceStorageModeShared|MTLResourceCPUCacheModeWriteCombined];
        bf::demand(poses!=nil,"Cannot allocate visible BFV canopy transforms");
        size_t first=0;
        for(const auto& mesh:geometry)for(const auto& group:mesh.visible){
            if(group.empty())continue;
            const bool fading=group.front().fade.x<1.f;
            const size_t bytes=group.size()*sizeof(BfvForestPose);
            std::memcpy(static_cast<uint8_t*>(poses.contents)+first,group.data(),bytes);
            [enc setVertexBuffer:poses offset:first atIndex:7];first+=bytes;
            for(const auto& batch:mesh.batches){
                const bool mapped=normalMaps&&batch.normalTexture&&batch.normalFrame;
                const bool blend=batch.transparent||fading;
                [enc setRenderPipelineState:mapped?(blend?mappedBlended:mappedSolid):(blend?blended:solid)];
                [enc setDepthStencilState:batch.depthWrite?depth:readDepth];
                [enc setCullMode:batch.twoSided?MTLCullModeNone:MTLCullModeBack];
                const float4 material[]={simd_make_float4(batch.materialDiffuse,batch.directionalLighting?1.f:0.f),
                    simd_make_float4(batch.ambient,0),simd_make_float4(batch.selfIllum,0),
                    simd_make_float4(batch.materialSpecular,batch.lightingSpecular?batch.materialSpecularPower:0.f)};
                [enc setVertexBytes:&material length:sizeof(material) atIndex:4];
                [enc setFragmentBytes:&batch.alphaTestRef length:sizeof(float) atIndex:5];
                [enc setFragmentTexture:batch.texture atIndex:0];
                if(mapped){
                    const auto illumination=makeNormalMapLight(lighting,lighting.sunDirection,lighting.secondaryDirection,
                        batch.materialDiffuse,batch.ambient,batch.selfIllum,batch.materialSpecular,
                        batch.lightingSpecular?batch.materialSpecularPower:0.f);
                    [enc setFragmentTexture:batch.normalTexture atIndex:3];
                    const uint32_t hasGloss=batch.glossTexture?1:0;
                    [enc setFragmentTexture:batch.glossTexture?batch.glossTexture:batch.normalTexture atIndex:11]; // 4 holds the sun shadows all frame
                    [enc setFragmentBytes:&hasGloss length:sizeof(hasGloss) atIndex:6];
                    [enc setFragmentBytes:&illumination length:sizeof(illumination) atIndex:9];
                    [enc setVertexBuffer:batch.normalFrame offset:0 atIndex:8];
                }
                [enc setVertexBuffer:batch.vertices offset:0 atIndex:0];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:batch.count indexType:MTLIndexTypeUInt32
                               indexBuffer:batch.indices indexBufferOffset:0 instanceCount:group.size()];
            }
        }
    }
};
