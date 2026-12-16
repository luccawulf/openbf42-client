// SPDX-License-Identifier: GPL-3.0-or-later
if(const auto* requested=std::getenv("OPENBF42_AUDIT_CE_WATER_CRASH")){
    auto& world=*active->jeepWorld;
    auto& soldier=*active->physicsPreview;
    const auto name=bf::canonical(requested);
    size_t model=0,entry=SIZE_MAX;
    for(;model<world.modelCount();++model){
        if(name!=world.modelDefinition(model).name||world.dynamics(model).removed())continue;
        if(const auto door=bf::vehicleEntryPoint(world.dynamics(model).graph,0)){entry=*door;break;}
    }
    bf::demand(entry!=SIZE_MAX,"No CE water test vehicle at an original spawn");
    auto& body=dynamic_cast<bf::PassiveVehiclePhysics&>(world.dynamics(model));
    const auto step=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);
        if(world.driving())world.cameraWorld(1.f/30);
        world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    soldier.relocateLiving(world.modelWorld(model,entry));
    bf::JeepLiveInput use;use.use=true;step(use);
    bf::demand(soldier.seated()&&world.drivenModel()==model,"Water test driver failed to board");
    bf::demand(body.eagleWaterDamageDepth&&active->terrain.finiteWater,"Missing original vehicle water depth");
    const float fatalDepth=*body.eagleWaterDamageDepth;
    bf::V3 lake{};float deepest=0;
    for(const auto& part:active->terrain.finiteWater->parts)for(size_t i=0;i+2<part.corners.size();i+=3){
        const auto p=(part.corners[i].position+part.corners[i+1].position+part.corners[i+2].position)/3.f;
        const float depth=p.y-active->terrain.heightAt(p.x,p.z);
        if(depth>deepest){lake=p;deepest=depth;}
    }
    bf::demand(deepest>5,"Aircraft water test needs deep water above a separate seabed");
    auto& root=body.graph.nodes[0]->object;
    auto drop=root.worldTransform();
    drop.columns[3].xyz=lake+bf::V3{0,3.f-fatalDepth,0};
    root.setRootAbsoluteTransformation(drop);
    body.body.linear.velocity={0,-6,0};
    const auto* armor=body.armorFor(0);
    const auto initial=armor->hitpoints;
    bool skimmed=false;
    if(fatalDepth<0){
        // The airship's lift can arrest a passive descent. Exercise the two sides
        // of its clearance rule independently of the rudder and propulsion.
        drop.columns[3].xyz=lake+bf::V3{0,.5f-fatalDepth,0};root.setRootAbsoluteTransformation(drop);
        body.body.linear.velocity={};step();
        bf::demand(!body.sankInEagleWater()&&armor->hitpoints==initial,"Airship damaged above its water clearance");
        skimmed=true;
        drop.columns[3].y=lake.y-fatalDepth-.5f;root.setRootAbsoluteTransformation(drop);
        body.body.linear.velocity={};
    }
    for(unsigned i=0;i<90&&!body.sankInEagleWater();++i){
        step();
        const float depth=lake.y-root.worldPosition().y;
        if(depth>=fatalDepth-1.f&&depth<fatalDepth){
            bf::demand(armor->hitpoints==initial,"Shallow CE water contact damaged the vehicle");
            skimmed=true;
        }
    }
    if(!skimmed||!body.sankInEagleWater()||!armor->destroyed||root.worldPosition().y<=lake.y-deepest+1){
        std::ostringstream error;error<<name<<" water check failed, depth "<<lake.y-root.worldPosition().y
            <<", gate "<<fatalDepth<<", shallow sample "<<skimmed<<", water event "<<body.sankInEagleWater()
            <<", hull "<<armor->hitpoints<<"/"<<initial;
        throw std::runtime_error(error.str());
    }
    if(fatalDepth<0)bf::demand(root.worldPosition().y>lake.y,"Airship did not receive its above-water hull event");
    if(active->vehicleModels.eagleWaterMarks){
        const auto at=root.worldPosition();
        const auto camera=bf::originalRigidInverse(bf::viewMatrix(bf::V3{at.x+3,lake.y+2,at.z+4},at));
        std::vector<bf::ParticleSprite> sprites;world.appendImportedBlastSprites(sprites,camera);
        const auto marks=std::count_if(sprites.begin(),sprites.end(),[](const auto& s){return s.texture=="ceripple"&&s.horizontal;});
        const auto spray=std::count_if(sprites.begin(),sprites.end(),[](const auto& s){return s.texture=="ceblast_smoke"&&s.color.z>s.color.x;});
        bf::demand(marks==2&&spray>=15,"Water death lost its spray or two flat ripple marks");
        bf::demand(bool(active->vehicleAudio),"Missing mixer for the CE splash");
        active->vehicleAudio->update(1.f/30,world,camera);
        const auto voices=active->vehicleAudio->audibleGameplaySources();
        bf::demand(std::any_of(voices.begin(),voices.end(),[](const auto& v){return v.recording=="sound/ce/crjuwatl.wav";}),
                   "Missing original water-impact recording");
        active->snapshotCamera=camera;
        for(int i=0;i<7;++i)step();
        [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-water-impact.png"] width:896 height:640];
        active->snapshotCamera.reset();
        std::cout<<"PASS water impact "<<spray<<" blue spray sprites, "<<marks<<" flat dripp.tga marks, crjuwatl.wav"<<std::endl;
    }
    std::cout<<"PASS active "<<name<<" crossed the "<<fatalDepth<<" m threshold; final depth "<<lake.y-root.worldPosition().y
             <<" m over a "<<deepest<<" m seabed"<<std::endl;
}
