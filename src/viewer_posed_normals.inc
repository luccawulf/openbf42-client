// SPDX-License-Identifier: GPL-3.0-or-later
// Positions are already posed by the skin/track owner. Transport the authored
// normal-map axes through the same deformed surface, preserving skew and sign.
struct PosedNormalTriangle {
    uint32_t a,b,c;
    float3x3 restTranspose;
    float area;
};

static bool poseSurface(float3 first,float3 second,float3& unit,float& area){
    const float3 cross=simd_cross(first,second);
    const float square=simd_length_squared(cross);
    if(square<=1e-12f*simd_length_squared(first)*simd_length_squared(second))return false;
    area=std::sqrt(square);unit=cross/area;
    return true;
}

static std::vector<PosedNormalTriangle> poseNormalTriangles(const std::vector<float3>& rest,
        const uint32_t* indices,size_t count){
    std::vector<PosedNormalTriangle> result;
    for(size_t i=0;i+2<count;i+=3){
        const auto a=indices[i],b=indices[i+1],c=indices[i+2];
        const auto u=rest.at(b)-rest.at(a),v=rest.at(c)-rest.at(a);
        float3 n;float area;
        if(poseSurface(u,v,n,area))result.push_back({a,b,c,simd_transpose(float3x3{u,v,n}),area});
    }
    return result;
}

static std::vector<NormalMapBasis> posedNormalFrames(const NormalMapBasis* rest,
        const std::vector<PosedNormalTriangle>& triangles,const std::vector<float3>& positions){
    std::vector<float3x3> changes(positions.size(),float3x3{});
    std::vector<float> weights(positions.size());
    for(const auto& face:triangles){
        const auto p=positions[face.a];
        const auto u=positions[face.b]-p,v=positions[face.c]-p;
        float3 n;float area;
        if(!poseSurface(u,v,n,area))continue;
        // F maps the two rest edges and unit face normal to this pose. Its
        // inverse transpose rotates a rigidly moving face exactly and handles
        // the stretch and shear at blended joints and suspension seams.
        const auto normalTransform=simd_transpose(simd_inverse(float3x3{u,v,n}))*face.restTranspose;
        for(auto i:{face.a,face.b,face.c}){
            for(unsigned k=0;k<3;++k)changes[i].columns[k]+=normalTransform.columns[k]*face.area;
            weights[i]+=face.area;
        }
    }
    std::vector<NormalMapBasis> result(positions.size());
    for(size_t i=0;i<result.size();++i){
        if(weights[i]<=0){result[i]=rest[i];continue;}
        const auto direction=[&](float4 axis){return simd_make_float4((changes[i]*axis.xyz)/weights[i],0);};
        result[i]={direction(rest[i].x),direction(rest[i].y),direction(rest[i].z)};
    }
    return result;
}

#ifdef __OBJC__
struct PosedNormalCache {
    id<MTLBuffer> restVertices,lastVertices,normalFrame;
    std::vector<PosedNormalTriangle> triangles;
    std::vector<float3> bindPositions,lastPositions;

    PosedNormalCache(const DrawBatch& batch,const bf::MeshPart& part):
        restVertices(batch.vertices),lastVertices(part.skinBindPositions.empty()?batch.vertices:nil),
        normalFrame(batch.normalFrame),bindPositions(part.skinBindPositions) {}

    static void attach(DrawBatch& batch,const bf::MeshPart& part){
        if(batch.normalFrame&&batch.normalTexture)
            batch.posedNormals=std::make_shared<PosedNormalCache>(batch,part);
    }

    id<MTLBuffer> frame(id<MTLDevice> device,const DrawBatch& batch){
        if(lastVertices==batch.vertices)return normalFrame;
        const size_t count=restVertices.length/sizeof(Vertex);
        bf::demand(count&&batch.vertices.length==restVertices.length&&
            (bindPositions.empty()||bindPositions.size()==count),"Posed mesh vertex count changed");
        const auto* rest=static_cast<const Vertex*>(restVertices.contents);
        auto restPosition=[&](size_t i){return bindPositions.empty()?float3(rest[i].position.xyz):bindPositions[i];};
        if(lastPositions.empty()){
            lastPositions.reserve(count);
            for(size_t i=0;i<count;++i)lastPositions.push_back(restPosition(i));
            triangles=poseNormalTriangles(lastPositions,static_cast<const uint32_t*>(batch.indices.contents),batch.count);
        }
        const auto* current=static_cast<const Vertex*>(batch.vertices.contents);
        bool moved=false,translated=true;
        const auto delta=current[0].position.xyz-restPosition(0);
        for(size_t i=0;i<count;++i){
            const auto p=current[i].position.xyz;
            moved|=simd::any(p!=lastPositions[i]);
            translated&=simd::all(p-restPosition(i)==delta);
            lastPositions[i]=p;
        }
        lastVertices=batch.vertices;
        if(moved){
            if(translated)normalFrame=batch.normalFrame;
            else{
                const auto* bases=static_cast<const NormalMapBasis*>(batch.normalFrame.contents);
                const auto frames=posedNormalFrames(bases,triangles,lastPositions);
                // Never overwrite buffers retained by submitted Metal commands.
                normalFrame=uploadNormalFrames(device,frames);
            }
        }
        return normalFrame;
    }
};
#endif
