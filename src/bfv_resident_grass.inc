// SPDX-License-Identifier: GPL-3.0-or-later
// Optional whole-map presentation. The ordinary BFV patch generator remains
// the sole owner of positions, scale, orientation, spacing and species choice.
struct BfvResidentGrass {
    struct Corner {float x,y,z,u,v;};
    static_assert(sizeof(Corner)==5*sizeof(float));
    struct Pose {float4 x,y,z;};
    struct Model {id<MTLBuffer> vertices,indices;NSUInteger count;bf::GeometryBounds bounds;};
    struct Range {size_t model,first,count;};
    struct Block {bf::GeometryBounds bounds;std::vector<Range> ranges;};
    std::vector<Model> models;
    std::vector<Block> blocks;
    id<MTLBuffer> poses;
    size_t total=0,drawn=0;

    BfvResidentGrass(const BfvUndergrowthDraw& source,const bf::Terrain& terrain,id<MTLDevice> device){
        std::map<std::string,size_t> ids;
        for(const auto& [name,mesh]:source.meshes){
            const auto& part=mesh.parts.front();
            if(part.indices.empty()||part.vertices.empty())continue;
            std::vector<Corner> corners;
            corners.reserve(part.vertices.size());
            for(const auto& v:part.vertices){
                corners.push_back({v.position.x,v.position.y,v.position.z,v.uv.x,v.uv.y});
            }
            Model model;
            model.vertices=[device newBufferWithBytes:corners.data() length:corners.size()*sizeof(Corner) options:MTLResourceStorageModeShared];
            model.indices=[device newBufferWithBytes:part.indices.data() length:part.indices.size()*sizeof(uint32_t) options:MTLResourceStorageModeShared];
            bf::demand(model.vertices&&model.indices,"Cannot allocate resident grass mesh");
            model.count=part.indices.size();model.bounds=mesh.bounds;
            ids.emplace(name,models.size());models.push_back(model);
        }
        const float width=source.patchWidth,world=terrain.worldSize;
        const int count=int(std::ceil(world/width));
        bf::demand(count>0&&size_t(count)*count<=16*1024*1024,"Resident grass dimensions exceed the supported patch grid");
        // Scan the material map once. Mark every generator patch that overlaps
        // a painted texel, including texels straddling a fractional edge.
        std::array<bool,16> planted{};
        for(size_t i=0;i<planted.size();++i)planted[i]=!source.materials[i].empty();
        std::vector<uint8_t> occupied(size_t(count)*count);
        const double patchesPerTexel=double(world)/(double(width)*source.side);
        for(unsigned z=0;z<source.side;++z){
            const unsigned firstZ=std::min(count-1,int(z*patchesPerTexel));
            const unsigned lastZ=std::min(count-1,int((z+1)*patchesPerTexel));
            const auto* row=source.map.data()+size_t(z)*source.side;
            for(unsigned x=0;x<source.side;){
                if(!planted[row[x]]){++x;continue;}
                const int start=std::min(count-1,int(x*patchesPerTexel));
                do{++x;}while(x<source.side&&planted[row[x]]);
                const int last=std::min(count-1,int(x*patchesPerTexel));
                for(unsigned j=firstZ;j<=lastZ;++j)std::fill_n(occupied.begin()+size_t(j)*count+start,last-start+1,1);
            }
        }
        const float3 center={world*.5f,0,world*.5f};
        std::vector<Pose> packed;
        std::vector<std::vector<Pose>> grouped(models.size());
        // Merge adjacent generator patches for submission without changing any
        // seed or any plant. Only whole blocks outside the view can be skipped.
        constexpr int span=4;
        for(int z=0;z<count;z+=span)for(int x=0;x<count;x+=span){
            Block block{{float3(INFINITY),float3(-INFINITY)},{}};
            for(int j=z;j<std::min(count,z+span);++j)for(int i=x;i<std::min(count,x+span);++i){
                if(!occupied[size_t(j)*count+i])continue;
                for(const auto& plant:source.placements({i,j},terrain)){
                    if(plant.position.x>=world||plant.position.z>=world)continue;
                    const auto found=ids.find(plant.type->name);
                    if(found==ids.end())continue;
                    const auto id=found->second;
                    const float3 a=plant.right*plant.scale,b=plant.up*plant.scale,c=plant.forward*plant.scale;
                    const float3 t=plant.position-center;
                    grouped[id].push_back({simd_make_float4(a,t.x),simd_make_float4(b,t.y),simd_make_float4(c,t.z)});
                    const auto& box=models[id].bounds;
                    const auto mid=(box.maximum+box.minimum)*.5f,half=(box.maximum-box.minimum)*.5f;
                    const auto pos=t+a*mid.x+b*mid.y+c*mid.z;
                    const auto extent=simd_abs(a)*half.x+simd_abs(b)*half.y+simd_abs(c)*half.z;
                    block.bounds.minimum=simd_min(block.bounds.minimum,pos-extent);
                    block.bounds.maximum=simd_max(block.bounds.maximum,pos+extent);
                }
            }
            for(size_t id=0;id<grouped.size();++id){
                auto& batch=grouped[id];
                if(batch.empty())continue;
                block.ranges.push_back({id,packed.size(),batch.size()});
                packed.insert(packed.end(),batch.begin(),batch.end());batch.clear();
            }
            if(!block.ranges.empty())blocks.push_back(std::move(block));
        }
        total=packed.size();
        if(total){
            poses=[device newBufferWithBytes:packed.data() length:total*sizeof(Pose) options:MTLResourceStorageModeShared];
            bf::demand(poses,"Cannot allocate resident grass transforms");
        }
    }

    void draw(id<MTLRenderCommandEncoder> enc,const float4x4& clip,float world){
        drawn=0;
        if(!total)return;
        const float inverseWorld=1.f/world;
        [enc setVertexBuffer:poses offset:0 atIndex:7];
        [enc setVertexBytes:&inverseWorld length:sizeof(inverseWorld) atIndex:8];
        const float2 coverage={1,100.f/255.f};
        [enc setFragmentBytes:&coverage length:sizeof(coverage) atIndex:2];
        for(const auto& block:blocks){
            if(boundsOutsideClip(block.bounds,clip))continue;
            for(const auto& range:block.ranges){
                const auto& mesh=models[range.model];
                [enc setVertexBuffer:mesh.vertices offset:0 atIndex:0];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:mesh.count indexType:MTLIndexTypeUInt32
                    indexBuffer:mesh.indices indexBufferOffset:0 instanceCount:range.count baseVertex:0 baseInstance:range.first];
                drawn+=range.count;
            }
        }
    }
};
