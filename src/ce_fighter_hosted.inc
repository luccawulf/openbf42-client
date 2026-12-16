// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside namespace bf by the hosted vehicle provider.
struct PassiveVehiclePhysics::ImportedFighter {
    ce::DriveAxes controls;
    ce::DriveAxes campaignStick;
    ce::FighterPhysics physics;
    ce::FighterPhysics::Input input{};
    std::array<size_t,7> parts;
    std::optional<size_t> secondPropeller;
    std::optional<ce::CampaignRoute> route;
    size_t segment=0;
    double fraction=0;
    uint64_t ticks=0;
    ImportedFighter(M4 pose,const std::array<std::vector<V3>,2>& vertices,const std::array<float,2>& radii,
                    const std::array<size_t,7>& nodes,unsigned delay,std::optional<size_t> twin):
        physics(pose,vertices,radii,delay,twin.has_value()),parts(nodes),secondPropeller(twin){}
};

void PassiveVehiclePhysics::configureImportedFighter(const VehicleModels::ImportedFighterRig& rig,const ce::CampaignRoute* route){
    demand(!importedFighter&&!importedTruck&&!stationary()&&engineLessPlayerObject(),"Aircraft rig requires a mobile player root");
    std::array<size_t,7> parts;
    for(size_t i=0;i<parts.size();++i){
        parts[i]=graph.model.find(rig.parts[i]);
        demand(graph.model.nodes.at(parts[i]).parent==0,"Aircraft rig member must be attached to the fuselage");
    }
    std::optional<size_t> twin;
    if(!rig.secondPropeller.empty()){
        twin=graph.model.find(rig.secondPropeller);
        demand(graph.model.nodes.at(*twin).parent==0,"Bomber propeller must attach to the fuselage");
    }
    std::array<std::vector<V3>,2> vertices;
    std::array<float,2> radii{};
    for(size_t i=0;i<2;++i){
        const auto node=i?parts[5]:0;
        const auto* mesh=graph.geometryMesh(node);
        demand(mesh&&!mesh->collisionLods.empty()&&!mesh->collisionLods.front().vertices.empty(),
               "Imported aircraft lost its source contact geometry");
        const auto scale=graph.model.nodes[node].meshScale;
        for(const auto& v:mesh->collisionLods.front().vertices)vertices[i].push_back(v.position*scale);
        for(const auto& part:mesh->parts)for(const auto& v:part.vertices)
            radii[i]=std::max(radii[i],simd_length(v.position*scale));
    }
    importedFighter=std::make_shared<ImportedFighter>(graph.nodes.front()->object.worldTransform(),vertices,radii,parts,rig.ignitionTicks,twin);
    if(route){
        importedFighter->route=*route;
        if(route->segmentSeconds>0){
            importedFighter->physics.startCampaignFlight();
            body.linear.velocity=importedFighter->physics.velocity();
        }
    }
    importedSolidDamage=true;
    configureEagleMobileExit();
    handlesOwnTerrainContacts=true;
}

std::optional<ce::VehicleSoundSample> PassiveVehiclePhysics::importedAircraftSound() const {
    if(!importedFighter)return {};
    const auto& f=*importedFighter;
    return ce::VehicleSoundSample{f.input.occupied||(f.route&&f.input.damageFraction<1),f.ticks,f.physics.engineDrive(),f.physics.soundSpeedContribution(),
                                  f.physics.fuel(),f.input.damageFraction};
}

V3 PassiveVehiclePhysics::importedBombAngularInput() const {
    return importedFighter?importedFighter->physics.projectileAngularInput():V3{0,0,0};
}

void PassiveVehiclePhysics::stepImportedFighter(float seconds){
    auto& f=*importedFighter;
    auto& root=graph.nodes.front()->object;
    body.linear.updatePosition(seconds);
    f.physics.applyWorldCorrection(root.worldPosition()-f.physics.rootPose().columns[3].xyz,
                                   body.linear.velocity-f.physics.velocity());
    body.linear.finishRotationalFriction();
    body.angular.acceleration={0,0,0};
    auto* armor=armorFor(0);
    f.input.damageFraction=armor&&armor->maxHitpoints>0?std::clamp(1.f-armor->hitpoints/armor->maxHitpoints,0.f,1.f):0;
    const auto ground=ceHostedGround(terrain);
    const auto ray=ceHostedRay(terrain,sharedScenery,root.worldPosition(),root.boundingRadius(graph.context)+simd_length(body.linear.velocity)*seconds);
    f.fraction+=double(seconds)*ce::FighterPhysics::frequency;
    while(f.fraction>=1){
        checkImportedWater(f.physics.rootPose().columns[3].xyz,f.input.occupied);
        auto input=f.input;
        if(f.route&&!input.occupied&&input.damageFraction<1){
            auto command=f.physics.campaignInput(*f.route,f.segment,ground);
            command.damageFraction=input.damageFraction;
            // 47ac44 filters AI pitch and roll; the final two axes are
            // submitted to their own input filters at 47acb2.
            f.campaignStick.sample(true,command.pitch,command.roll,.05f);
            command.pitch=f.campaignStick.throttle;command.roll=f.campaignStick.yaw;
            input=command;
        }
        f.controls.sample(input.occupied,input.throttle,input.yaw,.05f);
        input.throttle=f.controls.throttle;input.yaw=f.controls.yaw;
        f.physics.step(input,ground,ray);
        auto& hit=f.physics.hullContact;
        importedTerrainImpact(hit.speedSquared,hit.point,hit.velocity,hit.angular);
        hit.speedSquared=0;
        ++f.ticks;
        f.fraction-=1;
    }
    const auto pose=f.physics.rootPose();
    root.setRootAbsoluteTransformation(pose);
    body.linear.position=root.worldPosition();
    body.linear.velocity=f.physics.velocity();
    body.sleepiness=parameters.framesBeforeSleep;
    const std::array<float,5> angles={f.physics.propAngle(),f.physics.rudderAngle(),f.physics.leftAileronAngle(),
                                      f.physics.rightAileronAngle(),f.physics.elevatorAngle()};
    const std::array<V3,5> axes={V3{0,0,1},V3{0,1,0},V3{1,0,0},V3{1,0,0},V3{1,0,0}};
    const auto inverse=simd_inverse(pose);
    for(size_t i=0;i<f.parts.size();++i){
        const auto idx=f.parts[i];
        auto& node=graph.nodes[idx]->object;
        if(i<angles.size())
            node.relative=simd_mul(graph.model.nodes[idx].relative,simd_matrix4x4(simd_quaternion(angles[i],axes[i])));
        else node.relative=simd_mul(inverse,f.physics.wheelPoses()[i-angles.size()]);
        node.updatePoseFlags(0x00500020);
    }
    if(f.secondPropeller){
        const auto idx=*f.secondPropeller;
        auto& node=graph.nodes[idx]->object;
        const auto spin=simd_matrix4x4(simd_quaternion(f.physics.secondPropAngle(),V3{0,0,1}));
        node.relative=simd_mul(graph.model.nodes[idx].relative,spin);
        node.updatePoseFlags(0x00500020);
    }
}
