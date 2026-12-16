// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene_animation.hpp"
#include "collision_transform.hpp"
#include "binary.hpp"
namespace bf {
EagleTrainRoute EagleTrainRoute::read(const Bytes& data,const std::string& prefix) {
    Reader r{data};
    demand(r.u32()==0x4e525443&&r.u32()==1,"Unsupported CE train route");
    EagleTrainRoute out;
    out.train=r.string();out.platform=r.string();
    out.startPlatform={r.f32(),r.f32(),r.f32()};out.destination={r.f32(),r.f32(),r.f32()};
    out.scale=r.f32();out.maxSpeed=r.f32();out.acceleration=r.f32();out.braking=r.f32();out.brakingRange=r.f32();
    for(auto& coach:out.coachNames)coach=r.string();
    for(auto& sound:out.sounds)sound=prefix+"/"+r.string();
    demand(r.p==data.size()&&out.scale>0&&out.maxSpeed>0&&out.acceleration>0&&out.braking<0&&out.brakingRange>0,
           "Invalid CE train route");
    return out;
}

SceneAnimation::SceneAnimation(Scene& s,std::optional<EagleTrainRoute> route):scene(s),changed(s.objects.size()),train(std::move(route)) {
    std::vector<bool> moving(scene.objects.size());
    for(size_t i=0;i<scene.objects.size();++i) {
        const auto& object=scene.objects[i];
        demand(object.parent<0||size_t(object.parent)<i,"Scenery hierarchy must precede its children");
        if(train&&object.parent<0){
            if(object.name==train->train){
                demand(trainIndex==SIZE_MAX,"Ambiguous CE train object");
                trainIndex=i;moving[i]=true;
            }
            if(object.name==train->platform&&simd_distance(object.world.columns[3].xyz,train->startPlatform)<.001f){
                demand(!platformId,"Ambiguous CE train platform");
                platformId=object.objectId;
            }
        }
        if(train&&object.parent>=0&&trainIndex!=SIZE_MAX&&object.rootId==s.objects[trainIndex].objectId&&
           std::find(train->coachNames.begin(),train->coachNames.end(),object.name)!=train->coachNames.end())
            coaches.insert(object.objectId);
        if(object.type=="rotationalbundle"&&object.parent>=0) {
            VehicleNode definition;definition.name=object.name;definition.type=object.type;
            definition.source=object.source;definition.parent=object.parent;
            definition.relative=object.relative;definition.properties=object.properties;
            try {rotations.push_back({i,VehicleTurret::load(definition)});moving[i]=true;}
            catch(const std::exception& error){unsupported.emplace(object.objectId,object.source+": "+error.what());}
        }
        // RotationalBundle::handleUpdate 0x18ffa0 skips motion without a
        // parent. A root still participates in metadata/sound placement.
        moving[i]=moving[i]||(object.parent>=0&&moving[size_t(object.parent)]);
        if(moving[i])movingObjects.push_back(i);
    }
    for(size_t i=0;i<scene.instances.size();++i) {
        auto& instance=scene.instances[i];
        if(instance.sceneObject==SIZE_MAX)continue;
        demand(instance.sceneObject<scene.objects.size(),"Invalid scenery instance owner");
        instance.moving=moving[instance.sceneObject];
        if(instance.moving)movingInstances.push_back(i);
    }
    for(size_t i=0;i<scene.colliders.size();++i) {
        const auto instance=scene.colliders[i].sceneInstance;
        if(instance!=SIZE_MAX&&scene.instances.at(instance).moving)movingColliders.push_back(i);
    }
    demand(!train||(trainIndex!=SIZE_MAX&&platformId&&!coaches.empty()),"CE train or platform missing from scene");
    initialRotations=rotations;
    for(auto i:movingObjects)initialObjectPoses.push_back({scene.objects[i].relative,scene.objects[i].world});
    for(auto i:movingInstances)initialInstancePoses.push_back(scene.instances[i].matrix);
    for(auto i:movingColliders)initialColliders.push_back(scene.colliders[i]);
}
void SceneAnimation::reset() {
    journey=Journey::Parked;trainTicks=0;speed=0;acceleration=0;
    rider=0;contactRefresh=18;steamTicks=73;runningTicks=0;
    rotations=initialRotations;std::fill(changed.begin(),changed.end(),false);
    for(size_t n=0;n<movingObjects.size();++n){auto& object=scene.objects.at(movingObjects[n]);object.relative=initialObjectPoses[n].relative;object.world=initialObjectPoses[n].world;}
    ++scene.poseSerial; // Renderer invalidation serial, not a simulation clock.
    for(size_t n=0;n<movingInstances.size();++n){auto& instance=scene.instances.at(movingInstances[n]);instance.matrix=initialInstancePoses[n];instance.poseRevision=scene.poseSerial;}
    for(size_t n=0;n<movingColliders.size();++n)scene.colliders.at(movingColliders[n])=initialColliders[n];
    for(auto& supply:scene.supplies)supply.world=scene.objectWorld(supply.objectId);
}
void SceneAnimation::playerTouched(uint64_t objectId,uintptr_t actor) {
    if(!train)return;
    if(objectId==platformId&&journey==Journey::Parked){
        acceleration=train->acceleration;
        journey=Journey::Running;
        if(trainSound)trainSound(train->sounds[1],scene.objects[trainIndex].world.columns[3].xyz,false);
    }
    if(actor&&coaches.count(objectId))rider=actor;
}
bool SceneAnimation::updateTrain(float seconds) {
    if(!train)return false;
    auto& origin=scene.objects[trainIndex].relative.columns[3];
    const float previousX=origin.x;
    auto play=[&](unsigned index,bool stop=false){if(trainSound)trainSound(train->sounds[index],origin.xyz,stop);};
    trainTicks+=seconds*36.4;
    while(trainTicks>=1){
        --trainTicks;
        if(journey==Journey::Running){
            // Script Go integrates speed before checking the station or moving.
            speed=std::min(train->maxSpeed,speed+acceleration);
            if(speed<0){
                journey=Journey::Arrived;
                play(2,true);play(0);steamTicks=73;
            }else{
                if(simd_distance(origin.xyz,train->destination)<train->brakingRange*train->scale)
                    acceleration=train->braking;
                const float distance=speed*train->scale;
                origin.x+=distance;
                // 41f840 applies 99% of the tender parent's velocity to each
                // registered actor's body points. The coach list clears every 18 ticks.
                if(rider&&carryTrainRider)carryTrainRider(rider,V3{.99f*distance,0,0});
                ++runningTicks;
                if(runningTicks==37)play(2);
                if(runningTicks%801==0)play(3);
            }
        }else if(--steamTicks==0){
            play(0);steamTicks=73;
        }
        if(--contactRefresh==0){rider=0;contactRefresh=18;}
    }
    if(previousX!=origin.x&&moveTrainSounds)moveTrainSounds(origin.xyz);
    return previousX!=origin.x;
}
void SceneAnimation::updateNormal(float seconds) {
    demand(std::isfinite(seconds)&&seconds>=0,"Invalid scenery update interval");
    if(rotations.empty()&&!train)return;
    for(auto index:movingObjects)changed[index]=false;
    const bool trainMoved=updateTrain(seconds);
    if(trainMoved)changed[trainIndex]=true;
    bool any=trainMoved;
    // ObjectManager's normal update map is keyed by object ID (0x1a22d8,
    // 0x1a2374). Scene's admitted objects retain parent-first creation order.
    for(auto& rotation:rotations) {
        auto relative=rotation.state.update(seconds);
        if(rotation.state.changed){scene.objects[rotation.object].relative=relative;changed[rotation.object]=true;any=true;}
    }
    if(!any)return;
    for(auto index:movingObjects) {
        auto& object=scene.objects[index];
        changed[index]=changed[index]||(object.parent>=0&&changed[size_t(object.parent)]);
        if(changed[index])object.world=object.parent<0?object.relative:
            originalMatrixMultiply(object.relative,scene.objects[size_t(object.parent)].world);
    }
    ++scene.poseSerial;
    for(auto index:movingInstances) {
        auto& instance=scene.instances[index];if(!changed[instance.sceneObject])continue;
        instance.matrix=scene.objects[instance.sceneObject].world;
        for(unsigned axis=0;axis<3;++axis)instance.matrix.columns[axis]*=instance.meshScale[axis];
        instance.poseRevision=scene.poseSerial;
    }
    for(auto index:movingColliders) {
        auto& collider=scene.colliders[index];const auto& instance=scene.instances[collider.sceneInstance];
        if(instance.poseRevision!=scene.poseSerial)continue;
        collider.triangles.clear();collider.low={INFINITY,INFINITY,INFINITY};collider.high={-INFINITY,-INFINITY,-INFINITY};
        for(const auto& local:scene.meshes.at(instance.mesh).collision) {
            Triangle triangle{originalTransformPoint(instance.matrix,local.a),originalTransformPoint(instance.matrix,local.b),originalTransformPoint(instance.matrix,local.c),local.material};
            collider.triangles.push_back(triangle);
            for(auto point:{triangle.a,triangle.b,triangle.c}){collider.low=simd::min(collider.low,point);collider.high=simd::max(collider.high,point);}
        }
    }
    for(auto& supply:scene.supplies)if(changed.at(supply.objectId-1))supply.world=scene.objectWorld(supply.objectId);
}
std::optional<V3> SceneAnimation::rotationAngles(uint64_t objectId) const {
    for(const auto& rotation:rotations)if(scene.objects[rotation.object].objectId==objectId)return rotation.state.angles();
    return {};
}
std::optional<float> SceneAnimation::rotationSoundModifier(uint64_t objectId) const {
    for(const auto& rotation:rotations)if(scene.objects[rotation.object].objectId==objectId)return rotation.state.soundModifier();
    return {};
}
}
