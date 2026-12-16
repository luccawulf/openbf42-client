// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scene.hpp"
#include "terrain.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
#include <sstream>

namespace bf {
struct NightLight {
    simd::float4 positionRadius{},colorCone{},directionGlow{};
    simd::float4 roomAxes[3]{}; // Unit room coordinates relative to the lamp.
};
constexpr unsigned nightTileSize=96;
constexpr unsigned goggleExposureBands=5;
// Input is a source in eye space. An omnidirectional bulb lifts the black
// level. Only a sufficiently bright beam aimed into the tube can saturate it.
inline float nightGoggleExposure(const NightLight& light,V3 emission){
    const V3 p=light.positionRadius.xyz;
    const float distance=simd_length(p);
    if(distance<=.65f||p.z<=0)return 0;
    const V3 eyeToLight=p/distance;
    const float luminance=simd_dot(emission,V3{.25f,.56f,.19f});
    const float reach=light.positionRadius.w;
    const float spill=(1-simd_smoothstep(reach*.4f,std::max(32.f,reach*2),distance))*
        (.08f+.32f*simd_smoothstep(.08f,1.8f,luminance))*eyeToLight.z;
    if(light.colorCone.w<=0)return spill;
    const float facing=simd_dot(light.directionGlow.xyz,-eyeToLight);
    const float cone=simd_smoothstep(std::max(.94f,light.colorCone.w),.997f,facing);
    const float direct=cone*simd_smoothstep(.90f,.985f,eyeToLight.z)*
        (1-simd_smoothstep(reach*.22f,reach,distance))*simd_smoothstep(.50f,.82f,luminance);
    const float wash=spill*simd_smoothstep(-.1f,.82f,facing);
    return wash+(1-wash)*direct;
}
struct NightLightFrame {
    simd::float4 screen{},ambientCount{};
    simd::uint4 tiles{}; // tile width, columns, rows, number of lights
};
struct NightLighting {
    struct Lens {std::string part;V3 position;bool brake;};
    struct Beam {std::string part;V3 position;bool gear;};
    struct Cockpit {V3 tint;float lettering,wash;};
    struct Runway {V2 start,end;float width,spacing;};
    std::vector<Runway> runways;
    std::map<std::string,Cockpit> cockpits;
    std::set<std::string> goggles;
    V2 torchSight{};
    struct Mount {bool navigation=false;V3 offset{};std::string leftPart{},rightPart{};V3 partOffset{};std::vector<Lens> lenses{};std::vector<Beam> beams{};};
    struct Flash {V3 position;float radius;double start;bool blast;};
    struct Interior {V3 position,halfSize;float radius;V2 roomCenter;};
    struct Flight {float radius;V3 color;};
    struct Yard {V3 position;float reach;};
    std::map<std::string,std::vector<Yard>> yards;
    float unlitSight=0,litSight=0;
    V3 moonlight{};
    std::map<std::string,Flight> flightProfiles;
    std::map<std::string,std::vector<Interior>> interiors;
    std::vector<NightLight> buildingLights;
    std::map<std::string,Mount> mounts;
    std::deque<Flash> flashes;
    static NightLighting load(const std::string& source){
        std::istringstream lines(source);
        NightLighting result;
        bool ambient=false;
        for(std::string line;std::getline(lines,line);){
            std::istringstream fields(line);std::string kind,name,extra;
            if(!(fields>>kind))continue;
            if(kind=="spotting"){
                demand(!result.litSight&&bool(fields>>result.unlitSight>>result.litSight)&&!(fields>>extra)&&
                    result.unlitSight>0&&result.litSight>result.unlitSight&&result.litSight<10000,"Invalid night spotting distances");
                continue;
            }
            if(kind=="torch"){
                float near,far;demand(bool(fields>>near>>far)&&!(fields>>extra)&&near>0&&far>near,"Invalid torch spotting range");result.torchSight={near,far};continue;
            }
            if(kind=="runway"){
                float x,z,endX,endZ,width,spacing;
                demand(bool(fields>>x>>z>>endX>>endZ>>width>>spacing)&&!(fields>>extra),"Malformed runway");
                Runway strip{{x,z},{endX,endZ},width,spacing};
                demand(
                    strip.width>0&&strip.width<100&&strip.spacing>=4&&simd_length(strip.end-strip.start)>strip.spacing&&simd_length(strip.end-strip.start)<16000,"Invalid runway edge lighting");
                result.runways.push_back(strip);continue;
            }
            if(kind!="moonlight"){fields>>name;name=canonical(name);}
            if(kind=="goggles"){demand(!name.empty()&&!(fields>>extra),"Invalid goggle kit");result.goggles.insert(name);continue;}
            if(kind=="cockpit"){
                float r,g,b,letters,wash;demand(bool(fields>>r>>g>>b>>letters>>wash)&&!(fields>>extra),"Malformed cockpit lights");
                Cockpit c{{r,g,b},letters,wash};demand(simd_all(c.tint>=0)&&simd_all(c.tint<=1)&&c.lettering>=0&&c.lettering<=2&&c.wash>=0&&c.wash<=1,"Invalid cockpit lights");
                result.cockpits.emplace(name,c);continue;
            }
            if(kind=="gearspot"||kind=="turretspot"){
                Beam b{};float x,y,z;demand(bool(fields>>b.part>>x>>y>>z)&&!(fields>>extra)&&std::max({std::abs(x),std::abs(y),std::abs(z)})<20,"Invalid moving light");b.position={x,y,z};
                b.part=canonical(b.part);b.gear=kind=="gearspot";result.mounts[name].beams.push_back(b);continue;
            }
            if(kind=="yard"){
                float x,y,z,r;
                demand(bool(fields>>x>>y>>z>>r)&&!(fields>>extra)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z)&&r>0&&r<100,"Invalid exterior light");
                result.yards[name].push_back({{x,y,z},r});continue;
            }
            if(kind=="headlens"||kind=="brakelens"){
                std::string part;float x,y,z;
                demand(bool(fields>>part>>x>>y>>z)&&!(fields>>extra)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),"Invalid vehicle lens");
                auto& mount=result.mounts[name];mount.lenses.push_back({canonical(part),{x,y,z},kind=="brakelens"});continue;
            }
            if(kind=="wingparts"){
                std::string left,right;float x=0,y=0,z=0;
                demand(result.mounts.count(name)&&result.mounts.at(name).navigation&&
                    bool(fields>>left>>right>>x>>y>>z)&&!(fields>>extra)&&x>0&&x<50&&std::abs(y)<50&&std::abs(z)<50,"Invalid movable wing lamps");
                auto& m=result.mounts.at(name);m.leftPart=canonical(left);m.rightPart=canonical(right);m.partOffset={x,y,z};
                continue;
            }
            if(kind=="interior"){
                float x,y,z,w,h,l,r;
                demand(bool(fields>>x>>y>>z>>w>>h>>l>>r)&&
                    std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z)&&w>0&&w<100&&h>0&&h<100&&l>0&&l<100&&r>0&&r<100,"Invalid interior light");
                V2 center={x,z};
                if(fields>>std::ws&&!fields.eof()){
                    float cx,cz;
                    demand(bool(fields>>cx>>cz)&&std::isfinite(cx)&&std::isfinite(cz)&&!(fields>>extra),"Invalid interior room center");
                    center={cx,cz};
                }
                result.interiors[name].push_back({{x,y,z},{w,h,l},r,center});continue;
            }
            if(kind=="shell"||kind=="missile"){
                float radius;
                demand(bool(fields>>radius)&&radius>0&&radius<100&&!(fields>>extra),"Invalid projectile light");
                V3 tint=kind=="shell"?V3{2.4f,1.20f,.42f}:V3{3.0f,1.58f,.65f};
                demand(result.flightProfiles.emplace(name,Flight{radius,tint}).second,"Duplicate projectile light");continue;
            }
            float x,y,z;
            demand(bool(fields>>x>>y>>z)&&!(fields>>extra)&&std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z),"Invalid map light parameters");
            if(kind=="moonlight"){
                demand(!ambient&&x>=0&&x<=1&&y>=0&&y<=1&&z>=0&&z<=1,"Invalid map moonlight");
                result.moonlight={x,y,z};ambient=true;
            }else{
                demand((kind=="headlights"||kind=="navigation")&&x>0&&x<50&&std::abs(y)<50&&std::abs(z)<50,"Invalid map lamp mount");
                demand(result.mounts.emplace(canonical(name),Mount{kind=="navigation",{x,y,z}}).second,"Duplicate map lamp mount");
            }
        }
        demand(ambient,"Missing map moonlight");return result;
    }
    bool vehicleVisible(const std::string& model,std::optional<bool> lamps,V3 delta)const{
        if(!litSight||!mounts.count(canonical(model)))return true;
        const float range=lamps.value_or(false)?litSight:unlitSight;
        return simd_length_squared(delta)<=range*range;
    }
    // Intersect the vertical line through a proposed fixture with its own
    // building. Several concrete roofs step down below the template's bounds.
    static std::optional<float> ceiling(const Scene& scene,const std::vector<const Instance*>& instances,
                                        const M4& inverse,const Interior& room){
        float lowest=INFINITY;
        for(auto* instance:instances){
            const auto& mesh=scene.meshes.at(instance->mesh);
            const auto extent=mesh.bounds.maximum-mesh.bounds.minimum;
            if(extent.x<3||extent.z<3)continue;
            const auto pose=inverse*instance->matrix;
            auto local=[&](V3 p){return (pose*simd::float4{p.x,p.y,p.z,1}).xyz;};
            for(const auto& part:mesh.parts)for(size_t i=0;i+2<part.indices.size();i+=3){
                auto vertex=[&](int j){return local(part.vertices[part.indices[i+j]].position);};
                const auto a=vertex(0),u=vertex(1)-a,v=vertex(2)-a;
                const float det=u.x*v.z-u.z*v.x;
                if(std::abs(det)<.0001f)continue;
                const auto delta=room.position-a;
                float x=(delta.x*v.z-delta.z*v.x)/det,z=(u.x*delta.z-u.z*delta.x)/det;
                if(x<0||z<0||x+z>1)continue;
                const float y=a.y+x*u.y+z*v.y;
                if(y>room.position.y-room.halfSize.y+1.55f)lowest=std::min(lowest,y);
            }
        }
        return std::isfinite(lowest)?std::optional<float>(lowest):std::nullopt;
    }
    void placeInteriors(const Scene& scene,const Terrain& terrain){
        buildingLights.clear();
        for(const auto& strip:runways){
            const V2 axis=simd_normalize(strip.end-strip.start),side={-axis.y,axis.x};
            const int count=int(std::ceil(simd_length(strip.end-strip.start)/strip.spacing));
            for(int i=0;i<=count;++i)for(float sign:{-1.f,1.f}){
                V2 p=strip.start+(strip.end-strip.start)*(float(i)/count)+sign*strip.width*side;
                const float h=terrain.facetedCollisionSurfaceAt(p.x,p.y).height;
                V3 color=(i==0||i==count)?V3{.28f,1.32f,.56f}:V3{1.46f,1.34f,1.13f};
                buildingLights.push_back({{p.x,h+.28f,p.y,6.5f},{color.x,color.y,color.z,-3},{0,0,0,.18f}});
            }
        }
        std::map<uint64_t,std::vector<const Instance*>> buildingMeshes;
        for(const auto& obj:scene.objects)if(interiors.count(canonical(obj.name)))buildingMeshes[obj.rootId];
        for(const auto& instance:scene.instances)
            if(auto it=buildingMeshes.find(instance.rootId);it!=buildingMeshes.end())it->second.push_back(&instance);
        for(const auto& obj:scene.objects){
            const auto name=canonical(obj.name);
            if(auto it=yards.find(name);it!=yards.end())for(const auto& yard:it->second){
                auto at=obj.world*simd::float4{yard.position.x,yard.position.y,yard.position.z,1};
                auto down=-simd_normalize(obj.world.columns[1].xyz);
                buildingLights.push_back({{at.x,at.y,at.z,yard.reach},{2.05f,1.42f,.83f,-2},{down.x,down.y,down.z,.095f}});
            }
            const auto it=interiors.find(name);if(it==interiors.end())continue;
            const auto inverse=simd_inverse(obj.world);
            for(const auto& room:it->second){
                const auto top=ceiling(scene,buildingMeshes[obj.rootId],inverse,room);
                if(!top)continue;
                auto p=room.position;p.y=std::min(p.y,*top-.28f);
                const auto at=obj.world*simd::float4{p.x,p.y,p.z,1};
                NightLight light{{at.x,at.y,at.z,room.radius},{1.90f,1.36f,.83f,-1},{}};
                for(int a=0;a<3;++a){
                    auto axis=simd_normalize(obj.world.columns[a].xyz)/room.halfSize[a];
                    light.roomAxes[a]={axis.x,axis.y,axis.z,0};
                }
                light.roomAxes[0].w=(p.x-room.roomCenter.x)/room.halfSize.x;
                light.roomAxes[1].w=std::min(.50f,*top-p.y-.05f)/room.halfSize.y;
                light.roomAxes[2].w=(p.z-room.roomCenter.y)/room.halfSize.z;
                buildingLights.push_back(light);
            }
        }
    }
    void flightLight(const std::string& name,const M4& pose,std::vector<NightLight>& lights)const{
        const auto it=flightProfiles.find(canonical(name));
        if(it==flightProfiles.end())return;
        const auto p=pose.columns[3].xyz,c=it->second.color;
        lights.push_back({{p.x,p.y,p.z,it->second.radius},{c.x,c.y,c.z,-1},{}});
    }
    void flash(V3 position,float radius,double time,bool blast){
        // One shot may start several barrel children. Co-located flashes at
        // the same instant represent a single physical source.
        for(auto i=flashes.rbegin();i!=flashes.rend()&&i->start==time;++i)
            if(i->blast==blast&&simd_distance_squared(i->position,position)<.04f){i->radius=std::max(i->radius,radius);return;}
        if(flashes.size()>=128)flashes.pop_front();
        flashes.push_back({position,radius,time,blast});
    }
    void collectFlashes(double time,std::vector<NightLight>& lights){
        for(auto i=flashes.begin();i!=flashes.end();){
            float phase=float(time-i->start)/(i->blast?.50f:.13f);
            if(phase>=1){i=flashes.erase(i);continue;}
            float gain=(1-phase)*(1-phase);
            auto p=i->position;
            lights.push_back({{p.x,p.y,p.z,i->radius},{gain*2.8f,gain*(i->blast?1.16f:1.85f),gain*.56f,-1},{}});
            ++i;
        }
    }
    void lamps(const Mount& mount,const M4& pose,double time,std::vector<NightLight>& lights,
               const std::function<std::optional<M4>(const std::string&)>& partPose={},bool braking=false) const {
        auto position=pose.columns[3].xyz;
        for(const auto& beam:mount.beams){
            auto part=partPose?partPose(beam.part):std::nullopt;if(!part)continue;
            auto p=*part*simd::float4{beam.position.x,beam.position.y,beam.position.z,1};
            // The gear hinge moves the bulb. The projected landing beam points
            // down the approach; a turret's beam follows both yaw and pitch.
            const auto& axis=beam.gear?pose:*part;
            V3 dir=simd_normalize(axis.columns[2].xyz-(beam.gear?.16f:.045f)*axis.columns[1].xyz);
            const auto tint=beam.gear?V3{3.0f,2.82f,2.37f}:V3{1.04f,.94f,.76f};
            lights.push_back({{p.x,p.y,p.z,beam.gear?144.f:88.f},{tint.x,tint.y,tint.z,beam.gear?.92f:.965f},{dir.x,dir.y,dir.z,beam.gear?.15f:.082f}});
        }
        const float pulse=std::fmod(time,1.35)<.16f?1.f:.06f;
        if(!mount.lenses.empty()){
            for(const auto& lens:mount.lenses){
                auto part=partPose?partPose(lens.part):std::nullopt;
                if(!part)continue;
                const auto p=lens.position;
                const auto at=*part*simd::float4{p.x,p.y,p.z,1};
                auto direction=simd_normalize((lens.brake?-1.f:1.f)*pose.columns[2].xyz-.115f*pose.columns[1].xyz);
                const float red=braking?1.55f:.27f;
                const V3 tint=lens.brake?V3{red,.028f*red,.009f*red}:V3{.96f,.82f,.64f};
                lights.push_back({{at.x,at.y,at.z,lens.brake?(braking?9.f:4.f):61.f},
                    {tint.x,tint.y,tint.z,lens.brake?.20f:.87f},{direction.x,direction.y,direction.z,lens.brake?.095f:.14f}});
            }
            return;
        }
        if(!mount.navigation&&mount.offset.x==0)return;
        for(int side:{-1,1}){
            auto at=pose*simd::float4{side*mount.offset.x,mount.offset.y,mount.offset.z,1};
            if(partPose&&!mount.leftPart.empty()){
                if(auto part=partPose(side<0?mount.leftPart:mount.rightPart))
                    at=*part*simd::float4{side*mount.partOffset.x,mount.partOffset.y,mount.partOffset.z,1};
            }
            V3 tint=mount.navigation?(side<0?V3{1,.035f,.018f}:V3{.04f,.95f,.16f}):V3{.96f,.82f,.64f};
            const auto aim=simd_normalize(pose.columns[2].xyz-.115f*pose.columns[1].xyz);
            lights.push_back({{at.x,at.y,at.z,mount.navigation?10.f:61.f},
                {tint.x,tint.y,tint.z,mount.navigation?-1.f:.87f},{aim.x,aim.y,aim.z,mount.navigation?.13f:.19f}});
        }
        if(mount.navigation){
            const auto top=position+pose.columns[1].xyz*(mount.offset.y+1.15f);
            lights.push_back({{top.x,top.y,top.z,15},{2.f*pulse,.045f*pulse,.018f*pulse,-1},{0,0,0,.19f}});
        }
    }
};
}
