// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/vehicle_weapons.hpp"
#include <cstring>
static void vehicleWeaponTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    test("AI projectile origin follows the selected barrel and the original component product",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.projectilePosition={2,3,4};
        d.muzzles.push_back({{5,6,7},{}});
        VehicleWeaponState single(d);check(simd::all(single.aiProjectileOrigin()==V3{10,18,28}));
        d.muzzles.push_back({{8,9,10},{}});
        VehicleWeaponState together(d);check(simd::all(together.aiProjectileOrigin()==d.projectilePosition));
        d.asynchronous=true;VehicleWeaponState alternate(d);
        check(simd::all(alternate.aiProjectileOrigin()==V3{10,18,28}));
        alternate.trigger(true,matrix_identity_float4x4,{},-10,30);
        check(simd::all(alternate.aiProjectileOrigin()==V3{16,27,40}));
    });
    test("FireArms synchronous ammunition commits only when cooldown completes",[]{
        VehicleWeaponDefinition d;d.name="fixture";d.projectile="bullet";d.magazineSize=3;d.magazines=1;d.roundsPerSecond=4;d.muzzles.resize(2);
        VehicleWeaponState w(d);auto pose=matrix_identity_float4x4;
        check(w.trigger(false,pose,{},-10,30).empty());
        auto first=w.trigger(true,pose,{},-10,30);check(first.size()==2&&first[0].barrel==0&&first[1].barrel==1&&w.ammo()==3);
        check(w.trigger(true,pose,{},-10,30).empty());w.update(.125f,30);check(w.ammo()==3&&w.coolingDown());
        w.update(.125f,30);check(w.ammo()==1&&!w.coolingDown());
        auto last=w.trigger(true,pose,{},-10,30);check(last.size()==1&&last[0].barrel==0&&w.ammo()==1);
        w.update(.25f,30);check(w.ammo()==0&&w.trigger(true,pose,{},-10,30).empty());
    });
    test("FireArms tracer replaces both barrels at the authored three-cycle interval",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.tracer="tracer";d.magazineSize=900;d.roundsPerSecond=4;d.muzzles.resize(2);d.tracerInterval=ParticleDistribution::parse("CRD_NONE/3/0/0");
        VehicleWeaponState w(d);
        for(unsigned cycle=0;cycle<9;++cycle){auto shots=w.trigger(true,matrix_identity_float4x4,{},-10,30);check(shots.size()==2);
            for(auto& s:shots)check(s.tracer==(cycle%3==2)&&s.projectile==(cycle%3==2?"tracer":"bullet"));w.update(.25f,30);}
        check(w.ammo()==882);
    });
    test("Random tracer intervals share the world stream with other guns and barrel activation",[]{
        ParticleRandom world(123);
        VehicleWeaponDefinition d;d.projectile="bullet";d.tracer="tracer";d.magazineSize=60;
        d.roundsPerSecond=4;d.muzzles.resize(4);d.tracerInterval=ParticleDistribution::parse("CRD_UNIFORM/1/5/0");
        VehicleWeaponState first(d,ParticleRandom::initialSeed,&world),second(d,ParticleRandom::initialSeed,&world);
        std::string pattern;
        VehicleWeaponFireContext context;
        context.realizeProjectiles=[&](const std::vector<VehicleWeaponShot>& shots){
            check(shots.size()==1&&!shots.front().realized);
            pattern+=shots.front().tracer?'T':'.';
            world.uniform(); // One lifetime draw for this projectile.
        };
        for(unsigned salvo=0;salvo<8;++salvo){
            auto shots=first.trigger(true,matrix_identity_float4x4,{},-10,30,&context);
            check(shots.size()==4&&std::all_of(shots.begin(),shots.end(),[](const auto& shot){return shot.realized;}));
            first.update(.25f,30);
        }
        check(pattern==".TTTT..TTTTTTTT.......TTTT..TTTT"&&world.uniform()==0x1.faecp-5f);
    });
    test("FireArms cooldown has no carried fraction or catch-up bursts",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=900;d.roundsPerSecond=12;d.muzzles.resize(2);
        VehicleWeaponState w(d);unsigned count=0;
        for(unsigned tick=0;tick<30;++tick){w.update(1.f/30,30);count+=w.trigger(true,matrix_identity_float4x4,{},-10,30).size();}
        check(count==20&&w.ammo()==882);w.update(1,30);check(w.ammo()==880&&w.fireRemaining()==0);
    });
    test("FireArms asynchronous barrels and blast ammunition use one round per cycle",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=3;d.roundsPerSecond=4;d.muzzles.resize(2);d.asynchronous=true;
        VehicleWeaponState w(d);
        for(int barrel:{0,1,0}){auto shots=w.trigger(true,matrix_identity_float4x4,{},-10,30);check(shots.size()==1&&shots[0].barrel==barrel);w.update(.25f,30);}
        check(w.ammo()==0);d.asynchronous=false;d.blastAmmoCount=true;d.magazineSize=1;VehicleWeaponState blast(d);
        check(blast.trigger(true,matrix_identity_float4x4,{},-10,30).size()==2);blast.update(.25f,30);check(blast.ammo()==0);
    });
    test("FireArms heat is per firing cycle and cooling uses simulation FPS",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=30;d.muzzles.resize(2);d.roundsPerSecond=4;d.heatPerFire=.75f;d.coolingPerSecond=1;d.overheatDelay=.25f;
        VehicleWeaponState w(d);auto pose=matrix_identity_float4x4;check(w.trigger(true,pose,{},-10,8).size()==2&&w.heat()==.75f);
        w.update(.25f,8);check(w.heat()==.625f,"Cooling must use 1/FPS, not dt");check(w.trigger(true,pose,{},-10,8).size()==2&&w.heat()==1.375f);
        w.update(.25f,8);check(w.heat()==1.25f&&w.overheatRemaining()==0);check(w.trigger(true,pose,{},-10,8).empty()&&w.overheatRemaining()==.25f);
        w.update(.125f,8);check(w.heat()==1.25f&&w.overheatRemaining()==.125f);w.update(.125f,8);check(w.heat()==1.125f&&w.overheatRemaining()==0);
    });
    test("Mounted reload rotates partial magazines instead of pooling or discarding rounds",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.magazineSize=3;d.magazines=2;d.roundsPerSecond=4;d.reloadTime=.5f;d.discardPartialMagazine=false;
        VehicleWeaponState w(d);check(w.ammo()==3&&w.totalAmmo()==6&&!w.reload());
        check(w.trigger(true,matrix_identity_float4x4,{},0,30).size()==1&&!w.reload());w.update(.25f,30);
        check(w.ammo()==2&&w.totalAmmo()==5&&w.reload()&&w.reloadSerial()==1);
        check(w.trigger(true,matrix_identity_float4x4,{},0,30).empty());w.update(.25f,30);check(w.ammo()==2);
        w.update(.5f,30);check(w.ammo()==3&&w.totalAmmo()==5&&w.magazineCount()==2&&w.reloadRemaining()==-.25f);
        for(int n=0;n<3;++n){check(w.trigger(true,matrix_identity_float4x4,{},0,30).size()==1);w.update(.25f,30);}
        check(w.ammo()==0&&w.totalAmmo()==2&&w.reload());w.update(.5f,30);
        check(w.ammo()==2&&w.totalAmmo()==2&&w.magazineCount()==1&&!w.reload());
    });
    test("BFV per-round reload uses missing rounds and retains the partially used reserve",[]{
        VehicleWeaponDefinition gun;gun.projectile="shell";gun.magazineSize=6;gun.magazines=2;gun.roundsPerSecond=4;
        gun.reloadTime=.25f;gun.singleBulletReloadTime=.75f;gun.discardPartialMagazine=false;gun.topUpPartialMagazine=true;
        VehicleWeaponState w(gun);
        for(unsigned i=0;i<2;++i){check(w.trigger(true,matrix_identity_float4x4,{},0,30).size()==1);w.update(.25f,30);}
        check(w.ammo()==4&&w.totalAmmo()==10&&w.reload()&&w.reloadRemaining()==1.75f);
        w.update(1.5f,30);check(w.ammo()==4);w.update(.25f,30);
        check(w.ammo()==6&&w.totalAmmo()==10&&w.magazineCount()==2);
        for(unsigned i=0;i<6;++i){check(w.trigger(true,matrix_identity_float4x4,{},0,30).size()==1);w.update(.25f,30);}
        check(w.reload()&&w.reloadRemaining()==3.25f);w.update(3.25f,30);
        check(w.ammo()==4&&w.totalAmmo()==4&&w.magazineCount()==1);
    });
    test("Original mounted default discards the partially used magazine on reload",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.magazineSize=3;d.magazines=2;d.roundsPerSecond=4;d.reloadTime=.5f;
        VehicleWeaponState w(d);w.trigger(true,matrix_identity_float4x4,{},0,30);w.update(.25f,30);
        check(w.totalAmmo()==5&&w.reload());w.update(.5f,30);check(w.ammo()==3&&w.totalAmmo()==3&&w.magazineCount()==1);
    });
    test("Automatic reload starts after the last firing cooldown and ticks next update",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.magazineSize=1;d.magazines=2;d.roundsPerSecond=4;d.reloadTime=.5f;d.autoReload=true;
        VehicleWeaponState w(d);w.trigger(true,matrix_identity_float4x4,{},0,30);w.update(.25f,30);
        check(w.ammo()==0&&w.reloadRemaining()==.5f&&w.reloadSerial()==1);
        w.update(.25f,30);check(w.ammo()==0&&w.reloadRemaining()==.25f);w.update(.25f,30);
        check(w.ammo()==1&&w.totalAmmo()==1&&w.magazineCount()==1);
        w.trigger(true,matrix_identity_float4x4,{},0,30);w.update(.25f,30);
        check(w.ammo()==0&&w.reloadRemaining()==0&&w.reloadSerial()==1,"Exhausted final magazine must not refill");
    });
    test("Unlimited rounds and unlimited magazines have distinct original behavior",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.magazineSize=-1;d.magazines=999;d.roundsPerSecond=4;d.muzzles.resize(2);
        VehicleWeaponState w(d);for(unsigned i=0;i<8;++i){check(w.trigger(true,matrix_identity_float4x4,{},0,30).size()==2);w.update(.25f,30);}
        check(w.ammo()==-1&&w.totalAmmo()==-1&&!w.reload());
        d.magazineSize=2;d.magazines=-1;d.reloadTime=.5f;d.autoReload=true;VehicleWeaponState refill(d);
        refill.trigger(true,matrix_identity_float4x4,{},0,30);refill.update(.25f,30);check(refill.ammo()==0&&refill.totalAmmo()==-1);
        refill.update(.5f,30);check(refill.ammo()==2&&refill.magazineCount()==1);
    });
    test("Empty-only reload gate and finite start-unloaded magazine are preserved",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.magazineSize=2;d.magazines=2;d.roundsPerSecond=4;d.reloadTime=.5f;d.reloadOnlyWhenEmpty=true;
        VehicleWeaponState w(d);w.trigger(true,matrix_identity_float4x4,{},0,30);w.update(.25f,30);check(!w.reload());
        w.trigger(true,matrix_identity_float4x4,{},0,30);w.update(.25f,30);check(w.reload());
        d.startUnloaded=true;d.autoReload=true;VehicleWeaponState unloaded(d);check(unloaded.ammo()==0&&unloaded.totalAmmo()==4&&unloaded.magazineCount()==3);
        unloaded.update(.25f,30);check(unloaded.reloadRemaining()==.5f);unloaded.update(.5f,30);check(unloaded.ammo()==2&&unloaded.magazineCount()==2);
    });
    test("Barrel recoil follows local forward direction and restores its original translation",[]{
        VehicleWeaponDefinition d;d.projectile="shell";d.recoilSpeed=10;d.recoilSize=50;d.roundsPerSecond=.2f;
        VehicleWeaponState w(d);M4 local=placementTransform(V3{3,4,5},V3{90,0,0});V3 rest=local.columns[3].xyz;
        w.trigger(true,local,{},0,30);w.update(.1f,30);auto first=w.recoilTransform(local,rest);
        check(simd::length(first.columns[3].xyz-rest)<.0021f,"Initial sin(3.14) is small but not exactly zero");
        w.update(.1f,30);auto middle=w.recoilTransform(first,rest);check(std::fabs(middle.columns[3].x-rest.x)>1&&std::fabs(middle.columns[3].y-rest.y)<.00001f);
        for(unsigned n=0;n<5;++n)w.update(.1f,30);auto finished=w.recoilTransform(middle,rest);check(simd::all(finished.columns[3].xyz==rest));
        check(simd::all(finished.columns[2]==local.columns[2]),"Recoil must not overwrite the aimed rotation");
    });
    test("Weapon firing acceleration uses the object basis once per cycle with no mass conversion",[]{
        VehicleWeaponDefinition d;d.firingAcceleration=110;M4 world=matrix_identity_float4x4;world.columns[2]={.25f,.5f,.75f,0};
        auto a=originalWeaponFiringAcceleration(d,world);check(a.x==-27.5f&&a.y==-55&&a.z==-82.5f);
        d.firingAcceleration=-1;check(simd::all(originalWeaponFiringAcceleration(d,world)==V3{0,0,0}));
    });
    test("Weapon dispersion matches retail seed-table and PPC arithmetic boundary fixtures",[]{
        // Independent oracle: direct retail table bytes, integer modular
        // multiplication, then explicit float32 rounding/PPC fused samples.
        struct Fixture {uint32_t input;int barrel;uint32_t x,y;};
        for(const auto& f:std::array<Fixture,7>{{{0,-1,0x409e3cc4,0xc0d09775},{0,0,0x401cd72e,0xc0d05cdc},
            {1,-1,0x401cd72e,0xc0d05cdc},{512,0,0x3f8db59c,0x401cd72e},{513,-1,0x3f8db59c,0x401cd72e},
            {1023,1,0x401cd72e,0xc0d05cdc},{0xffffffffu,1,0x401cd72e,0xc0d05cdc}}}){
            auto v=originalWeaponLaunchVelocity(matrix_identity_float4x4,1000,.7f,f.input,f.barrel);
            uint32_t x,y;float vx=v.x,vy=v.y;std::memcpy(&x,&vx,4);std::memcpy(&y,&vy,4);
            check(x==f.x&&y==f.y&&v.z==1000,"Dispersion must preserve input/barrel wrap and strict index1024 boundary");
        }
    });
    test("Weapon spread changes launch velocity in the barrel basis without normalizing it",[]{
        auto basis=matrix_identity_float4x4;basis.columns[0]={0,1,0,0};basis.columns[1]={0,0,1,0};basis.columns[2]={1,0,0,0};
        auto v=originalWeaponLaunchVelocity(basis,1000,.7f,0,-1);
        check(v.x==1000&&v.y==4.944917678833008f&&v.z==-6.51848840713501f);
        check(simd::length(v)>1000,"The original adds transverse speed; it does not normalize direction");
        for(float deviation:{0.f,.01f})check(simd::all(originalWeaponLaunchVelocity(basis,1000,deviation,512,0)==V3{1000,0,0}));
    });
    test("Mounted fire deviation changes at input phase rather than ordinary update",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.minimumDeviation=.5f;d.maximumFireDeviation=.7f;d.fireDeviationIncrease=.3f;d.fireDeviationDecrease=.048f;
        VehicleWeaponState w(d);VehicleWeaponFireContext context;context.inputIndex=1;
        check(w.deviation()==.5f&&w.accumulatedFireDeviation()==0);
        w.trigger(true,matrix_identity_float4x4,{},0,30,&context);
        check(w.deviation()==.5f&&w.accumulatedFireDeviation()==.3f,"A firing cycle must not immediately refresh current deviation");
        w.update(1,30);check(w.deviation()==.5f&&w.accumulatedFireDeviation()==.3f);
        w.updateInputDeviation();check(w.accumulatedFireDeviation()==.3f-.048f&&w.deviation()==.5f+(.3f-.048f));
        for(unsigned n=0;n<4;++n){w.trigger(true,matrix_identity_float4x4,{},0,30,&context);w.update(1,30);}
        check(w.accumulatedFireDeviation()==.7f,"Fire accumulation clamps once per cycle to authored maximum");
        for(unsigned n=0;n<20;++n)w.updateInputDeviation();check(w.accumulatedFireDeviation()==0&&w.deviation()==.5f);
    });
    test("Spread requires explicit original input index before accepting a shot",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.minimumDeviation=.7f;VehicleWeaponState w(d);bool rejected=false;
        try{w.trigger(true,matrix_identity_float4x4,{},0,30);}catch(const std::exception&){rejected=true;}
        check(rejected&&w.ammo()==30&&w.fireRemaining()==0);
        VehicleWeaponFireContext context;context.inputIndex=513;check(w.trigger(true,matrix_identity_float4x4,{},0,30,&context).size()==1);
    });
    test("Camera-directed fire uses camera object pose while muzzle visual stays on weapon",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.velocity=1000;d.addRootSpeed=false;d.fireInCameraDof=true;d.projectilePosition={0,0,2};d.barrelEffect="muzzle";d.muzzles.push_back({V3{0,0,3},{}});
        auto weapon=matrix_identity_float4x4;weapon.columns[3]={1,2,3,1};VehicleWeaponState w(d);VehicleWeaponFireContext context;bool rejected=false;
        try{w.trigger(true,weapon,{},0,30,&context);}catch(const std::exception&){rejected=true;}check(rejected&&w.fireRemaining()==0);
        auto camera=matrix_identity_float4x4;camera.columns[0]={0,0,-1,0};camera.columns[2]={1,0,0,0};camera.columns[3]={20,30,40,1};context.cameraObjectWorld=camera;
        auto shot=w.trigger(true,weapon,{},0,30,&context).at(0);
        check(simd::all(shot.world.columns[3].xyz==V3{25,30,40})&&simd::all(shot.velocity==V3{1000,0,0}));
        check(simd::all(shot.barrelWorld.columns[3].xyz==V3{1,2,6}));
        d.fireInCameraDof=false;VehicleWeaponState ordinary(d);auto old=ordinary.trigger(true,weapon,{},0,30,&context).at(0);
        check(simd::all(old.world.columns[3].xyz==V3{1,2,8})&&simd::all(old.velocity==V3{0,0,1000}));
    });
    test("FireArms launch preserves separate translation arithmetic and gravity compensation",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.velocity=4;d.projectilePosition={-16777216,0,1};
        auto pose=matrix_identity_float4x4;pose.columns[2].x=1;pose.columns[3].x=16777216;
        VehicleWeaponState w(d);auto shot=w.trigger(true,pose,V3{1,2,3},-8,8).at(0);
        check(shot.world.columns[3].x==0,"Spawn transform must add t,z,y,x separately");
        check(shot.velocity.x==5&&shot.velocity.y==4&&shot.velocity.z==7);
        d.addRootSpeed=false;VehicleWeaponState unlinked(d);auto plain=unlinked.trigger(true,pose,V3{1,2,3},-8,8).at(0);
        check(plain.velocity.x==4&&plain.velocity.y==0&&plain.velocity.z==4);
    });
    test("Mounted camera shake dispatch precedes projectiles once per accepted cycle",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=3;d.magazines=1;d.roundsPerSecond=4;d.muzzles.resize(2);d.fireCameraShakeState="FixtureShake";d.fireInCameraDof=true;
        VehicleWeaponState directed(d);VehicleWeaponFireContext context;unsigned calls=0;context.beforeProjectiles=[&](const std::string& state){
            check(state=="FixtureShake"&&directed.fireRemaining()==0&&directed.heat()==0);++calls;
            // The explicit fixture changes the input used by the launch to
            // verify dispatch occurs before constructing the first shot.
            context.cameraObjectWorld=placementTransform(V3{10,20,30},V3{0,0,0});};
        context.cameraObjectWorld=matrix_identity_float4x4;
        check(directed.trigger(false,matrix_identity_float4x4,{},0,30,&context).empty()&&calls==0);
        auto shots=directed.trigger(true,matrix_identity_float4x4,{},0,30,&context);
        check(calls==1&&shots.size()==2&&shots[0].world.columns[3].x==10&&shots[1].world.columns[3].z==30);
        check(directed.trigger(true,matrix_identity_float4x4,{},0,30,&context).empty()&&calls==1);
        directed.update(.25f,30);check(directed.trigger(true,matrix_identity_float4x4,{},0,30,&context).size()==1&&calls==2);
        directed.update(.25f,30);check(directed.trigger(true,matrix_identity_float4x4,{},0,30,&context).empty()&&calls==2);
    });
    test("Authored camera shake requires an explicit player dispatch consumer",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.fireCameraShakeState="FixtureShake";VehicleWeaponState w(d);bool rejected=false;
        try{w.trigger(true,matrix_identity_float4x4,{},0,30);}catch(const std::exception&){rejected=true;}
        check(rejected&&w.ammo()==30&&w.fireRemaining()==0);
        VehicleWeaponFireContext context;context.beforeProjectiles=[](const std::string&){};
        check(w.trigger(true,matrix_identity_float4x4,{},0,30,&context).size()==1);
    });
    test("FireArms muzzle rotation also rotates the combined spawn offset",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.barrelEffect="muzzle";d.velocity=4;d.projectilePosition={0,0,2};d.muzzles.push_back({V3{0,0,3},V3{90,0,0}});d.addRootSpeed=false;
        VehicleWeaponState w(d);auto s=w.trigger(true,matrix_identity_float4x4,{},-10,30).at(0);
        check(std::fabs(s.world.columns[3].x)>4.999f&&std::fabs(s.world.columns[3].z)<.00001f);
        check(std::fabs(s.velocity.x)>3.999f&&std::fabs(s.velocity.z)<.00001f);
        check(s.barrelEffect=="muzzle"&&s.barrelWorld.columns[3].x==0&&s.barrelWorld.columns[3].z==3&&s.barrelWorld.columns[2].z==1,"Muzzle flash retains identity local rotation and excludes projectile offset");
    });
    test("Point projectile uses four quarter steps and queues gravity for next frame",[]{
        VehicleProjectileDefinition d;PositionalPhysics p;p.velocity={4,0,0};
        originalPointProjectileStep(p,d,1,-8);check(p.position.x==4&&p.position.y==0&&p.velocity.y==0&&p.acceleration.y==-8);
        originalPointProjectileStep(p,d,1,-8);check(p.position.x==8&&p.position.y==-5&&p.velocity.y==-8&&p.acceleration.y==-8);
        d.gravityModifier=0;p.acceleration={0,0,0};originalPointProjectileStep(p,d,1,-8);check(p.position.y==-13&&p.acceleration.y==0);
    });
    test("Point projectile branch rejects geometry and unrecovered point drag",[]{
        PositionalPhysics p;VehicleProjectileDefinition d;d.pointPhysics=false;bool rejected=false;
        try{originalPointProjectileStep(p,d,1,-8);}catch(const std::exception&){rejected=true;}check(rejected);
        d.pointPhysics=true;d.drag=.1f;rejected=false;try{originalPointProjectileStep(p,d,1,-8);}catch(const std::exception&){rejected=true;}check(rejected);
    });
    test("Projectile collision notifies before reset and distinguishes water and soldiers",[]{
        VehicleProjectileDefinition d;d.dieAfterCollision=false;d.collisionEffect=true;
        auto hit=originalProjectileCollision(d,true,true,false,false,45);check(hit.notify&&hit.reset&&hit.continueResponse);
        auto soldier=originalProjectileCollision(d,true,true,true,false,25);check(soldier.notify&&soldier.reset&&!soldier.continueResponse);
        auto immune=originalProjectileCollision(d,true,true,true,true,25);check(!immune.notify&&!immune.reset&&!immune.continueResponse);
        d.detonateOnWater=false;auto water=originalProjectileCollision(d,true,false,false,false,1);check(!water.notify&&!water.reset&&!water.continueResponse);
        auto object=originalProjectileCollision(d,true,true,false,false,1);check(object.notify&&object.reset&&object.continueResponse);
        auto inactive=originalProjectileCollision(d,false,false,false,false,45);check(!inactive.notify&&!inactive.reset&&inactive.continueResponse);
    });
    test("Projectile damage uses primary material and original falloff gates",[]{
        DamageMaterials materials;materials.materials[213].damage=10;VehicleProjectileDefinition d;d.material=213;d.minimumDamage=.5f;d.startLoseDamage=10;d.distanceToMinimumDamage=100;
        check(originalProjectileDamage(d,materials,{},V3{10,0,0})==10);
        check(originalProjectileDamage(d,materials,{},V3{55,0,0})==7.5f);
        check(originalProjectileDamage(d,materials,{},V3{100,0,0})==5);
        check(originalProjectileDamage(d,materials,{},V3{101,0,0})==5);
        d.startLoseDamage=0;check(originalProjectileDamage(d,materials,{},V3{101,0,0})==10);
        materials.materials[214].damage=40;check(originalProjectileDamage(d,materials,{},V3{101,0,0},214)==10,"Cached template material overrides contact material");
        d.material=999;check(originalProjectileDamage(d,materials,{},V3{101,0,0},214)==40,"Absent template material falls back to contact material");
    });
    test("Tracer scale uses original width, double clock and strict growth endpoint",[]{
        VehicleProjectileDefinition d;d.tracerScale=50;
        auto born=originalProjectileTracerScale(d,V3{0,0,400},1,1);check(born.scale.x==10&&born.scale.y==10&&born.scale.z==0&&!born.finished);
        auto growing=originalProjectileTracerScale(d,V3{0,0,400},1.0005,1);check(growing.scale.z==4&&!growing.finished);
        auto full=originalProjectileTracerScale(d,V3{0,0,400},1.01,1);check(full.scale.z==8&&full.finished);
        d.tracerScale=0;auto ordinary=originalProjectileTracerScale(d,V3{0,0,400},1.01,1);check(ordinary.scale.x==1&&ordinary.scale.z==1&&!ordinary.finished);
    });
    test("AA proximity primer uses strict double time against float activation snapshot",[]{
        VehicleProjectileDefinition d;d.explodeNearEnemyDistance=10;d.proximityFusePrimer=.1f;
        double deadline=double(2.f)+double(d.proximityFusePrimer);
        check(!originalProjectileProximityRequest(d,{},deadline,2,0,false));
        auto r=originalProjectileProximityRequest(d,V3{1,2,3},std::nextafter(deadline,3.),2,0,false);
        check(r&&r->kind==CollisionCandidateRequest::Kind::Sphere&&r->radius==10&&r->requiredFlags==0x02000000&&simd::all(r->origin==V3{1,2,3}));
        check(!originalProjectileProximityRequest(d,{},3,2,4,false));
        check(!originalProjectileProximityRequest(d,{},3,2,0,true));
        check(bool(originalProjectileProximityRequest(d,{},3,2,2,false)));
        d.explodeNearEnemyDistance=0;check(!originalProjectileProximityRequest(d,{},3,2,0,false));
        d.explodeNearEnemyDistance=10;d.proximityFusePrimer=0;
        check(bool(originalProjectileProximityRequest(d,{},16777217.,float(16777217.),0,false)),"Do not replace the stored float activation time with exact double time");
    });
    test("AA air fuse requires moving armored nonsoldier roots with original mass limits",[]{
        VehicleProjectileDefinition d;d.explodeNearEnemyDistance=10;
        VehicleProjectileProximityTarget t;t.flags=0x02000000;t.hasArmor=t.hasPhysics=true;t.mass=2;t.position={10,0,0};t.velocity={0,0,2.5f};
        auto accepts=[&]{return originalProjectileProximityTarget(d,{},1,0,t);};check(accepts());
        t.flags|=0x80000000;check(accepts(),"No extra active/collision flag predicate belongs to the fuse");
        t.mass=1;check(!accepts());t.mass=100000;check(accepts());t.mass=std::nextafter(100000.f,INFINITY);check(!accepts());t.mass=2;
        t.position.x=std::nextafter(10.f,INFINITY);check(!accepts());t.position.x=10;
        t.velocity.z=std::nextafter(2.5f,0.f);check(!accepts());t.velocity.z=2.5f;
        t.hasArmor=false;check(!accepts());t.hasArmor=true;t.soldier=true;check(!accepts());t.soldier=false;
        t.hasPhysics=false;check(!accepts());t.hasPhysics=true;t.flags=0x200;check(!accepts());
    });
    test("AA underwater fuse keeps the grid sphere result and only narrows mass and height",[]{
        VehicleProjectileDefinition d;d.explodeNearEnemyDistance=10;
        VehicleProjectileProximityTarget t;t.flags=0x02000000;t.hasArmor=t.hasPhysics=true;t.mass=50000;t.position={100,10,100};
        auto accepts=[&]{return originalProjectileProximityTarget(d,{},1,.01f,t);};check(accepts(),"Broad sphere already accounts for target bounds; do not add an XYZ center or speed test");
        t.mass=std::nextafter(50000.f,0.f);check(!accepts());t.mass=50000;
        t.position.y=-10;check(accepts());t.position.y=std::nextafter(-10.f,-INFINITY);check(!accepts());
        t.position.y=0;t.mass=1000000;check(accepts(),"Underwater branch has no air mass ceiling");
    });
    test("Projectile deadline message detonates once and reset message ignores ended gate",[]{
        VehicleProjectileDefinition d;d.onTimeEffect=true;using A=VehicleProjectileMessageAction;
        check(originalProjectileMessage(d,0x16,false)==A::Detonate&&originalProjectileMessage(d,0x16,true)==A::None);
        check(originalProjectileMessage(d,0x18,false)==A::Reset&&originalProjectileMessage(d,0x18,true)==A::Reset);
        check(originalProjectileMessage(d,0x17,false)==A::None);d.onTimeEffect=false;check(originalProjectileMessage(d,0x16,false)==A::Reset);
    });
    test("AA timed end effect uses current position secondary material and raw float radius",[]{
        VehicleProjectileDefinition d;d.endEffect="e_flakbig";d.damageType=4;d.material=228;d.secondaryMaterial=199;d.radius=20.75f;d.force=1;d.yModifier=.75f;
        DamageMaterials materials;materials.materials[228].damage=30;materials.materials[199].damage=60;
        V3 position={1,2,3};auto p=originalUnattachedProjectileEndEffect(d,materials,position);
        check(p.effect=="e_flakbig"&&simd::all(p.position==position)&&simd::all(p.up==V3{0,1,0})&&p.blast&&p.blastMaterial==199);
        check(simd::all(p.blast->position==position)&&p.blast->radius==20.75f&&p.blast->damage==60&&p.blast->force==1&&p.blast->yModifier==.75f);
        d.damageType=1;check(bool(originalUnattachedProjectileEndEffect(d,materials,position).blast));
        d.damageType=2;auto noBlast=originalUnattachedProjectileEndEffect(d,materials,position);check(noBlast.effect=="e_flakbig"&&!noBlast.blast);
    });
}
