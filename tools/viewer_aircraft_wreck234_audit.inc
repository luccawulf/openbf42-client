// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise real Armor destruction, effect creation, shared world physics and Metal rendering.
static void auditAircraftWreck234(Renderer* r,const std::string& name,NSString* prefix){
    [r createPhysicsWorldAwaitingSpawn:NO];
    bf::demand(r->jeepWorld&&r->physicsPreview&&r->particles&&r->previewProblem.empty(),"Aircraft wreck playtest failed to start");
    auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
    auto debris=r->particles->emittedObjectWorld().lock();
    std::vector<std::string> expected;
    if(name=="f117a")expected={"f-117awreckwing","f-117awrecktail"};
    else if(name=="b17")expected={"wreck_b17_2_m1","wreck_b17_3_m1"};
    else throw std::runtime_error("Aircraft wreck playtest expects F117A or B17");
    size_t model=0;
    for(;model<world.modelCount();++model)if(world.modelDefinition(model).name==name&&!world.modelRemoved(model))break;
    bf::demand(model<world.modelCount()&&debris,"Requested aircraft or emitted-object world missing from this map");
    auto& aircraft=world.dynamics(model);auto* armor=aircraft.armorFor(0);
    bf::demand(armor&&!armor->destroyed,"Aircraft was already destroyed");
    // Break up in clear air. Ground impact, spawning and later removal run in the normal world.
    auto& root=aircraft.graph.nodes.front()->object;
    auto pose=root.worldTransform();pose.columns[3].y+=85;
    root.setRootAbsoluteTransformation(pose);aircraft.body.linear.position=root.worldPosition();
    aircraft.body.linear.velocity={4,0,8};aircraft.body.sleepiness=100;
    auto viewer=pose;viewer.columns[3].xyz+=bf::V3{28,2,-32};
    auto observer=viewer;
    observer.columns[3].y=r->terrain.facetedCollisionSurfaceAt(observer.columns[3].x,observer.columns[3].z).height+1;
    soldier.relocateLiving(observer);
    r->objectManagerCameraPosition=viewer.columns[3].xyz;
    r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(viewer.columns[3].xyz,root.worldPosition()));
    world.damageVehicle(aircraft,0,armor->hitpoints+1,root.worldPosition(),{});
    bf::demand(armor->destroyed,"Lethal aircraft damage did not reach Armor destruction");
    struct Observed {
        bf::V3 start{};std::string mesh;float moved=0;int first=-1,last=-1;
        bool opaque=false,faded=false,smokeMount=false;unsigned smokeFrames=0;
    };
    std::map<std::string,Observed> seen;
    bool photographed=false;
    for(int tick=0;tick<900;++tick){
        world.step(soldier,{});world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        bf::demand(r->particles&&r->particleProblem.empty(),("Wreck particle simulation failed: "+r->particleProblem).c_str());
        bf::demand(soldier.stoppedReason().empty(),soldier.stoppedReason().c_str());
        const auto sprites=r->particles->sprites(*r->snapshotCamera);
        bf::V3 center{};size_t matches=0;const auto meshes=debris->visuals();
        for(auto* part:debris->responseBodies()){
            const auto& def=part->graph.model;
            if(std::find(expected.begin(),expected.end(),def.name)==expected.end())continue;
            const auto point=part->graph.nodes.front()->object.worldPosition();
            auto& result=seen[def.name];
            if(result.first<0){result.first=tick;result.start=point;result.mesh=def.nodes.front().mesh;}
            result.last=tick;result.moved=std::max(result.moved,simd_distance(result.start,point));
            const auto visual=std::find_if(meshes.begin(),meshes.end(),[&](const auto& draw){
                return draw.mesh==result.mesh&&simd_distance(draw.world.columns[3].xyz,point)<.002f;
            });
            bf::demand(visual!=meshes.end(),"Wreckage physics and presentation transforms disagree");
            const int age=tick-result.first;
            if(age==30)result.opaque=visual->alpha==255;
            if(age==270)result.faded=visual->alpha>0&&visual->alpha<255;
            for(const auto& node:def.nodes)if(node.name=="e_scrapmetalsmoke"){
                result.smokeMount=true;
                if(age<8||age>30||result.moved<2.f)continue;
                const auto mount=bf::originalMatrixMultiply(node.model,visual->world).columns[3].xyz;
                if(std::any_of(sprites.begin(),sprites.end(),[&](const auto& p){
                    return p.texture=="texture/e_muzs2_i"&&simd_distance(p.center,mount)<2.5f;
                }))++result.smokeFrames;
            }
            center+=point;++matches;
        }
        if(!photographed&&tick>=12&&matches==expected.size()){
            center/=float(matches);
            r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{9,4,-13},center));
            [r updateSpawnMenu:0];NSString* image=[prefix stringByAppendingString:@"-wreck.png"];
            [r snapshot:image width:1280 height:720];
            // Hide only these detached meshes for the control image. Explosion,
            // smoke, hull and the rest of the rendered frame remain present.
            std::map<std::string,std::vector<DrawBatch>> hidden;
            for(const auto& [_,piece]:seen)hidden[piece.mesh].swap(r->particleMeshBatches.at(piece.mesh));
            auto reference=[prefix stringByAppendingString:@"-without-wreck.png"];
            [r snapshot:reference width:1280 height:720];
            for(auto& [mesh,batches]:hidden)batches.swap(r->particleMeshBatches.at(mesh));
            auto pixels=presentationPixelDifference(image,reference,1);
            bf::demand(pixels>12,"Detached aircraft meshes did not appear in Metal");
            photographed=true;std::cout<<name<<" wreck changed_pixels="<<pixels<<std::endl;
        }
        if(tick==42&&matches==expected.size()){
            center/=float(matches);
            r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{14,8,-20},center));
            [r snapshot:[prefix stringByAppendingString:@"-separated.png"] width:1280 height:720];
        }
        if(!matches&&photographed)break;
        if(tick>30&&seen.size()!=expected.size())throw std::runtime_error("Destruction failed to produce both authored wreckage pieces for "+name);
    }
    bf::demand(photographed&&seen.size()==expected.size(),"Incomplete aircraft wreck visuals");
    for(const auto& [piece,result]:seen){
        bf::demand(result.moved>.5f&&result.opaque&&result.faded&&result.first<10&&result.last-result.first>=299&&result.last-result.first<=302,
            ("Detached part motion, fade or recovered ten-second expiry was wrong for "+piece+
             " at ticks "+std::to_string(result.first)+".."+std::to_string(result.last)).c_str());
        const bool shouldSmoke=piece!="f-117awrecktail";
        bf::demand(result.smokeMount==shouldSmoke&&(!shouldSmoke||result.smokeFrames>=3),
            ("Wrong smoke attachment or missing smoke along the path of "+piece+", frames="+std::to_string(result.smokeFrames)).c_str());
        std::cout<<"PASS "<<name<<" destroyed, "<<piece<<" moved "<<result.moved<<" m, visible at "
            <<result.first<<".."<<result.last<<" ticks, faded and expired, smoke_frames="<<result.smokeFrames<<std::endl;
    }
}
