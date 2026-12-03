// SPDX-License-Identifier: GPL-3.0-or-later
// Included inside namespace bf in the passive vehicle provider.
struct PassiveVehiclePhysics::ImportedTruck {
    ce::DriveAxes controls;
    ce::TruckPhysics physics;
    std::array<size_t,4> wheelNodes;
    double tickFraction=0;
    float throttle=0,turn=0,damage=0;
    uint64_t ticks=0;
    unsigned ignitionTicks=0;
    ce::VehicleIgnition ignition;
    bool occupied=false;

    ImportedTruck(M4 pose,const std::array<std::vector<V3>,5>& vertices,const std::array<float,5>& radii,
                  const std::array<size_t,4>& wheels,const std::array<V3,4>& mounts,const ce::WheelSettings& settings):
                  physics(pose,vertices,radii,mounts,settings),wheelNodes(wheels),ignitionTicks(settings.ignitionTicks){}
};

void PassiveVehiclePhysics::configureImportedTruck(const std::array<std::string,4>& wheels,const ce::WheelSettings& settings) {
    demand(!importedTruck&&!stationary()&&engineLessPlayerObject(),"Imported truck needs a mobile engine-less player root");
    std::array<std::vector<V3>,5> vertices;
    std::array<size_t,4> nodes{};
    std::array<float,5> radii{};
    std::array<V3,4> mounts;
    for(size_t i=0;i<vertices.size();++i){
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
    auto ray=ceHostedRay(terrain);
    const auto* health=armorFor(0);
    truck.damage=health&&health->maxHitpoints>0?std::clamp(1.f-health->hitpoints/health->maxHitpoints,0.f,1.f):0.f;
    truck.tickFraction+=double(seconds)*ce::TruckPhysics::frequency;
    while(truck.tickFraction>=1){
        truck.ignition.sample(physics.soundSample(truck.occupied,truck.ticks,truck.damage),
                              truck.ignitionTicks,[](unsigned){},[](unsigned){});
        truck.controls.sample(truck.occupied,truck.throttle,truck.turn,.025f);
        physics.step(truck.controls.throttle,truck.controls.yaw,truck.ignition.engineRunning(),truck.damage,ground,ray);
        ++truck.ticks;
        truck.tickFraction-=1;
    }
    root.setRootAbsoluteTransformation(physics.rootPose());
    body.linear.position=root.worldPosition();body.linear.velocity=physics.velocity();
    body.sleepiness=parameters.framesBeforeSleep;
    const auto inverse=simd_inverse(physics.rootPose());
    for(size_t i=0;i<truck.wheelNodes.size();++i){
        auto& node=graph.nodes[truck.wheelNodes[i]]->object;
        node.relative=simd_mul(inverse,physics.wheelPoses()[i]);node.updatePoseFlags(0x00500020);
    }
}

std::optional<ce::VehicleSoundSample> PassiveVehiclePhysics::importedWheelSound() const {
    if(!importedTruck)return {};
    const auto& truck=*importedTruck;
    return truck.physics.soundSample(truck.occupied,truck.ticks,truck.damage);
}
