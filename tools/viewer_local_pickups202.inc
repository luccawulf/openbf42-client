// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_PICKUPS202")){
    bf::demand(active->collectibles.has_value(),"Map has no authored pickups");
    auto& items=*active->collectibles;
    auto& soldier=*active->physicsPreview;
    auto& world=*active->jeepWorld;
    const auto origin=soldier.state().object.worldTransform();
    auto advance=[&](bf::JeepLiveInput input={}){
        world.step(soldier,input);world.finishCameraFrame(1.f/30);
        soldier.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
    };
    for(auto resource:{bf::MapCollectibles::Resource::Health,bf::MapCollectibles::Resource::Bullets}){
        // Choose a single placement so a tight cluster cannot combine grants.
        const bf::MapCollectibles::Placement* item=nullptr;bf::V3 target{};
        for(const auto& p:items.placements){
            if(items.definitions[p.definition].resource!=resource||items.hidden(p.instance))continue;
            const auto center=(p.bounds.minimum+p.bounds.maximum)*.5f;
            const auto foot=bf::V3{center.x,p.bounds.minimum.y+1,center.z};
            bool adjacent=false;
            const bf::GeometryBounds body{foot+bf::V3{-.4f,-1.02f,-.4f},foot+bf::V3{.4f,.8f,.4f}};
            for(const auto& other:items.placements)if(&other!=&p)
                adjacent|=simd_all(body.maximum>=other.bounds.minimum)&&simd_all(body.minimum<=other.bounds.maximum);
            if(!adjacent){item=&p;target=foot;break;}
        }
        bf::demand(item,"No isolated test pickup of the requested type");
        bf::demand(std::any_of(active->movingScenery.begin(),active->movingScenery.end(),[&](const auto& draw){
            return draw.instance==item->instance&&!draw.batches.empty();}),"Pickup has no visible mesh batches");
        const auto& def=items.definitions[item->definition];
        soldier.relocateLiving(bf::placementTransform(target,{0,0,0}));
        if(resource==bf::MapCollectibles::Resource::Health){
            auto* armor=soldier.obstacleArmor();
            armor->heal(armor->maxHitpoints);advance();
            bf::demand(!items.hidden(item->instance),"Full-health soldier consumed a health pack");
            soldier.damage(armor->maxHitpoints*.6f);
            const float before=armor->hitpoints;advance();
            bf::demand(std::abs(armor->hitpoints-std::min(armor->maxHitpoints,before+armor->maxHitpoints*def.amount/def.capacity))<.002f,
                "Contact failed to grant the scripted health");
        }else{
            auto& gun=world.soldierInventory()->items().at(2)->firearms();
            const int before=gun.ammo();
            bf::demand(before<int(def.capacity),"Pickup fixture needs a pistol below capacity");
            advance();
            bf::demand(gun.ammo()==std::min<unsigned>(before+def.amount,def.capacity),"Contact failed to add pistol rounds");
        }
        bf::demand(items.hidden(item->instance),"Consumed pickup still visible");
        soldier.relocateLiving(origin);
    }
    const auto hidden=[&]{return std::count_if(items.placements.begin(),items.placements.end(),[&](const auto& item){return items.hidden(item.instance);});};
    const auto removed=hidden();
    bf::demand(removed>=2,"Both consumed pickups must be hidden");
    for(unsigned i=0;i<44*30;++i)advance();
    bf::demand(hidden()==removed,"A pickup returned before its original delay");
    for(unsigned i=0;i<2*30;++i)advance();
    bf::demand(hidden()<removed,"Pickup did not respawn");
    std::cout<<"PASS "<<map<<" placed "<<items.placements.size()<<" pickups; health, ammunition, mesh visibility and hosted respawn"<<std::endl;
    // Exercise the same number key and held trigger delivered by the game view.
    bf::JeepLiveInput choose;choose.seat=2;advance(choose);
    for(unsigned i=0;i<35;++i)advance();
    const auto* sidearm=world.soldierInventory()->selectedItem();
    bf::demand(sidearm&&sidearm->definition().itemIndex==2,"Slot 2 failed to select the sidearm");
    // Sound emitters follow the weapon's animated hand attachment.
    soldier.visualUpdate(1.f/30);[active updateSoldierModels];
    const int loaded=sidearm->firearms().ammo();
    const auto priorShots=world.weaponShots();
    size_t reports=0;
    const auto normalSound=world.weaponSound;
    world.weaponSound=[&](const bf::GameplaySoundEvent& sound){
        if(sound.performance.find("/cegun.ssc")!=std::string::npos&&!sound.stop&&
           std::find(sound.patches.begin(),sound.patches.end(),0)!=sound.patches.end())++reports;
        if(normalSound)normalSound(sound);
    };
    bf::JeepLiveInput trigger;trigger.fire=true;
    for(unsigned i=0;i<26;++i)advance(trigger);
    // The host debits ammunition when the firing cycle finishes.
    for(unsigned i=0;i<60&&sidearm->firearms().fireRemaining()>0;++i)advance();
    world.weaponSound=normalSound;
    const auto shots=world.weaponShots()-priorShots;
    if(shots<2||int(shots)!=loaded-sidearm->firearms().ammo()||reports!=shots)
        throw std::runtime_error("CE pistol shots="+std::to_string(shots)+" rounds spent="+
            std::to_string(loaded-sidearm->firearms().ammo())+" shot sounds="+std::to_string(reports));
    soldier.visualUpdate(1.f/30);[active updateSoldierModels];
    [active snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-sidearm.png"] width:960 height:640];
    std::cout<<"PASS team "<<world.playerState().team<<" selected slot 2, fired "<<shots
             <<" CE projectiles and played "<<reports<<" shot reports"<<std::endl;
}
