// SPDX-License-Identifier: GPL-3.0-or-later
// OpenBF42's world owns the moving actor. The installed CE ANMs own the
// shape of its lower and upper meshes and the moving hip between them.
class EagleSoldierDraw {
    struct Clip { unsigned first,last;float duration,begin,end;uint32_t flags; };
    struct Corner { unsigned vertex;float2 uv; };
    struct Part {
        std::array<id<MTLTexture>,2> skin;
        id<MTLBuffer> indices;
        std::vector<Corner> corners;
    };
    struct Half {
        unsigned points;
        std::vector<float3> poses,anchors;
        std::vector<Part> parts;
    };
    std::array<Half,2> halves;
    std::vector<Clip> clips;
    std::vector<bf::M4> handSockets;
    id<MTLDevice> device;
    using PoseKey=std::array<unsigned,3>;
    std::map<PoseKey,std::vector<DrawBatch>> uploaded;
    static float3 point(bf::Reader& r){return {r.f32(),r.f32(),r.f32()};}
    unsigned sample(unsigned state,double seconds)const{
        const auto& c=clips.at(state);
        const double phase=(c.flags&2)?std::fmod(seconds/c.duration,1.):std::clamp(seconds/c.duration,0.,1.);
        return unsigned(std::lround(c.first+(c.last-c.first)*(c.begin+(c.end-c.begin)*phase)));
    }
public:
    std::map<unsigned,std::string> handMeshes;
    std::function<void(unsigned,unsigned,unsigned)> observedPose;
    template<class Texture> EagleSoldierDraw(id<MTLDevice> gpu,const bf::Bytes& data,const Texture& texture):device(gpu){
        bf::Reader r{data};
        bf::demand(r.u32()==0x31484543,"Invalid CE soldier mesh");
        const unsigned count=r.count(4096),states=r.count(256);
        bf::demand(count&&states>=64,"Incomplete CE soldier animation table");
        for(unsigned i=0;i<states;++i){
            Clip c{r.u16(),r.u16(),r.f32(),r.f32(),r.f32(),r.u32()};
            bf::demand(c.first<=c.last&&c.last<count&&c.duration>0&&c.begin>=0&&c.begin<=1&&c.end>=0&&c.end<=1,"Invalid CE soldier clip");
            clips.push_back(c);
        }
        std::map<std::string,id<MTLTexture>> skins;
        for(auto& half:halves){
            half.points=r.count(4096);
            const auto groups=r.count(128);
            bf::demand(half.points&&groups,"Missing CE soldier body part");
            for(unsigned i=0;i<groups;++i){
                Part part;
                for(auto& skin:part.skin){
                    auto path=r.string();
                    if(!skins.count(path))skins[path]=texture(path);
                    skin=skins.at(path);
                }
                const auto n=r.count(65535);
                bf::demand(n&&n%3==0,"Invalid CE soldier faces");
                std::vector<uint32_t> indices(n);
                for(unsigned j=0;j<n;++j){
                    Corner c{r.u16(),{r.f32(),r.f32()}};
                    bf::demand(c.vertex<half.points,"Invalid CE soldier vertex");
                    indices[j]=j;part.corners.push_back(c);
                }
                part.indices=[device newBufferWithBytes:indices.data() length:n*sizeof(uint32_t) options:MTLResourceStorageModeShared];
                bf::demand(part.indices!=nil,"Cannot allocate CE soldier topology");
                half.parts.push_back(std::move(part));
            }
            half.poses.reserve(size_t(count)*half.points);half.anchors.reserve(count);
            for(unsigned i=0;i<count;++i){
                half.anchors.push_back(point(r));
                for(unsigned j=0;j<half.points;++j)half.poses.push_back(point(r));
            }
        }
        if(r.p<data.size()){
            bf::demand(r.u32()==0x31574543,"Invalid CE hand animation");
            for(unsigned i=0;i<count;++i){
                bf::M4 socket=matrix_identity_float4x4;
                for(unsigned j=0;j<4;++j)socket.columns[j].xyz=point(r);
                handSockets.push_back(socket);
            }
            const auto n=r.count(32);
            for(unsigned i=0;i<n;++i){
                const auto slot=r.u32(); const auto mesh=r.string();
                bf::demand(handMeshes.emplace(slot,mesh).second,"Duplicate CE carried item mesh");
            }
        }
        bf::demand(r.p==data.size(),"Unexpected CE soldier animation data");
    }
    template<class Draw> void submit(const bf::SoldierPreview& actor,int team,int slot,bool plunger,double seconds,double fireSeconds,uint8_t opacity,const Draw& draw){
        if(opacity==0||(actor.state().object.flags&1))return;
        auto world=actor.state().object.worldTransform();
        const auto velocity=actor.state().physics.velocity;
        const auto forward=simd_dot(velocity,world.columns[2].xyz),side=simd_dot(velocity,world.columns[0].xyz);
        unsigned lower=0;
        if(actor.dead()){
            // 416d8a selects 0x38 for a hit without a direction. States
            // 11/12 skip the hit transition, so the death update selects 0x3a.
            const auto pose=actor.eagleWaterOrFallPose();
            lower=pose==11||pose==12?58:56;
            seconds=actor.eagleDeathSeconds();
        }
        else if(actor.eagleWaterOrFallPose())lower=actor.eagleWaterOrFallPose();
        else if(std::abs(side)>.2f&&std::abs(side)>std::abs(forward))lower=side>0?1:2;
        else if(std::abs(forward)>.2f)lower=forward>0?8:9;
        // State 0 is the standing breathing loop. Retain its original timing
        // on the unarmed actor. Weapon-ready poses have their own ANM slices.
        unsigned upper=lower;double upperSeconds=seconds;
        if(slot>0&&!actor.dead()&&!actor.eagleWaterOrFallPose()){
            // 42d660 chooses the project action, then the serialized
            // state table selects its ready pose (21,25,...).
            static constexpr unsigned ready[11]={0,45,21,25,29,25,33,37,41,63,44};
            upper=slot==9&&plunger?60:ready[std::min(slot,10)];
            upperSeconds=0;
            const auto fireState=upper==44||upper==45||upper==63?upper:upper+1;
            if(fireSeconds>=0&&fireSeconds<clips.at(fireState).duration){
                upper=fireState;upperSeconds=fireSeconds;
            }
        }
        const auto lo=sample(lower,seconds);
        const unsigned hi=sample(upper,upperSeconds);
        PoseKey key{lo,hi,team==2?1u:0u};
        auto cached=uploaded.find(key);
        if(cached==uploaded.end()){
            if(uploaded.size()>=64)uploaded.clear();
            auto& batches=uploaded[key];
            for(size_t role=0;role<halves.size();++role){
                const auto& half=halves[role];
                const auto first=size_t(role?hi:lo)*half.points;
                const float3 anchor=role?half.anchors[lo]:float3{0,0,0};
                for(const auto& part:half.parts){
                    std::vector<Vertex> out(part.corners.size());
                    for(size_t i=0;i<out.size();i+=3){
                        const auto a=half.poses[first+part.corners[i].vertex],b=half.poses[first+part.corners[i+1].vertex],c=half.poses[first+part.corners[i+2].vertex];
                        const auto normal=simd_cross(b-a,c-a);
                        const float len=simd_length(normal);
                        const float light=len>1e-6f?.5f+.5f*std::max(0.f,simd_dot(normal/len,simd_normalize(float3{-.5f,1,.4f}))):.5f;
                        for(unsigned j=0;j<3;++j){
                            const auto& corner=part.corners[i+j];
                            out[i+j]={simd_make_float4(half.poses[first+corner.vertex]+anchor,1),
                                {light,light,light,1},{corner.uv.x,corner.uv.y,0,0},{}};
                        }
                    }
                    DrawBatch batch{};
                    batch.count=out.size();batch.indices=part.indices;batch.texture=part.skin[key[2]];
                    batch.twoSided=true;batch.alphaTest=false;
                    batch.vertices=[device newBufferWithBytes:out.data() length:out.size()*sizeof(Vertex) options:MTLResourceStorageModeShared];
                    bf::demand(batch.vertices!=nil,"Cannot pose CE soldier geometry");
                    batches.push_back(batch);
                }
            }
            cached=uploaded.find(key);
        }
        // The OpenBF42 soldier's lowest support point is its foot reference.
        world.columns[3].xyz+=world.columns[1].xyz*actor.footOffsetY();
        draw("ce/player",float3{1,1,1},world,opacity,&cached->second);
        if(!actor.dead()&&lower!=10&&lower!=12){
            auto mesh=handMeshes.find(slot==9&&!plunger?11:slot);
            if(mesh!=handMeshes.end()){
                auto hand=handSockets.at(hi);
                hand.columns[3].xyz+=halves[1].anchors[lo];
                draw(mesh->second,float3{1,1,1},world*hand,opacity,nullptr);
            }
        }
        if(observedPose)observedPose(lo,hi,key[2]);
    }
};
