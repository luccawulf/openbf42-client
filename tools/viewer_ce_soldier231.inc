// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_SOLDIER231")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    auto& items=*active->collectibles;
    auto tick=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);soldier.visualUpdate(1.f/30);[active updateSoldierModels];[active updateCanopyModels];
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();
        [active finishSoldierModelFrame];world.finishSoldierWeaponFrame(1.f/30);
    };
    unsigned lower=0,upper=0,selected=0,submits=0;
    bf::demand(bool(active->eagleSoldier),"The client did not load the CE player");
    active->eagleSoldier->observedPose=[&](unsigned lo,unsigned hi,unsigned skin){
        lower=lo;upper=hi;selected=skin;++submits;
    };
    auto picture=[&](NSString* name){
        const auto at=soldier.state().object.worldPosition();
        active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(at+bf::V3{1.9f,.5f,2.1f},at));
        soldier.setFirstPersonAnimation(false);tick();
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:name] width:896 height:640];
        active->snapshotCamera.reset();
    };
    picture(@"-player-standing.png");
    bf::demand(submits&&selected==unsigned(world.playerState().team==2),"Wrong CE team skin on the standing player");
    const auto standing=lower;
    bf::JeepLiveInput moving;moving.soldier.forward=1;
    for(unsigned i=0;i<12;++i)tick(moving);
    picture(@"-player-walking.png");
    bf::demand(lower!=standing,"Moving CE player retained its standing morph pose");
    std::cout<<"PASS team "<<world.playerState().team<<" source soldier reached Metal, ANM frames "<<standing<<"/"<<lower<<", upper "<<upper<<std::endl;
    active->eagleSoldier->observedPose=nullptr;
    bool grenade=false;
    const bf::MapCollectibles::Placement* parachute=nullptr;
    for(const auto& p:items.placements){
        const auto kind=items.definitions[p.definition].resource;
        if(kind==bf::MapCollectibles::Resource::Parachute)parachute=&p;
        if(unsigned(kind)!=17)continue;
        const auto& mesh=active->scene.meshes.at(active->scene.instances[p.instance].mesh);
        for(const auto& part:mesh.parts){
            bf::demand(part.texture.find("fphand")==std::string::npos,"A pickup displays first-person hand geometry");
            if(part.texture.find("gren64")!=std::string::npos)grenade=true;
        }
    }
    bf::demand(grenade&&parachute,"Missing original grenade or parachute pickup");
    auto initial=soldier.state().object.worldTransform();
    items.reset();
    const auto center=(parachute->bounds.minimum+parachute->bounds.maximum)*.5f;
    soldier.relocateLiving(bf::placementTransform(center,{}));
    world.updateMapCollectibles(soldier,2.);
    bf::demand(items.hidden(parachute->instance)&&items.selectedSupply()&&items.selectedSupply()->resource==bf::MapCollectibles::Resource::Parachute,
               "Parachute pickup did not enter the item selector");
    world.updateMapCollectibles(soldier,48.);
    bf::demand(!items.hidden(parachute->instance),"A duplicate parachute pickup was consumed");
    auto airborne=initial;airborne.columns[3].y+=40;soldier.relocateLiving(airborne);
    for(unsigned i=0;i<4;++i)tick();
    bf::demand([active useCarriedVehicleSupply:NO]&&soldier.parachuteOpen()&&items.selectedSupply()&&
               ![active useCarriedVehicleSupply:NO],"Carried parachute did not open once in flight");
    bf::demand(active->eagleCanopyFrames.size()==13,"Missing original APARACH morph frames");
    [active updateCanopyModels];
    for(unsigned i=0;i<32;++i)tick();
    if(!soldier.parachuteOpen())throw std::runtime_error("CE canopy closed before touchdown, height "+
        std::to_string(soldier.state().object.worldPosition().y-active->terrain.facetedCollisionSurfaceAt(soldier.state().object.worldPosition().x,soldier.state().object.worldPosition().z).height));
    bf::demand(active->canopyModels.at(active->soldierVisualTeam).active,"CE canopy was open but absent from the render loop");
    const auto chuteAt=soldier.state().object.worldPosition();
    active->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(chuteAt+bf::V3{12,7,23},chuteAt+bf::V3{0,7,0}));
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-player-parachute.png"] width:896 height:640];
    active->snapshotCamera.reset();
    std::cout<<"PASS grenade world mesh and parachute pickup, duplicate rejection, HUD selection and use while airborne"<<std::endl;
    for(unsigned i=0;i<150;++i)tick();
    const auto v=soldier.state().physics.velocity;
    const auto heading=soldier.state().object.worldTransform().columns[2].xyz;
    bf::demand(soldier.parachuteOpen()&&std::abs(v.y+2.714f)<.06f&&
        std::abs(simd_dot(v,heading)-14.10f)<.15f,"Open CE canopy failed to reach its authored glide and descent");
    std::cout<<"PASS open canopy glide "<<simd_dot(v,heading)<<" m/s, descent "<<-v.y<<" m/s"<<std::endl;
    soldier.relocateLiving(initial);
    for(unsigned i=0;i<120&&soldier.parachuteOpen();++i)tick();
    bf::demand(!soldier.parachuteOpen(),"CE canopy remained attached after landing");
    items.reset();
}
