// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_HULL_EFFECTS")){
    auto& world=*active->jeepWorld;auto& soldier=*active->physicsPreview;
    size_t model=0;
    for(;model<world.modelCount();++model){
        const auto& name=world.modelDefinition(model).name;
        if(active->vehicleModels.importedFighterParts.count(bf::canonical(name))&&
           !world.dynamics(model).destroyed()&&!world.modelRemoved(model))break;
    }
    bf::demand(model<world.modelCount(),"Need a live CE scout to audit vehicle damage effects");
    auto& body=world.dynamics(model);auto* hp=body.armorFor(0);
    bf::demand(hp&&hp->hitpoints==hp->maxHitpoints,"Source scout already damaged");
    const auto root=world.modelWorld(model,0);
    auto viewer=root;viewer.columns[3].xyz-=root.columns[2].xyz*12;
    soldier.relocateLiving(viewer);
    auto advance=[&]{
        world.step(soldier,{});world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    auto sprites=[&]{
        std::vector<bf::ParticleSprite> drawn;world.appendImportedBlastSprites(drawn,viewer);
        return drawn;
    };
    auto changeHealth=[&](float fraction){
        world.damageVehicle(body,0,hp->hitpoints-hp->maxHitpoints*fraction,root.columns[3].xyz,{});
    };
    for(int i=0;i<8;++i)advance();
    bf::demand(sprites().empty(),"Healthy parked CE scout emitted damage particles");
    changeHealth(.7f);for(int i=0;i<8;++i)advance();
    auto haze=sprites();
    bf::demand(std::any_of(haze.begin(),haze.end(),[](const auto& s){return s.texture=="ceblast_smoke"&&s.uv[0].x==.75f;}),
               "Missing first source damage-haze stage");
    changeHealth(.4f);for(int i=0;i<8;++i)advance();
    auto dark=sprites();
    bf::demand(std::any_of(dark.begin(),dark.end(),[](const auto& s){return s.texture=="cetrail_smoke";}),
               "Missing damaged vehicle black smoke");
    changeHealth(.1f);for(int i=0;i<8;++i)advance();
    auto fire=sprites();
    bf::demand(std::any_of(fire.begin(),fire.end(),[](const auto& s){
        return s.texture=="ceblast_smoke"&&s.uv[0].x!=.75f&&s.additive;
    }),"Missing severely damaged hull flame from the original atlas");
    bf::ObjectContact c{};c.normal={1,0,0};c.worldPoint=root.columns[3].xyz;
    const auto before=body.body.linear.velocity;
    body.body.linear.velocity={8,0,0};
    body.collision(0,c,1);
    body.body.linear.velocity=before;
    auto hasSound=[&](const std::string& name){
        bf::demand(bool(active->vehicleAudio),"Missing native vehicle mixer");
        active->vehicleAudio->update(1.f/30,world,viewer);
        const auto voices=active->vehicleAudio->audibleGameplaySources();
        return std::any_of(voices.begin(),voices.end(),[&](const auto& v){return v.recording=="sound/ce_vehicles/"+name;});
    };
    bf::demand(hasSound("vaircras.wav"),"Missing aircraft collision bank sound");
    changeHealth(0);
    const auto blast=sprites();
    bf::demand(body.destroyed()&&std::any_of(blast.begin(),blast.end(),[](const auto& s){return s.texture=="ceblast_flash";}),
               "Hull destruction did not show the explosion");
    bf::demand(hasSound("vairexp.wav"),"Missing detached aircraft destruction sound");
    for(int i=0;i<135;++i)advance();
    bf::demand(sprites().empty(),"CE hull particles survived their source lifetime");
    std::cout<<"PASS "<<map<<": scout haze, dark smoke, fire, collision WAV, destruction flash/smoke and detached explosion WAV"<<std::endl;
}
