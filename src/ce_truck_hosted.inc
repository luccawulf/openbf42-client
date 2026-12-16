// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside namespace bf in the passive vehicle provider.
struct PassiveVehiclePhysics::ImportedTruck {
    ce::DriveAxes controls;
    ce::TruckPhysics physics;
    std::vector<size_t> wheelNodes;
    std::optional<size_t> rudder,propeller,divePlane,steering;
    float propellerAngle=0;
    double tickFraction=0;
    float throttle=0,turn=0,damage=0;
    uint64_t ticks=0;
    unsigned ignitionTicks=0;
    ce::VehicleIgnition ignition;
    bool occupied=false;
    std::optional<ce::CampaignRoute> campaignRoute;
    size_t routeSegment=0;

    ImportedTruck(M4 pose,const std::array<std::vector<V3>,7>& vertices,const std::array<float,7>& radii,
                  const std::vector<size_t>& wheels,const std::array<V3,6>& mounts,const ce::WheelSettings& settings):
                  physics(pose,vertices,radii,mounts,settings),wheelNodes(wheels),ignitionTicks(settings.ignitionTicks){}
};

void PassiveVehiclePhysics::configureImportedTruck(const std::vector<std::string>& wheels,const ce::WheelSettings& settings,const ce::CampaignRoute* route) {
    demand(!importedTruck&&!stationary()&&engineLessPlayerObject(),"Imported truck needs a mobile engine-less player root");
    std::array<std::vector<V3>,7> vertices;
    demand(wheels.size()==settings.partCount(),"Invalid CE ground vehicle part count");
    std::vector<size_t> nodes(wheels.size());
    std::array<float,7> radii{};
    std::array<V3,6> mounts;
    for(size_t i=0;i<=wheels.size();++i){
        const auto n=i?graph.model.find(wheels[i-1]):0;
        if(i){demand(graph.model.nodes.at(n).parent==0,"Imported truck wheel must belong to chassis");nodes[i-1]=n;
            mounts[i-1]=graph.model.nodes[n].relative.columns[3].xyz/.1f;}
        const auto* mesh=graph.geometryMesh(n);
        demand(mesh&&!mesh->collisionLods.empty()&&!mesh->collisionLods.front().vertices.empty(),"Imported truck lost its source collision vertices");
        for(const auto& part:mesh->parts)for(const auto& vertex:part.vertices)
            radii[i]=std::max(radii[i],simd_length(vertex.position*graph.model.nodes[n].meshScale));
        const auto& source=mesh->collisionLods.front().vertices;
        vertices[i].reserve(source.size());
        for(const auto& v:source)vertices[i].push_back(v.position*graph.model.nodes[n].meshScale);
    }
    importedTruck=std::make_shared<ImportedTruck>(graph.nodes.front()->object.worldTransform(),vertices,radii,nodes,mounts,settings);
    if(route)importedTruck->campaignRoute=*route;
    if(!settings.steeringFrames.empty())importedTruck->steering=graph.model.find(settings.steeringNode);
    if(settings.boat&&!settings.boat->propeller.empty()){
        importedTruck->propeller=graph.model.find(settings.boat->propeller);
        importedTruck->divePlane=graph.model.find(settings.boat->divePlane);
    }
    if(settings.boat&&settings.boat->count==3)
        importedTruck->rudder=graph.model.find(graph.model.name+"rudder");
    importedSolidDamage=!settings.boat.has_value(); // Boats use the exempt CE hull classes.
    configureEagleMobileExit();
    handlesOwnTerrainContacts=true;
}

