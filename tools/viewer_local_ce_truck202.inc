// SPDX-License-Identifier: GPL-3.0-or-later
if(const auto* requested=std::getenv("OPENBF42_AUDIT_CE_TRUCK202")){
    const std::string target=std::string(requested)=="1"?"cetruck":bf::canonical(requested);
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
#include "viewer_ce_vehicle_audio_check.inc"
    auto advance=[&](bf::JeepLiveInput in={}){
        world.step(soldier,in);
        if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    size_t model=SIZE_MAX,entry=SIZE_MAX;float nearest=INFINITY;
    for(size_t i=0;i<world.modelCount();++i){
        auto& body=world.dynamics(i);
        if(world.modelDefinition(i).name!=target)continue;
        if(!body.handlesOwnTerrainContacts||body.removed()||body.destroyed(0))continue;
        const auto found=bf::vehicleEntryPoint(body.graph,0);
        if(!found)continue;
        const auto distance=simd_distance_squared(soldier.state().object.worldPosition(),world.modelWorld(i,*found).columns[3].xyz);
        if(distance<nearest){model=i;entry=*found;nearest=distance;}
    }
    bf::demand(model!=SIZE_MAX,"No live CE truck with an entry");
    const auto& wheels=active->vehicleModels.importedTruckWheels.at(world.modelDefinition(model).name);
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput use;use.use=true;advance(use);
    bf::demand(world.drivenModel()==model&&soldier.seated(),"E failed to enter the CE truck driver position");
    bf::demand(ceRecordingPitch(model,"vcastart.wav")>0,"Missing wheeled vehicle starter recording");
    const auto start=world.modelWorld(model,0).columns[3].xyz;
    const auto inside=world.playerCamera(soldier);
    bf::demand(simd_distance(inside.columns[3].xyz,start)<15,"Truck driver camera did not follow the cab");
    if(std::getenv("OPENBF42_AUDIT_CE_COCKPIT204"))
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-driver-eye.png"] width:960 height:640];
    std::array<bf::M4,4> wheelStart;
    for(size_t i=0;i<wheels.size();++i)wheelStart[i]=world.modelWorld(model,world.modelDefinition(model).find(wheels[i]));
    bf::JeepLiveInput drive;drive.soldier.forward=1;
    for(unsigned i=0;i<108;++i)advance(drive);
    bf::demand(ceRecordingPitch(model,"vcareng.wav")>1,"Driven wheeled vehicle engine did not gain pitch");
    const auto end=world.modelWorld(model,0).columns[3].xyz;
    const auto distance=simd_distance(start.xz,end.xz);
    bf::demand(world.drivenModel()==model&&distance>.5f&&std::isfinite(simd_length(end)),"CE truck did not move under normal driver input");
    for(size_t i=0;i<wheels.size();++i){
        const auto pose=world.modelWorld(model,world.modelDefinition(model).find(wheels[i]));
        bf::demand(simd_distance(pose.columns[3].xyz,end)<8&&simd_distance(pose.columns[3].xyz,wheelStart[i].columns[3].xyz)>.25f,
                   "Truck wheel failed to follow its chassis");
    }
    world.selectCamera(bf::VehicleCameraCommand::Chase);
    for(unsigned i=0;i<60;++i)advance();
    const auto cab=world.modelWorld(model,0).columns[3].xyz;
    const auto outside=world.playerCamera(soldier);
    const auto ground=active->terrain.facetedCollisionSurfaceAt(cab.x,cab.z).height;
    bf::demand(std::abs(cab.y-ground)<5,"Truck left the surface during the drive");
    bf::demand(simd_dot(outside.columns[2].xyz,simd_normalize(cab-outside.columns[3].xyz))>.7f,
               "Chase camera is looking away from the truck");
#include "viewer_ce_armament_check.inc"
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-ce-truck.png"] width:960 height:640];
    advance(use);
    bf::demand(!world.driving()&&!soldier.seated()&&!soldier.dead(),"E failed to exit the CE truck");
    bf::demand(ceRecordingPitch(model,"vcaengof.wav")>0&&ceRecordingPitch(model,"vcareng.wav")==0,
               "Exiting did not stop the original engine and play shutdown");
    std::cout<<"PASS "<<map<<" "<<target<<" E enter, camera, four wheels, "
             <<distance<<" metres driven, chase view and E exit"<<std::endl;
}
