// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../src/hand_weapon.hpp"
#include <cmath>
static void handWeaponTests(const std::function<void(const char*,const std::function<void()>&)>& test) {
    using namespace bf;
    test("Hand template keeps exact item names, slash offsets and original boolean constants",[]{
        auto d=HandWeaponDefinition::fromProperties("CustomRifle","mod/objects.con",{{"itemindex","3"},{"selectinhibitlink","2"},{"fireonce","c_True"},{"soldiercameraposition","-.01/-.04/.09"},{"setdevmod","1.2 1.05 .9"},{"setrecoilforceup","CRD_UNIFORM/.2/.4/0"}});
        check(d.name=="CustomRifle"&&d.itemIndex==3&&d.linkedItem==2&&d.fireOnce&&d.poseDeviation[0]==1.2f&&d.cameraPosition.z==.09f);
        check(!HandWeaponDefinition::fromProperties("Plain","",{}).hasRecoil);
    });
    test("Zoom retains authored scope metadata and advances world FOV by display time",[]{
        auto d=HandWeaponDefinition::fromProperties("Scope","",{{"zoomfov",".1"},{"soldierzoomfov",".6"},
            {"usescope","1"},{"setscopeicon","custom.tga"},{"soldiercameraposition",".1/.2/.3"},{"soldierzoomposition","-.1/0/0"}});
        check(d.zoom.scopeIcon=="custom.tga"&&d.zoom.sightIcon=="scout_ring_128x128.tga");
        WeaponZoomView view;view.fieldOfView=1.1f;WeaponZoomState zoom(d.zoom);zoom.bind(&view);
        check(zoom.alternate(0,0,0)&&zoom.zoomed()&&view.scopeVisible);
        check(view.soldierFieldOfViewModifier==.6f&&view.handOffsetTarget.x==-.1f);
        zoom.update(1);check(view.fieldOfView==1.1f);zoom.frame(.1f);check(view.fieldOfView==1.1f-.5f);
        zoom.frame(.2f);check(view.fieldOfView==.1f&&zoom.targetFieldOfView()==.1f);
        zoom.frame(0);check(zoom.targetFieldOfView()==-1);
        zoom.set(false);check(!zoom.zoomed()&&!view.scopeVisible&&view.soldierFieldOfViewModifier==1&&view.handOffsetTarget.z==.3f);
        zoom.frame(.05f);check(view.fieldOfView==.1f+.25f);
        zoom.set(true);check(zoom.savedFieldOfView()==1.1f); // Reverse transition keeps its original destination.
        zoom.set(false,true);check(view.fieldOfView==1.1f&&zoom.targetFieldOfView()==-1);
    });
    test("Scope zoom readiness and remote sentinel preserve original boundaries",[]{
        WeaponZoomParameters p;p.fieldOfView=.1f;p.useScope=true;p.unZoomBetweenFireTime=3;
        WeaponZoomView view;WeaponZoomState zoom(p);zoom.bind(&view);
        check(!zoom.alternate(.001f,0,0)&&!zoom.alternate(0,.001f,0)&&!zoom.alternate(0,0,.001f));
        check(zoom.alternate(0,0,0));check(zoom.alternate(1,1,1)&&!zoom.zoomed()); // Unzoom is not readiness-gated.
        view.localSoldier=false;zoom.set(true);check(zoom.savedFieldOfView()==10000&&!zoom.zoomed()&&!view.scopeVisible);
        zoom.set(false);check(zoom.savedFieldOfView()==-1);
    });
    test("Sniper unzooms on fire-once release and reload without inventing an automatic rezoom timer",[]{
        auto h=HandWeaponDefinition::fromProperties("Sniper","",{{"zoomfov",".1"},{"usescope","1"},{"unzoombetweenfiretime","3"},{"fireonce","1"},{"altfireonce","1"}});
        VehicleWeaponDefinition f;f.projectile="bullet";f.roundsPerSecond=.7f;
        HandWeaponState item(h,f);WeaponZoomView view;item.bindZoom(&view);item.enable(0);item.update(.1f);item.update(.1f);
        check(item.alternateFire(true,true,nullptr)&&view.scopeVisible);
        check(item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr).size()==1);
        item.update(.1f);check(view.scopeVisible);item.update(.1f);check(!view.scopeVisible);
        item.update(10);check(!view.scopeVisible&&item.zoom().countdown()==-1);
        check(item.alternateFire(true,true,nullptr)&&view.scopeVisible);check(item.reload()&&!view.scopeVisible);
        item.disable(2);check(view.fieldOfView==1); // Disable completes any pending restore.
    });
    test("Unscoped aiming modifies hands only with a positive soldier FOV setting",[]{
        auto h=HandWeaponDefinition::fromProperties("Gun","",{{"zoomfov",".5"},{"soldierzoomfov",".6"},{"soldierzoomposition","1/2/3"}});
        HandWeaponState item(h,{});WeaponZoomView view;item.bindZoom(&view);item.enable(0);
        check(item.alternateFire(true,true,nullptr));check(!view.scopeVisible&&view.handOffsetTarget.y==2&&view.soldierFieldOfViewModifier==.6f);
        item.disable(1);check(view.fieldOfView==1&&view.soldierFieldOfViewModifier==1);
        WeaponZoomParameters binocular;binocular.fieldOfView=.2f;binocular.useScope=true;
        WeaponZoomState scope(binocular);view.handOffsetTarget={4,5,6};scope.bind(&view);scope.set(true);
        check(view.scopeVisible&&view.handOffsetTarget.y==5&&view.soldierFieldOfViewModifier==1);
    });
    test("Projectile-less hand actions play once per accepted message without fabricated ammunition or cooldown",[]{
        HandWeaponDefinition h;h.fireOnce=true;VehicleWeaponDefinition f;f.magazineSize=-1;f.magazines=-1;
        HandWeaponState item(h,f);item.enable(0);item.update(.1f);item.update(.1f);
        check(item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr).empty());
        check(item.firearms().fireSerial()==1&&item.firearms().fireRemaining()==0&&item.firearms().ammo()==-1);
        item.update(.1f);item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);
        check(item.firearms().fireSerial()==1);
        item.update(.1f);item.update(.1f);item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);
        check(item.firearms().fireSerial()==2&&item.firearms().heat()==0);
    });
    test("Detonator primary readiness ignores the alternate latch but retains its own fire-once latch",[]{
        HandWeaponDefinition h;h.fireOnce=h.altFireOnce=true;
        VehicleWeaponDefinition f;f.magazineSize=f.magazines=-1;
        HandWeaponState item(h,f);item.enable(0);item.update(.1f);item.update(.1f);
        item.alternateFire(true,true,nullptr);item.update(.1f);
        check(!item.ready()&&item.primaryReady());
        item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);item.update(.1f);
        check(!item.primaryReady()&&item.firearms().fireSerial()==1);
        item.update(.1f);check(item.primaryReady());
    });
    test("Spotting fire uses the live player callback instead of producing a normal bullet or timer",[]{
        HandWeaponDefinition h;h.fireOnce=true;VehicleWeaponDefinition f;f.magazineType=2;f.magazineSize=-1;f.magazines=1;f.projectile="spot";
        HandWeaponState item(h,f);item.enable(0);item.update(.1f);item.update(.1f);unsigned requests=0;
        VehicleWeaponFireContext context;context.localHumanPlayer=true;context.scoutPlayer=3;
        context.placeScoutCamera=[&](int id){check(id==3);++requests;};
        auto shots=item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context);
        check(shots.empty()&&requests==1&&item.firearms().fireRemaining()==0&&item.firearms().ammo()==-1);
        item.update(.1f);item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context);check(requests==1);
        item.update(.1f);item.update(.1f);item.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);check(requests==1);
    });
    test("Hand deviation uses pose-scaled increments twice and inverse-scaled decay",[]{
        auto d=HandWeaponDefinition::fromProperties("Gun","",{{"setdevmod","1.2 1.05 .9"},{"setspeeddev",".8 .2 .2 .1"}});
        VehicleWeaponDefinition f;f.minimumDeviation=.4f;HandWeaponState w(d,f);w.enable(0);
        w.updateDeviation({1,0,0,0,0,false});
        float expected=std::fma(std::fma(.2f,1.2f,0.f),1.2f,-(.1f*(1.f/1.2f)))+.4f;
        check(w.firearms().deviation()==expected);
        for(unsigned i=0;i<30;++i)w.updateDeviation({1,1,0,0,0,false});
        check(w.firearms().deviation()==.8f*1.2f+.4f);
        for(unsigned i=0;i<30;++i)w.updateDeviation({});
        check(w.firearms().deviation()==.4f);
    });
    test("Hand turn deviation uses absolute mouse values and misc only explicit jump input",[]{
        auto d=HandWeaponDefinition::fromProperties("Gun","",{{"setturndev","3 .2 .3 .1"},{"setmiscdev","2 .5 .1"}});
        VehicleWeaponDefinition f;HandWeaponState positive(d,f),negative(d,f);
        positive.updateDeviation({0,0,1,2,0,true});negative.updateDeviation({0,0,-1,-2,0,true});
        check(positive.firearms().deviation()==negative.firearms().deviation());
        HandWeaponState grounded(d,f);grounded.updateDeviation({0,0,1,2,0,false});
        check(std::fabs(positive.firearms().deviation()-grounded.firearms().deviation()-.4f)<1e-6f);
    });
    test("Semi automatic latch follows input-message clock and preserves exact-period animation readiness",[]{
        auto d=HandWeaponDefinition::fromProperties("Pistol","",{{"fireonce","1"},{"altfireonce","1"}});
        VehicleWeaponDefinition f;f.projectile="bullet";f.roundsPerSecond=6;
        HandWeaponState w(d,f);w.enable(0);w.update(1.f/30);w.update(1.f/30);
        check(w.ready());auto fire=[&](bool held){return w.fire(held,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);};
        check(fire(true).size()==1&&w.animationReady());w.update(1.f/30);check(!w.animationReady());
        for(unsigned i=0;i<60;++i){check(fire(true).empty());w.update(1.f/30);}
        check(w.firearms().ammo()==29);fire(false);w.update(1.f/30);check(fire(true).size()==1);
    });
    test("Continuous weapon animation remains ready between rounds while generic item readiness does not",[]{
        HandWeaponDefinition d;VehicleWeaponDefinition f;f.projectile="bullet";HandWeaponState w(d,f);w.enable(0);
        check(w.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr).size()==1);
        w.update(1.f/30);check(w.animationReady()&&!w.ready());check(!w.canChange(0));
        w.update(1);check(w.canChange(0)&&!w.canChange(1));
    });
    test("Resource magazines consume rate per message and recharge truncated reload field per update",[]{
        HandWeaponDefinition d;VehicleWeaponDefinition f;f.magazineType=1;f.magazineSize=1800;f.magazines=1;f.reloadTime=1.5f;f.roundsPerSecond=10;
        HandWeaponState w(d,f);w.enable(0);check(w.consumeResource()&&w.firearms().ammo()==1790);
        w.update(1.f/30);check(w.firearms().ammo()==1791);
        w.disable(1);w.update(10);check(w.firearms().ammo()==1791);w.enable(1.1);check(w.firearms().ammo()==1795);
        w.disable(1.1);w.enable(2);check(w.firearms().ammo()==1800);
    });
    test("Recoil samples retail descending tables and resets on the next firing event",[]{
        HandWeaponDefinition d;d.hasRecoil=true;d.returnRecoil=true;d.recoilUp.first=.5f;d.recoilSide.first=.25f;
        HandWeaponRecoil r;r.begin(d,17);check(r.remaining==20);auto first=r.sample(1.2f);
        check(first[0]==(.25f*-.2f)*1.2f&&first[1]==(.5f*-.2f)*1.2f);
        for(unsigned i=0;i<19;++i)r.sample(1);check(r.remaining==0&&r.sample(1)==std::array<float,2>{0,0});
        d.returnRecoil=false;r.begin(d,17);check(r.remaining==8&&r.sample(1)[0]==-.05f);
    });
    test("Complete return and climb recoil sequences match the installed game",[]{
        auto sequence=[](bool returns){
            HandWeaponRecoil recoil;
            HandWeaponDefinition d;d.hasRecoil=true;d.returnRecoil=returns;d.recoilUp.first=1;
            recoil.begin(d,17);
            check(recoil.remaining==(returns?20u:8u));
            uint64_t hash=14695981039346656037ull;
            while(recoil.remaining){
                const float value=recoil.sample(1)[1];
                uint32_t bits;std::memcpy(&bits,&value,sizeof(bits));
                hash=(hash^bits)*1099511628211ull;
            }
            return hash;
        };
        check(sequence(true)==0x9eb9bc33a1a2d1e2ull,"Returning recoil sequence changed");
        check(sequence(false)==0xbc704fcbb83a5a92ull,"Climbing recoil sequence changed");
    });
    test("Medpack checks template identity and sphere distance, heals first eligible other before self",[]{
        ArmorParameters p;p.hitpoints=10;p.maxHitpoints=30;ArmorState selfArmor(p),first(p),second(p),different(p);
        SoldierHealingTarget self{1,7,{0,0,0},&selfArmor,[&](float n){selfArmor.setHitpoints(selfArmor.hitpoints-n);}};
        SoldierHealingTarget a{2,7,{10,0,0},&first,[&](float n){first.setHitpoints(first.hitpoints-n);}};
        SoldierHealingTarget b{3,7,{0,0,0},&second,[&](float n){second.setHitpoints(second.hitpoints-n);}};
        SoldierHealingTarget wrong{4,8,{0,0,0},&different,[&](float n){different.setHitpoints(different.hitpoints-n);}};
        float fraction=-1;check(originalUseMedPack({10,.25f,.15f},self,{wrong,a,b},&fraction));
        check(first.hitpoints==10.25f&&second.hitpoints==10&&selfArmor.hitpoints==10&&different.hitpoints==10&&fraction==10.25f/30);
        a.position.x=10.01f;check(originalUseMedPack({10,.25f,.15f},self,{a}));check(selfArmor.hitpoints==10.15f);
        selfArmor.setHitpoints(30);check(!originalUseMedPack({10,.25f,.15f},self,{}));
    });
    test("Clip eject requests follow last-round firing expiry and preserve the full new timer",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=1;d.magazines=2;d.roundsPerSecond=4;d.ejectClipTime=.6f;d.reloadTime=1;
        VehicleWeaponState w(d);VehicleWeaponFireContext context;context.localHumanPlayer=true;unsigned requests=0;
        auto dispatch=[&]{++requests;check(w.ejectClip());};
        check(w.trigger(true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context).size()==1);
        w.update(.125f,30,dispatch);check(w.ammo()==1&&requests==0);
        w.update(.125f,30,dispatch);check(w.ammo()==0&&requests==1&&w.ejectRemaining()==.6f);
        check(!w.reload(true));w.update(.3f,30,dispatch);check(w.ejectRemaining()==.3f&&!w.reload(true));
        w.update(.3f,30,dispatch);check(w.ejectRemaining()==0&&requests==1&&w.reload(true));
        w.update(1,30,dispatch);check(w.ammo()==1&&w.magazineCount()==1);
        check(w.trigger(true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context).size()==1);
        w.update(.25f,30,dispatch);check(requests==2); // Reload re-arms the one-ejection latch.
    });
    test("Clip eject preserves parent message refusal and excludes absent remote or AI player origin",[]{
        VehicleWeaponDefinition d;d.projectile="bullet";d.magazineSize=1;d.magazines=2;d.roundsPerSecond=4;d.ejectClipTime=.6f;
        VehicleWeaponState local(d),noPlayer(d);VehicleWeaponFireContext context;context.localHumanPlayer=true;
        local.trigger(true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context);
        noPlayer.trigger(true,matrix_identity_float4x4,{0,0,0},-14.73f,30);
        unsigned requests=0;local.update(.25f,30,[&]{++requests;});check(requests==1&&local.ejectRemaining()==0);
        local.update(.25f,30,[&]{++requests;check(local.ejectClip());});check(requests==2&&local.ejectRemaining()==.6f);
        noPlayer.update(.25f,30,[&]{throw std::runtime_error("Nonlocal eject request");});check(noPlayer.ammo()==0&&noPlayer.ejectRemaining()==0);
    });
    test("Hand disable preserves eject countdown and eject blocks item animation readiness",[]{
        HandWeaponDefinition d;VehicleWeaponDefinition f;f.projectile="bullet";f.ejectClipTime=.6f;
        HandWeaponState w(d,f);w.enable(0);check(w.firearms().ejectClip());check(!w.ready()&&!w.animationReady());
        w.disable(0);w.update(1);check(w.firearms().ejectRemaining()==.6f);
        w.enable(1);w.update(.6f);check(w.firearms().ejectRemaining()==0&&w.ready()&&w.animationReady());
    });
    test("Grenade launch delay stays dormant until primary fire and samples current launch inputs",[]{
        HandWeaponDefinition h;h.fireOnce=true;
        VehicleWeaponDefinition f;f.projectile="grenade";f.fireDelay=1;f.hideDuringFireTime=.4f;f.velocityDependentOnHeat=true;f.heatPerFire=.03f;
        f.velocity=25;f.roundsPerSecond=1;f.magazineSize=3;f.magazines=1;f.addRootSpeed=false;f.fireInCameraDof=true;
        HandWeaponState w(h,f);w.enable(0);w.update(.25f);w.update(.25f);
        check(w.ready()&&w.firearms().fireDelayRemaining()==1);
        VehicleWeaponFireContext context;context.cameraObjectWorld=matrix_identity_float4x4;context.localHumanPlayer=true;
        check(w.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,&context).empty());
        check(w.firearms().delayedFirePending()&&w.firearms().heat()==1&&!w.ready()&&w.animationReady());
        auto moved=matrix_identity_float4x4;moved.columns[3].x=19;context.cameraObjectWorld=moved;context.inputIndex=123;
        unsigned calls=0;std::vector<VehicleWeaponShot> shots;VehicleWeaponUpdateCallbacks callbacks;
        callbacks.fire=[&](bool released){check(!released);++calls;shots=w.firearms().fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,&context);};
        for(unsigned i=0;i<3;++i){w.update(.25f,30,{},&callbacks);check(calls==0&&!w.animationReady());}
        w.update(.25f,30,{},&callbacks);
        check(calls==1&&shots.size()==1&&shots[0].world.columns[3].x==19&&shots[0].velocity.z==25);
        check(!w.firearms().delayedFirePending()&&w.firearms().fireDelayRemaining()==1&&w.firearms().fireRemaining()==1);
        check(w.firearms().hideRemaining()==.4f-.25f&&w.firearms().ammo()==3&&w.firearms().heat()==0);
    });
    test("Alternate grenade strength accumulates per update and release starts the full delay",[]{
        HandWeaponDefinition h;VehicleWeaponDefinition f;f.projectile="grenade";f.fireDelay=1;f.velocityDependentOnHeat=true;f.heatPerFire=.03f;
        f.velocity=25;f.roundsPerSecond=1;f.magazineSize=3;f.magazines=1;f.addRootSpeed=false;
        HandWeaponState w(h,f);w.enable(0);VehicleWeaponFireContext context;context.localHumanPlayer=true;
        check(w.alternateFire(true,true,&context));w.update(.001f);check(w.firearms().heat()==.03f&&!w.firearms().delayedFirePending());
        check(w.alternateFire(true,true,&context));w.update(.7f);check(w.firearms().heat()==.03f+.03f);
        std::vector<bool> events;std::vector<VehicleWeaponShot> shots;VehicleWeaponUpdateCallbacks callbacks;
        callbacks.fire=[&](bool released){events.push_back(released);auto fired=w.firearms().fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,&context);shots.insert(shots.end(),fired.begin(),fired.end());};
        w.update(.2f,30,{},&callbacks);
        check(events==std::vector<bool>{true}&&shots.empty()&&w.firearms().fireDelayRemaining()==1&&w.firearms().delayedFirePending());
        check(w.alternateAnimationReady());w.update(.5f,30,{},&callbacks);check(shots.empty());w.update(.5f,30,{},&callbacks);
        check(events==std::vector<bool>({true,false})&&shots.size()==1&&shots[0].velocity.z==(25.f*(.03f+.03f)));
        check(w.firearms().heat()==0&&w.alternateAnimationReady());
    });
    test("Grenade release uses strict one-hundredth strength threshold and clamps charge at one",[]{
        HandWeaponDefinition h;VehicleWeaponDefinition f;f.projectile="grenade";f.velocityDependentOnHeat=true;f.fireDelay=1;f.heatPerFire=.01f;
        HandWeaponState w(h,f);w.enable(0);w.alternateFire(true,true,nullptr);w.update(.1f);
        unsigned releases=0;VehicleWeaponUpdateCallbacks callbacks;callbacks.fire=[&](bool released){check(released);++releases;w.firearms().fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);};
        w.update(.1f,30,{},&callbacks);check(releases==0&&w.firearms().heat()==.01f);
        for(unsigned i=0;i<120;++i){w.alternateFire(true,true,nullptr);w.update(.1f,30,{},&callbacks);}
        check(w.firearms().heat()==1&&releases==0);w.update(.1f,30,{},&callbacks);check(releases==1&&w.firearms().delayedFirePending());
    });
    test("Grenade re-enable cancels pending throw and restores full dormant delay",[]{
        HandWeaponDefinition h;VehicleWeaponDefinition f;f.projectile="grenade";f.fireDelay=1;f.velocityDependentOnHeat=true;f.hideDuringFireTime=.4f;
        HandWeaponState w(h,f);w.enable(0);w.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);w.update(.25f);
        check(w.firearms().fireDelayRemaining()==.75f);w.disable(1);w.update(4);
        check(w.firearms().fireDelayRemaining()==.75f);w.enable(5);
        check(!w.firearms().delayedFirePending()&&w.firearms().fireDelayRemaining()==1&&w.firearms().heat()==0&&w.firearms().hideRemaining()==0);
    });
    test("Final delayed grenade consumes its round at hide expiry then requests original best-item selection",[]{
        HandWeaponDefinition h;VehicleWeaponDefinition f;f.projectile="grenade";f.fireDelay=.5f;f.hideDuringFireTime=.25f;f.velocityDependentOnHeat=true;
        f.roundsPerSecond=1;f.magazineSize=1;f.magazines=1;
        HandWeaponState w(h,f);w.enable(0);w.fire(true,true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);
        unsigned launches=0,selections=0;VehicleWeaponUpdateCallbacks callbacks;
        callbacks.fire=[&](bool released){check(!released);launches+=w.firearms().fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr).size();};
        callbacks.selectBestLoadedWeapon=[&]{check(w.firearms().ammo()==0&&w.firearms().fireRemaining()==0);++selections;};
        w.update(.125f,30,{},&callbacks);w.update(.125f,30,{},&callbacks);w.update(.125f,30,{},&callbacks);w.update(.125f,30,{},&callbacks);
        check(launches==1&&selections==0&&w.firearms().ammo()==1&&w.firearms().hideRemaining()==.125f);
        w.update(.125f,30,{},&callbacks);check(selections==1&&w.firearms().ammo()==0);
        w.update(2,30,{},&callbacks);check(selections==1&&launches==1);
    });
    test("A final delayed round without a soldier parent consumes ammo without item selection",[]{
        VehicleWeaponDefinition f;f.projectile="delayed";f.fireDelay=.5f;f.hideDuringFireTime=.25f;
        f.roundsPerSecond=1;f.magazineSize=1;f.magazines=1;
        VehicleWeaponState weapon(f);VehicleWeaponUpdateCallbacks callbacks;unsigned launches=0;
        callbacks.fire=[&](bool){launches+=weapon.fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr).size();};
        weapon.trigger(true,matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);
        for(unsigned i=0;i<5;++i)weapon.update(.125f,30,{},&callbacks);
        check(launches==1&&weapon.ammo()==0&&weapon.fireRemaining()==0&&weapon.hideRemaining()==0);
        weapon.update(2,30,{},&callbacks);check(launches==1&&weapon.ammo()==0);
    });
    test("Heat-dependent launch scales only forward velocity before unscaled spread and root addition",[]{
        M4 basis=matrix_identity_float4x4;basis.columns[2]={.7f,.2f,.5f,0};
        auto full=originalWeaponLaunchVelocity(basis,25,0,17,-1);
        auto strength=originalWeaponLaunchVelocity(basis,25,0,17,-1,.3f);
        for(unsigned a=0;a<3;++a)check(strength[a]==(basis.columns[2][a]*25.f)*.3f);
        auto spread=originalWeaponLaunchVelocity(matrix_identity_float4x4,25,4,17,-1);
        auto partial=originalWeaponLaunchVelocity(matrix_identity_float4x4,25,4,17,-1,.3f);
        check(spread.x==partial.x&&spread.y==partial.y&&partial.z==25.f*.3f&&full.z==12.5f);
    });
    test("Unforwarded alternate messages neither charge nor postpone release",[]{
        HandWeaponDefinition h;VehicleWeaponDefinition f;f.projectile="grenade";f.fireDelay=1;f.velocityDependentOnHeat=true;f.heatPerFire=.2f;
        HandWeaponState w(h,f);w.enable(0);
        check(!w.alternateFire(true,false,nullptr));w.update(.1f);check(w.firearms().heat()==0);
        check(w.alternateFire(true,true,nullptr));w.update(.1f);check(w.firearms().heat()==.2f);
        check(!w.alternateFire(true,false,nullptr));unsigned releases=0;VehicleWeaponUpdateCallbacks callbacks;
        callbacks.fire=[&](bool released){check(released);++releases;w.firearms().fireFromUpdate(matrix_identity_float4x4,{0,0,0},-14.73f,30,nullptr);};
        w.update(.1f,30,{},&callbacks);check(releases==1);
    });
}
