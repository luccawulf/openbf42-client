// SPDX-License-Identifier: GPL-3.0-or-later
struct PassiveVehiclePhysics::ImportedHelicopter {
    ce::DriveAxes controls;
    ce::HelicopterPhysics physics;
    ce::HelicopterPhysics::Input input{};
    std::array<size_t,6> parts;
    double fraction=0;
    ImportedHelicopter(M4 pose,const std::array<std::vector<V3>,2>& vertices,const std::array<float,2>& radii,
                       const std::array<size_t,6>& nodes,unsigned delay):physics(pose,vertices,radii,delay),parts(nodes){}
};
void PassiveVehiclePhysics::configureImportedHelicopter(const VehicleModels::ImportedHelicopterRig& rig){
    demand(!importedHelicopter&&!importedFighter&&!importedTruck&&!stationary()&&engineLessPlayerObject(),
           "Helicopter rig requires an unbound mobile player root");
    std::array<size_t,6> parts;
    for(size_t i=0;i<parts.size();++i){
        parts[i]=graph.model.find(rig.parts[i]);
        demand(graph.model.nodes.at(parts[i]).parent==0,"Helicopter parts must attach to the fuselage");
    }
    std::array<std::vector<V3>,2> points;
    std::array<float,2> radii{};
    for(size_t i=0;i<2;++i){
        const auto node=i?parts[3]:0;
        const auto* mesh=graph.geometryMesh(node);
        demand(mesh&&!mesh->collisionLods.empty(),"Missing imported helicopter collision mesh");
        const auto scale=graph.model.nodes[node].meshScale;
        for(const auto& v:mesh->collisionLods.front().vertices)points[i].push_back(v.position*scale);
        for(const auto& part:mesh->parts)for(const auto& v:part.vertices)
            radii[i]=std::max(radii[i],simd_length(v.position*scale));
    }
    importedHelicopter=std::make_shared<ImportedHelicopter>(graph.nodes.front()->object.worldTransform(),points,radii,parts,rig.delay);
    importedSolidDamage=true;
    configureEagleMobileExit();
    handlesOwnTerrainContacts=true;
}
void PassiveVehiclePhysics::stepImportedHelicopter(float seconds){
    auto& h=*importedHelicopter;
    auto& root=graph.nodes.front()->object;
    body.linear.updatePosition(seconds);
    h.physics.applyWorldCorrection(root.worldPosition()-h.physics.rootPose().columns[3].xyz,body.linear.velocity-h.physics.velocity());
    body.linear.finishRotationalFriction();
    body.angular.acceleration={0,0,0};
    auto* armor=armorFor(0);
    h.input.damage=armor&&armor->maxHitpoints>0?std::clamp(1.f-armor->hitpoints/armor->maxHitpoints,0.f,1.f):0;
    const auto ground=ceHostedGround(terrain);const auto ray=ceHostedRay(terrain,sharedScenery,root.worldPosition(),root.boundingRadius(graph.context)+simd_length(body.linear.velocity)*seconds);
    h.fraction+=double(seconds)*ce::HelicopterPhysics::frequency;
    while(h.fraction>=1){
        h.controls.sample(h.input.occupied,h.input.throttle,h.input.yaw,.05f);
        checkImportedWater(h.physics.rootPose().columns[3].xyz,h.input.occupied);
        auto input=h.input;
        input.throttle=h.controls.throttle;input.yaw=h.controls.yaw;
        h.physics.step(input,ground,ray);
        auto& hit=h.physics.hullContact;
        importedTerrainImpact(hit.speedSquared,hit.point,hit.velocity,hit.angular);
        hit.speedSquared=0;
        h.fraction-=1;
    }
    const auto pose=h.physics.rootPose();
    const auto inverse=simd_inverse(pose);
    root.setRootAbsoluteTransformation(pose);
    body.linear.position=root.worldPosition();body.linear.velocity=h.physics.velocity();
    body.sleepiness=parameters.framesBeforeSleep;
    for(size_t i=0;i<h.parts.size();++i){
        size_t part=h.parts[i];
        auto& node=graph.nodes[part]->object;
        if(i<3){
            const V3 axis=i==2?V3{1,0,0}:V3{0,-1,0};
            const float angle=i==2?h.physics.tailRotorAngle():(i==0?h.physics.rotorAngle():-h.physics.rotorAngle());
            node.relative=simd_mul(graph.model.nodes[part].relative,simd_matrix4x4(simd_quaternion(angle,axis)));
        }else node.relative=simd_mul(inverse,h.physics.wheelPose(i-3));
        node.updatePoseFlags(0x00500020);
    }
}
std::optional<ce::VehicleSoundSample> PassiveVehiclePhysics::importedHelicopterSound() const {
    if(!importedHelicopter)return {};
    return importedHelicopter->physics.sample(importedHelicopter->input);
}