void PassiveVehiclePhysics::stepImportedTruck(float seconds) {
    auto& truck=*importedTruck;auto& physics=truck.physics;
    auto& root=graph.nodes.front()->object;
    // The host collision phase may have corrected the actual world root or
    // accumulated an impulse since the previous truck update. Its velocity
    // integration sanitizes/clamps those inputs. Only CE integrates position.
    body.linear.updatePosition(seconds);
    physics.applyWorldCorrection(root.worldPosition()-physics.rootPose().columns[3].xyz,
                                 body.linear.velocity-physics.velocity());
    body.linear.finishRotationalFriction();
    body.angular.acceleration={0,0,0};
    auto ground=ceHostedGround(terrain);
    auto ray=ceHostedRay(terrain,sharedScenery,root.worldPosition(),root.boundingRadius(graph.context)+simd_length(body.linear.velocity)*seconds);
    ce::GroundRay waterRay;
    ce::GroundQuery surface;
    if(physics.floatsOnWater()&&terrain.finiteWater){
        waterRay=[&](V3 start,V3 movement){
            auto land=ray?ray(start,movement):std::nullopt;
            const auto water=terrain.finiteWater->intersect(start,start+movement);
            if(!water)return land;
            const auto contact=start+movement*water->fraction;
            if(land&&simd_length_squared(land->point-start)<=simd_length_squared(contact-start))return land;
            return std::optional<ce::GroundHit>({contact,water->normal,(water->fraction-1)*simd_dot(water->normal,movement)});
        };
        surface=[&](float x,float z){
            if(auto y=terrain.finiteWater->height(x,z))
                return std::optional<ce::GroundSurface>({*y,V3{0,1,0}});
            return ground(x,z);
        };
    }
    const auto* health=armorFor(0);
    truck.damage=health&&health->maxHitpoints>0?std::clamp(1.f-health->hitpoints/health->maxHitpoints,0.f,1.f):0.f;
    truck.tickFraction+=double(seconds)*ce::TruckPhysics::frequency;
    while(truck.tickFraction>=1){
        checkImportedWater(physics.rootPose().columns[3].xyz,truck.occupied);
        bool occupied=truck.occupied;
        float throttle=truck.throttle,turn=truck.turn;
        if(truck.campaignRoute&&!occupied&&truck.damage<1){
            const auto command=ce::campaignVehicleCourse(*truck.campaignRoute,truck.routeSegment,physics.rootPose(),physics.velocity());
            occupied=true;throttle=command.throttle;turn=command.yaw;
        }
        truck.ignition.sample(physics.soundSample(occupied,truck.ticks,truck.damage),
                              truck.ignitionTicks,[](unsigned){},[](unsigned){});
        truck.controls.sample(occupied,throttle,turn,physics.inputIncrement());
        physics.step(truck.controls.throttle,truck.controls.yaw,truck.ignition.engineRunning(),truck.damage,ground,ray,waterRay,surface);
        auto& hit=physics.hullContact;
        importedTerrainImpact(hit.speedSquared,hit.point,hit.velocity,hit.angular);
        hit.speedSquared=0;
        if(truck.propeller)truck.propellerAngle=std::remainder(truck.propellerAngle-physics.driveCommand(),2*float(M_PI));
        ++truck.ticks;
        truck.tickFraction-=1;
    }
    root.setRootAbsoluteTransformation(physics.rootPose());
    body.linear.position=root.worldPosition();body.linear.velocity=physics.velocity();
    body.sleepiness=parameters.framesBeforeSleep;
    if(truck.propeller){
        // 418845 spins the prop about local Z. At 4188b5 the second stern
        // plane starts a quarter turn from the hull and turns on local X.
        auto orient=[&](size_t index,float angle,V3 axis){
            auto& node=graph.nodes[index]->object;
            node.relative=simd_mul(graph.model.nodes[index].relative,simd_matrix4x4(simd_quaternion(angle,axis)));
            node.updatePoseFlags(0x00500020);
        };
        orient(*truck.propeller,truck.propellerAngle,V3{0,0,1});
        orient(*truck.divePlane,300.f*physics.rudderAngle(),V3{1,0,0});
    }
    if(truck.rudder){
        auto& node=graph.nodes[*truck.rudder]->object;
        const auto original=graph.model.nodes[*truck.rudder].relative;
        node.relative=simd_mul(original,simd_matrix4x4(simd_quaternion(physics.rudderAngle(),V3{0,1,0})));
        node.updatePoseFlags(0x00500020);
    }
    if(truck.steering){
        const auto s=physics.steeringMorph();
        auto& node=graph.nodes[*truck.steering]->object;
        node.relative.columns[0]={s.x,0,-s.y,0};node.relative.columns[2]={s.y,0,s.x,0};
        node.relative.columns[3]={s.z,0,s.w,1};
        node.updatePoseFlags(0x00500020);
    }
    const auto inverse=simd_inverse(physics.rootPose());
    for(size_t i=0;i<truck.wheelNodes.size();++i){
        auto& node=graph.nodes[truck.wheelNodes[i]]->object;
        node.relative=simd_mul(inverse,physics.wheelPoses()[i]);node.updatePoseFlags(0x00500020);
        if(truck.wheelNodes.size()==2)graph.nodes[truck.wheelNodes[i]]->trackTextureV=physics.trackPhases()[i];
    }
}

void PassiveVehiclePhysics::recoilImportedCannon(V3 direction){
    if(importedTruck)importedTruck->physics.cannonRecoil(direction);
}

std::optional<ce::VehicleSoundSample> PassiveVehiclePhysics::importedWheelSound() const {
    if(!importedTruck)return {};
    const auto& truck=*importedTruck;
    return truck.physics.soundSample(truck.occupied||(truck.campaignRoute&&truck.damage<1),truck.ticks,truck.damage);
}
