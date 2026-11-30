// SPDX-License-Identifier: GPL-3.0-or-later
#include "soldier_radio_animation.hpp"
static void auditSoldierIk(Renderer* r,NSString* prefix) {
    std::vector<std::string> names;
    for(size_t model=0;model<r->vehicleModels.vehicles.size();++model){
        const auto& vehicle=r->vehicleModels.vehicles[model];
        for(const auto& binding:r->mountedSoldierIk[model].bindings)
            if(vehicle.nodes[binding.weaponNode].name=="browning_unlimited"&&names.empty()){names.push_back(vehicle.name);break;}
    }
    names.push_back("sbd");
    bf::demand(names.size()==2,"Native IK has no Browning fixture");names.push_back("daihatsu");names.push_back("willy");
    for(const auto& name:names){
        [r visitVehicle:name];bf::demand(r->jeepWorld&&r->physicsPreview&&r->previewProblem.empty(),"Native IK setup failed");
        auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
        auto vehicle=std::find_if(r->vehicleModels.vehicles.begin(),r->vehicleModels.vehicles.end(),[&](const auto& m){return m.name==name;});
        bf::demand(vehicle!=r->vehicleModels.vehicles.end(),"Native IK vehicle absent");const size_t model=size_t(vehicle-r->vehicleModels.vehicles.begin());
        auto& graph=world.dynamics(model).graph;const auto& bindings=r->mountedSoldierIk.at(model);
        bf::demand(bindings.issues.empty()&&!bindings.bindings.empty(),"Native IK targets unresolved");
        auto entry=bf::vehicleEntryPoint(graph,0);bf::demand(bool(entry),"Native IK entry absent");
        soldier.relocateLiving(world.modelWorld(model,*entry));
        auto tick=[&](bf::JeepLiveInput input={}){
            soldier.setFirstPersonAnimation(false);world.update(1.0/30,soldier,[&](bool){return input;});
            [r updateSoldierModels];world.finishCameraFrame(1.f/30);soldier.finishAnimationFrame();[r finishSoldierModelFrame];
            bf::demand(soldier.stoppedReason().empty()&&!soldier.dead(),"Native IK soldier stopped");
        };
        bf::JeepLiveInput use;use.use=true;tick(use);bf::demand(world.drivenModel()==model,"Native IK entry failed");
        auto binding=bindings.bindings.begin();
        if(name=="daihatsu") {
            binding=std::find_if(bindings.bindings.begin(),bindings.bindings.end(),[&](const auto& b){return vehicle->nodes[b.weaponNode].type=="animatedbundle";});
            bf::demand(binding!=bindings.bindings.end(),"Native passenger fixture lacks plain AnimatedBundle IK");
        }
        const auto owner=binding->controlNode;
        const auto positions=bf::vehiclePositions(graph);
        auto seat=std::find_if(positions.begin(),positions.end(),[&](const auto& p){return p.owner==owner;});
        bf::demand(seat!=positions.end(),"Native IK seat absent");
        bf::JeepLiveInput choose;choose.seat=seat->id+1;tick(choose);for(unsigned n=0;n<3;++n)tick();
        bf::demand(world.occupiedControlNode()==owner&&r->soldierBody.active,"Native IK owner/body not selected");
        const auto& body=r->soldierBody.model->body.skeleton();const auto& hands=r->soldierModels.at(world.playerState().team).model->skeleton();
        bf::demand(body.ikTargets.size()==2&&hands.ikTargets.size()==2,"Native mounted hand bindings did not reach both skeleton projections");
        for(const auto& [bone,target]:body.ikTargets){(void)target;
            for(unsigned axis=0;axis<4;++axis)for(unsigned row=0;row<4;++row)
                bf::demand(std::isfinite(body.world[bone].columns[axis][row]),"Native mounted hand pose is nonfinite");}
        const auto center=soldier.state().object.worldPosition()+bf::V3{0,.4f,0};
        r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{2.3f,1.1f,2.3f},center));
        const auto frame=soldier.visualFrames();const auto retained=body.world;
        [r snapshot:[prefix stringByAppendingFormat:@"-%s.png",name.c_str()] width:1280 height:900];
        bf::demand(soldier.visualFrames()==frame&&body.world.size()==retained.size(),"Native IK snapshot advanced animation");
        for(size_t b=0;b<retained.size();++b)for(unsigned c=0;c<4;++c)
            bf::demand(simd::all(body.world[b].columns[c]==retained[b].columns[c]),"Native IK snapshot changed pose");
        // Original Use requires a one-second gap after successful entry.
        for(unsigned n=0;n<35;++n)tick();
        for(unsigned sample=0;sample<3&&world.driving();++sample)tick(use);
        bf::demand(!world.driving()&&!soldier.seated(),"Native IK return to soldier failed");
        bf::demand(r->soldierBody.model->body.skeleton().ikTargets.empty()&&r->soldierModels.at(world.playerState().team).model->skeleton().ikTargets.empty(),"Native exit retained mounted grip targets");
        std::cout<<"PASS native_mounted_hands vehicle="<<name<<" seat="<<seat->id<<" producer="<<vehicle->nodes[binding->weaponNode].name<<" targets=2 return_clear=1\n";
        r->snapshotCamera.reset();
    }
    // Exercise the same original radio descriptor and soldier consumer used by
    // local-message delivery. Input/menu initiation is audited independently.
    auto& soldier=*r->physicsPreview;soldier.setFirstPersonAnimation(false);
    soldier.resetDefaultAnimations();
    bf::demand(r->soldierBody.model&&r->soldierBody.model->faceState()&&
        r->soldierBody.model->faceState()->name()=="FaceLook","Native default facial producer missing");
    size_t expressions=0;std::set<std::string> seenFaces;
    for(unsigned message:{31u,32u,36u,39u,40u,44u,48u}){
        const auto radio=bf::soldierRadioAnimation("UsEnglish",message);
        bf::demand(radio&&radio->handSign>=0,"Original radio gesture fixture missing");
        soldier.speakAnimation(radio->handSign,radio->symbols);
        bf::demand(soldier.overlayAnimation(),"Radio did not start authored hand-sign overlay");
        for(unsigned tick=0;tick<180;++tick){
            soldier.visualUpdate(1.f/30);soldier.finishAnimationFrame();[r finishSoldierModelFrame];
            const auto* face=r->soldierBody.model->faceState();bf::demand(face&&face->activeClip(),"Radio facial clip did not reach native model");
            seenFaces.insert(face->name());
        }
        ++expressions;
    }
    bf::demand(expressions==7&&seenFaces.size()>3,"Native radio expression/gesture path did not animate");
    const auto& head=r->soldierBody.model->face->skeleton();
    const auto origin=bf::originalTransformPoint(soldier.state().object.worldTransform(),head.world.front().columns[3].xyz);
    r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(origin+bf::V3{.8f,.1f,1.2f},origin));
    const auto frame=soldier.visualFrames();
    [r snapshot:[prefix stringByAppendingString:@"-face.png"] width:1280 height:900];
    bf::demand(soldier.visualFrames()==frame,"Facial snapshot advanced the display clock");r->snapshotCamera.reset();
    std::cout<<"PASS native facial producer FaceLook, radio_gestures="<<expressions<<" face_states="<<seenFaces.size()<<" bound_head_render=1\n";
    std::cout<<"PASS native mounted soldier animations: authored gun/effect/passenger anchors, shared view targets, repeat render and return-to-soldier clearing\n";
}
