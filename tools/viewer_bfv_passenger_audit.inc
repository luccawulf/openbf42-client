// SPDX-License-Identifier: GPL-3.0-or-later
// Enter the M151 through its own entry object, then exercise the default
// infantry map while the soldier remains parented to the passenger seat.
static void auditBfvPassenger(Renderer* r){
    auto& world=*r->jeepWorld;auto& soldier=*r->physicsPreview;
    auto tick=[&](bf::JeepLiveInput input={}){
        soldier.setFirstPersonAnimation(true);
        world.step(soldier,input);soldier.visualUpdate(1.f/30);
        [r updateSoldierModels];world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();[r finishSoldierModelFrame];world.finishSoldierWeaponFrame(1.f/30);
    };
    for(size_t model=0;model<world.modelCount();++model){
        auto& graph=world.dynamics(model).graph;
        if(graph.model.name!="mutt"||world.dynamics(model).removed())continue;
        for(size_t n=0;n<graph.model.nodes.size();++n){
            const auto& node=graph.model.nodes[n];
            if(node.name!="muttpassengerpco")continue;
            const auto entry=bf::vehicleEntryPoint(graph,n);
            bf::demand(entry.has_value(),"MUTT passenger boarding point missing");
            soldier.relocateLiving(world.modelWorld(model,*entry));
            const auto carried=world.soldierInventory()->itemName();
            bf::JeepLiveInput use;use.use=true;tick(use);
            // The driver's and passenger's two entry markers coincide on the M151.
            // Use boards the first available station; the numbered key selects the rider.
            if(world.drivenModel()==model&&world.occupiedControlNode()!=n){
                for(auto [id,owner]:bf::vehicleControlObjectIds(graph))if(owner==n){
                    bf::JeepLiveInput seat;seat.seat=id+1;tick(seat);break;
                }
            }
            bf::demand(world.drivenModel()==model&&world.occupiedControlNode()==n,"MUTT passenger failed to board");
            bf::demand(!world.occupiedControlMap()&&world.personalWeaponSeat(),"MUTT passenger lost infantry controls");
            bf::demand(world.soldierInventory()->itemName()==carried,"MUTT passenger seat switch changed the equipped weapon");
            const auto eye=world.playerCamera(soldier);
            bf::JeepLiveInput look;look.soldier.mouseX=.35f;
            for(unsigned i=0;i<45;++i)tick(look);
            const auto turned=world.playerCamera(soldier);
            bf::demand(simd_length(eye.columns[2].xyz-turned.columns[2].xyz)>.02f,"MUTT passenger camera failed to turn");
            const auto* gun=world.soldierInventory()->selectedItem();
            bf::demand(gun&&gun->firearms().ammo()>0,"MUTT passenger has no loaded personal weapon");
            const auto serial=gun->firearms().fireSerial();
            const auto ammo=gun->firearms().ammo();
            const auto shots=world.weaponShots();
            bf::JeepLiveInput fire;fire.fire=true;
            for(unsigned i=0;i<60&&world.weaponShots()==shots;++i)tick(i%8==0?fire:bf::JeepLiveInput{});
            if(gun->firearms().fireSerial()==serial||world.weaponShots()==shots){
                std::ostringstream failure;failure<<"MUTT passenger weapon "<<gun->definition().name<<" ammo "<<ammo<<" -> "
                    <<gun->firearms().ammo()<<", seat pose "<<soldier.lowerAnimation()->name()<<" flags "<<soldier.lowerAnimation()->flags()
                    <<", fire events "<<gun->firearms().fireSerial()-serial<<", projectiles "<<world.weaponShots()-shots;
                throw std::runtime_error(failure.str());
            }
            tick(use);
            bf::demand(!world.driving()&&!soldier.seated()&&!soldier.dead(),"MUTT passenger failed to leave");
            std::cout<<"PASS Saigon68 MUTT passenger entry, camera turn, personal weapon fire and exit\n";
            return;
        }
    }
    throw std::runtime_error("Saigon68 MUTT passenger station missing");
}
