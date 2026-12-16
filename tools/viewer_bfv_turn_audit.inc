// SPDX-License-Identifier: GPL-3.0-or-later
static void auditBfvTurning(Renderer* r,NSString* output){
    auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
    constexpr float dt=1.f/30,radToDegrees=57.2957795f;
    const auto start=soldier.state().object.worldPosition();
    const auto savedCamera=r->snapshotCamera;
    r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(start+bf::V3{3,2,3},start+bf::V3{0,.6f,0}));
    soldier.setFirstPersonAnimation(false);[r prepareSoldierBody];
    auto capture=[&](NSString* suffix){
        [r snapshot:[[output stringByDeletingPathExtension] stringByAppendingString:suffix] width:896 height:640];
    };
    auto heading=[](auto matrix){return std::atan2(matrix.columns[2].x,matrix.columns[2].z);};
    auto tick=[&](float delta){
        r->pendingControls.mouseX+=delta;
        bf::JeepLiveInput input;
        input.soldier=r->pendingControls.sample([r heldInfantryKeys],r->mouseSettings.sensitivity,r->mouseSettings.invert);
        world.step(soldier,input);soldier.visualUpdate(dt);[r updateSoldierModels];
        world.finishCameraFrame(dt);soldier.finishAnimationFrame();[r finishSoldierModelFrame];world.finishSoldierWeaponFrame(dt);
        return input.soldier.mouseX;
    };
    // Let the new third-person view finish blending into its standing pose.
    for(int frame=0;frame<30;++frame)tick(0);
    capture(@"-turn-start.png");
    for(bool moving:{false,true}){
        if(moving)r->keys.insert(13); // W, consumed by heldInfantryKeys.
        for(float target:{2.43f,-2.43f}){
            float body=heading(soldier.state().object.worldTransform()),camera=heading(world.playerCamera(soldier));
            float bodyChange=0,cameraChange=0,path=0;auto position=soldier.state().object.worldPosition();
            const float delta=target/bf::soldierMouseAxis(1,dt,r->mouseSettings.sensitivity);
            for(int frame=0;frame<36;++frame){
                const auto axis=tick(delta);
                bf::demand(std::abs(axis-target)<.001f,"BFV mouse axis lost relative motion");
                const float nextBody=heading(soldier.state().object.worldTransform()),nextCamera=heading(world.playerCamera(soldier));
                bodyChange+=std::remainder(nextBody-body,6.2831853f);cameraChange+=std::remainder(nextCamera-camera,6.2831853f);
                auto next=soldier.state().object.worldPosition();path+=simd_length((next-position).xz);
                body=nextBody;camera=nextCamera;position=next;
            }
            const std::string expected=moving?"Lb_RunForward":target>0?"Lb_TurnRight":"Lb_TurnLeft";
            bf::demand(soldier.lowerAnimation()->name()==expected&&bodyChange*target>.5f&&cameraChange*target>.5f&&
                world.playerState().alive,"BFV fast mouse input did not turn the deployed soldier and camera");
            if(moving)bf::demand(path>.5f&&std::abs(soldier.look().yaw)<.001f,"BFV running turn lost forward movement or body facing");
            if(!moving&&target>0)capture(@"-turn-right.png");
            std::cout<<"BFV_TURN "<<expected<<" axis="<<target<<" body_deg="<<bodyChange*radToDegrees
                <<" camera_deg="<<cameraChange*radToDegrees<<" path_m="<<path<<'\n';
        }
    }
    r->keys.erase(13);r->snapshotCamera=savedCamera;soldier.setFirstPersonAnimation(true);
    std::cout<<"PASS BFV deployed fast mouse turns in place and running\n";
}
