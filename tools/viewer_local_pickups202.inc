// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_CE_MOTION_SOUND")){
    auto& s=*active->physicsPreview;auto& world=*active->jeepWorld;
    auto tick=[&](bf::JeepLiveInput in={}){
        world.step(s,in);world.finishCameraFrame(1.f/30);s.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        active->vehicleAudio->update(1.f/30,world,world.playerCamera(s));
    };
    auto audible=[&](const std::string& name){
        const auto voices=active->vehicleAudio->audibleGameplaySources();
        return std::any_of(voices.begin(),voices.end(),[&](const auto& voice){return voice.recording=="sound/ce_player/"+name+".wav";});
    };
    bf::demand(active->hasEagleMovementSounds&&bool(active->terrain.finiteWater),"CE map lacks water or movement recordings");
    auto airborne=s.state().object.worldTransform();airborne.columns[3].y+=160;
    s.relocateLiving(airborne);for(int i=0;i<4;++i)tick();
    s.addExplosionAcceleration({0,-975,0},double(world.frames())/30);
    bool fall=false;
    for(int i=0;i<12;++i){tick();fall|=audible("grfall");}
    bf::demand(fall,"Descending CE soldier did not play GRFALL");
    bf::V3 lake{};float deepest=0;
    for(const auto& part:active->terrain.finiteWater->parts)for(size_t i=0;i+2<part.corners.size();i+=3){
        const auto c=(part.corners[i].position+part.corners[i+1].position+part.corners[i+2].position)/3.f;
        const float depth=c.y-active->terrain.heightAt(c.x,c.z);
        if(depth>deepest){lake=c;deepest=depth;}
    }
    bf::demand(deepest>3,"CE map lacks a test swimming site");
    s.addExplosionAcceleration(-s.state().physics.velocity*30.f,double(world.frames())/30);tick();
    s.relocateLiving(bf::placementTransform(lake+bf::V3{0,-.6f,0},{}));
    bf::JeepLiveInput move;move.soldier.forward=1;bool swim=false;
    for(int i=0;i<90&&!s.dead();++i){tick(move);swim|=audible("cswim");}
    bf::demand(swim,"Moving CE swimmer did not play CSWIM");
    for(int i=0;i<8;++i)tick();
    bf::demand(!audible("cswim"),"Swimming loop continued after movement input stopped");
    std::cout<<"PASS CE falling voice, moving swim loop and silent idle swimmer"<<std::endl;return;
}
if(std::getenv("OPENBF42_AUDIT_CE_HULLS231")){
    auto& s=*active->physicsPreview;auto& world=*active->jeepWorld;
    const auto& gun=world.soldierInventory()->items().at(2)->firearms().definition();
    const auto& round=active->weaponCatalog.projectiles.at(bf::canonical(gun.projectile));
    bf::demand(bool(round.eagleBulletDamage),"Pistol lacks its authored CE projectile damage");
    std::set<int> columns;bool checkedAircraft=false;
    auto tick=[&]{world.step(s,{});world.finishCameraFrame(1.f/30);s.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);};
    for(size_t i=0;i<world.modelCount();++i){
        const auto& model=world.modelDefinition(i);auto& vehicle=world.dynamics(i);
        auto it=active->vehicleModels.importedHulls.find(bf::canonical(model.name));
        if(it==active->vehicleModels.importedHulls.end())continue;
        const auto& h=it->second;
        const bool protectedHull=h.surviveBullet&&!checkedAircraft;
        if(!protectedHull&&columns.count(h.percent[0]))continue;
        auto* hp=vehicle.armorFor(0);auto* mesh=vehicle.graph.geometryMesh(0);
        if(!hp||hp->removed||hp->destroyed||!mesh||mesh->collisionLods.empty())continue;
        const auto& collision=mesh->collisionLods.front();bf::V3 top{0,-INFINITY,0};
        for(const auto& face:collision.faces){
            bf::V3 p[3];for(size_t j=0;j<3;++j)p[j]=bf::originalTransformPoint(world.modelWorld(i,0),collision.vertices.at(face.vertices[j]).position*model.nodes[0].meshScale);
            const auto center=(p[0]+p[1]+p[2])/3;
            if(center.y>top.y&&std::abs(simd_cross(p[1]-p[0],p[2]-p[0]).y)>.01f)top=center;
        }
        if(!std::isfinite(top.y))continue;
        auto shoot=[&]{
            bf::VehicleWeaponShot incoming;incoming.weapon=gun.name;incoming.projectile=gun.projectile;
            incoming.world=bf::placementTransform(top+bf::V3{0,1.25f,0},{0,90,0});
            incoming.velocity={0,-gun.velocity,0};double now=double(world.frames())/30;
            world.weaponProjectiles().spawn(round,incoming,nullptr,now,now,{},world.playerState().id);
            for(int n=0;n<3;++n)tick();
        };
        const auto before=hp->hitpoints;const float expected=std::trunc(*round.eagleBulletDamage*h.percent[0]/100.f);
        shoot();
        if(hp->hitpoints!=before-expected)throw std::runtime_error("CE pistol against "+model.name+" lost "+std::to_string(before-hp->hitpoints)+" expected "+std::to_string(expected));
        columns.insert(h.percent[0]);
        if(protectedHull&&expected>0){hp->setHitpoints(expected);shoot();bf::demand(hp->hitpoints==expected&&!hp->destroyed,"Aircraft was destroyed by a final small-arms hit");checkedAircraft=true;}
        if(columns.size()>=2&&checkedAircraft)break;
    }
    bf::demand(columns.size()>=2&&checkedAircraft,"CE range missed its two armor classes or aircraft");
    std::cout<<"PASS actual pistol projectile impacts on two CE armor classes and small-arms protection on an aircraft"<<std::endl;return;
}
if(std::getenv("OPENBF42_AUDIT_CE_ARMOR231")){
    auto& s=*active->physicsPreview;auto& world=*active->jeepWorld;auto& pickups=*active->collectibles;
    auto* hp=s.obstacleArmor();
    bf::demand(hp&&hp->maxHitpoints==100&&s.collisionMass()==20,"CE player spawned with the wrong health or mass");
    hp->heal(100);
    const auto start=s.state().object.worldTransform();
    bool heardHurt=false,heardStep=false,heardDeath=false;
    auto listen=[&]{
        bf::demand(bool(active->vehicleAudio),"No playback mixer for original CE player sounds");
        active->vehicleAudio->update(1.f/15,world,world.playerCamera(s));
        for(const auto& voice:active->vehicleAudio->audibleGameplaySources()){
            if(voice.left<=0&&voice.right<=0)continue;
            heardHurt|=voice.recording.find("ce_player/grhit")!=std::string::npos;
            heardDeath|=voice.recording.find("ce_player/grdies")!=std::string::npos;
            heardStep|=voice.recording.find("openbf42/steps/")!=std::string::npos;
        }
    };
    for(unsigned points:{100u,200u}){
        auto found=std::find_if(pickups.placements.begin(),pickups.placements.end(),[&](const auto& p){
            const auto& item=pickups.definitions[p.definition];
            return item.resource==bf::MapCollectibles::Resource::Armor&&item.amount==points;
        });
        bf::demand(found!=pickups.placements.end(),"CE test level lacks its armor pickups");
        const auto center=(found->bounds.maximum+found->bounds.minimum)*.5f;
        s.relocateLiving(bf::placementTransform({center.x,found->bounds.minimum.y+1,center.z},{}));
        world.step(s,{});world.finishCameraFrame(1.f/30);s.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        bf::demand(s.eagleArmor()==points&&pickups.hidden(found->instance),"Walking over CE armor failed to equip it");
        const float before=hp->hitpoints;
        s.damage(20);listen();
        const unsigned absorbed=points==100?10:15;
        bf::demand(hp->hitpoints==before-(20-absorbed)&&s.eagleArmor()==points-absorbed,"CE vest/health debit differs from retail");
    }
    bf::demand(active->hasEagleFootsteps,"No map footfall sound paths loaded");
    s.relocateLiving(start);
    bf::JeepLiveInput move;move.soldier.forward=1;
    for(unsigned i=0;i<120;++i){
        world.step(s,move);world.finishCameraFrame(1.f/30);s.finishAnimationFrame();world.finishSoldierWeaponFrame(1.f/30);
        listen();
    }
    s.damage(1000);listen();
    bf::demand(s.dead()&&s.eagleDeathSeconds()==0,"CE fatal hit did not start the death clip at its first frame");
    bf::demand(heardHurt&&heardDeath&&heardStep,("Missing mixed CE player audio: footstep="+std::to_string(heardStep)+" injury="+std::to_string(heardHurt)+" death="+std::to_string(heardDeath)).c_str());
    std::cout<<"PASS Fortress armor, 100 HP, mass 20, half and three-quarter absorption, moving footfalls, injury and death recordings"<<std::endl;
    return;
}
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
    // Let the full held firing cycle complete before checking repeat fire.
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
#include "viewer_ce_hud_check.inc"
#include "viewer_ce_vehicle_supplies.inc"
#include "viewer_ce_equipment228.inc"
