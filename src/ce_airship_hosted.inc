// SPDX-License-Identifier: GPL-3.0-or-later
struct PassiveVehiclePhysics::ImportedAirship {
    ce::AirshipPhysics hull;
    double fraction=0;
    VehicleTurretInput input{};
    bool piloted=false;
    std::optional<ce::CampaignRoute> route;
    size_t hatch=0;
    unsigned hatchTick=0;
    bool hatchButtonDown=false;
    ImportedAirship(M4 pose,const std::vector<V3>& vertices,float radius):hull(pose,vertices,radius){}
};
void PassiveVehiclePhysics::configureImportedAirship(const ce::CampaignRoute* route){
    demand(engineLessPlayerObject()&&!stationary()&&!importedAirship,"Airship needs a mobile player root");
    const auto* mesh=graph.geometryMesh(0);
    demand(mesh&&!mesh->collisionLods.empty(),"Missing airship collision mesh");
    const auto scale=graph.model.nodes.front().meshScale;
    std::vector<V3> vertices;
    float radius=0;
    for(const auto& v:mesh->collisionLods.front().vertices){
        vertices.push_back(v.position*scale);
        radius=std::max(radius,simd_length(vertices.back()));
    }
    for(const auto& part:mesh->parts)for(const auto& v:part.vertices)
        radius=std::max(radius,simd_length(v.position*scale));
    importedAirship=std::make_shared<ImportedAirship>(graph.nodes.front()->object.worldTransform(),vertices,radius);
    if(route){
        importedAirship->route=*route;
        importedAirship->hatch=graph.model.find(graph.model.name+"hatch");
    }
    importedSolidDamage=!route||route->mode!='g';
    configureEagleMobileExit();handlesOwnTerrainContacts=true;
}
void PassiveVehiclePhysics::stepImportedAirship(float seconds){
    auto& airship=*importedAirship;
    importedSolidDamage=airship.piloted||!airship.route||airship.route->mode!='g';
    auto& root=graph.nodes.front()->object;
    body.linear.updatePosition(seconds);
    airship.hull.applyWorldCorrection(root.worldPosition()-airship.hull.rootPose().columns[3].xyz,body.linear.velocity-airship.hull.velocity());
    body.linear.finishRotationalFriction();body.angular.acceleration={};
    const auto ground=ceHostedGround(terrain);const auto ray=ceHostedRay(terrain,sharedScenery,root.worldPosition(),root.boundingRadius(graph.context)+simd_length(body.linear.velocity)*seconds);
    airship.fraction+=double(seconds)*ce::AirshipPhysics::frequency;
    while(airship.fraction>=1){
        checkImportedWater(airship.hull.rootPose().columns[3].xyz,airship.piloted);
        airship.hull.step(airship.piloted,airship.input.throttle,-airship.input.yaw,airship.input.pitch,ground,ray,
                          airship.route?&*airship.route:nullptr);
        auto& hit=airship.hull.hullContact;
        importedTerrainImpact(hit.speedSquared,hit.point,hit.velocity,hit.angular);
        hit.speedSquared=0;
        if(airship.hatch){
            auto& tick=airship.hatchTick;
            if(tick&&tick!=120)++tick;
            if(tick==240)tick=0;
            const bool pressed=airship.piloted&&airship.input.fire>0;
            if(pressed&&!airship.hatchButtonDown&&(tick==0||tick==120))++tick;
            airship.hatchButtonDown=pressed;
            const float angle=-float(std::min(tick,240u-tick))*.017453289f;
            auto& hatch=graph.nodes[airship.hatch]->object;
            hatch.relative=simd_mul(graph.model.nodes[airship.hatch].relative,simd_matrix4x4(simd_quaternion(angle,V3{1,0,0})));
            hatch.updatePoseFlags(0x00500020);
        }
        --airship.fraction;
    }
    root.setRootAbsoluteTransformation(airship.hull.rootPose());
    body.linear.position=root.worldPosition();body.linear.velocity=airship.hull.velocity();
    body.sleepiness=parameters.framesBeforeSleep;
}
