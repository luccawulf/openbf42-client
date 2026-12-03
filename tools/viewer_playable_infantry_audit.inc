// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/soldier_skeleton_collision.hpp"
// Exercise the AppKit input target without capturing the real cursor.
static void auditPlayableInfantry(Renderer* r,NSString* prefix) {
    auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,960,540) device:r->device];
    view.paused=YES;view.renderer=r;r->focused=true;
    auto frame=[&]{
        r->previous=std::chrono::steady_clock::now()-std::chrono::microseconds(33334);
        [r updateMovement];
        bf::demand(r->previewProblem.empty(),r->previewProblem.c_str());
        if(!r->encounterPaused)r->infantryEncounter->finishDisplayFrame(1.f/30);
    };
    auto capture=[&](NSString* suffix){[r snapshot:[prefix stringByAppendingString:suffix] width:1280 height:720];};
    auto press=[&](unsigned short code,NSString* c,bool down){
        NSEvent* event=[NSEvent keyEventWithType:down?NSEventTypeKeyDown:NSEventTypeKeyUp location:NSZeroPoint
            modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:c charactersIgnoringModifiers:c isARepeat:NO keyCode:code];
        if(down)[view keyDown:event];else [view keyUp:event];
    };
    auto click=[&](bool down){
        auto cg=CGEventCreateMouseEvent(nullptr,down?kCGEventLeftMouseDown:kCGEventLeftMouseUp,CGPointZero,kCGMouseButtonLeft);
        bf::demand(cg,"Cannot make encounter mouse event");
        auto event=[NSEvent eventWithCGEvent:cg];CFRelease(cg);
        if(down)[view mouseDown:event];else [view mouseUp:event];
    };
    [view playInfantry:nil];
    bf::demand(r->infantryEncounter&&r->infantryEncounter->humanControlled()&&r->encounterPaused,"Play menu failed to stage Marine");
    for(int n=0;n<5;++n)frame();
    bf::demand(!r->infantryEncounter->frames(),"Opponent advanced before player was ready");
    capture(@"-ready.png");
    // Mouse association is platform-owned. Test the same down, drag and key
    // handlers used by the window after the platform has captured the cursor.
    r->mouseCaptured=true;click(true);
    bf::demand(!r->encounterPaused&&r->primaryMouseHeld,"First click did not start the playable encounter");
    for(int n=0;n<18;++n)frame();
    capture(@"-firing.png");
    bf::demand(r->firstPersonParticleMeshes>0,"Local BAR did not submit its first-person muzzle mesh");
    {
        // Move the real parent between normal updates. Rendering must resolve
        // its composite flash at the new pose without advancing gameplay.
        auto* actor=r->infantryEncounter->actor(0).soldier();
        const auto before=r->particles->meshes();
        auto flash=std::find_if(before.begin(),before.end(),[](const auto& m){return m.firstPersonFov>0;});
        bf::demand(flash!=before.end(),"Live muzzle fixture has no attached first-person mesh");
        const auto origin=actor->state().object.worldPosition();
        const auto frames=r->infantryEncounter->frames(),visualFrames=actor->visualFrames();
        auto& root=const_cast<bf::ObjectNode&>(actor->state().object);
        root.setPhysicsPosition(origin+bf::V3{4,0,0});
        capture(@"-firing-parent-moved.png");
        const auto after=r->particles->meshes();
        auto moved=std::find_if(after.begin(),after.end(),[](const auto& m){return m.firstPersonFov>0;});
        bf::demand(moved!=after.end()&&simd_distance(moved->world.columns[3].xyz-flash->world.columns[3].xyz,bf::V3{4,0,0})<.0001f,
            "Rendered muzzle retained a previous parent pose");
        bf::demand(r->infantryEncounter->frames()==frames&&actor->visualFrames()==visualFrames,"Muzzle pose refresh advanced gameplay or animation");
        root.setPhysicsPosition(origin);
        std::cout<<"PASS native muzzle composite parent follows between updates; gameplay/animation clocks unchanged\n";
    }
    std::cout<<"First-person effect meshes "<<r->firstPersonParticleMeshes<<" airfield weapon HUD "
        <<[r healthHudWithForward:bf::V3{0,0,1}].soldierAmmo.currentAmmo<<'\n';
    bf::demand(r->encounterDrawnHands>0&&r->encounterDrawnBodies==1,"Playable camera lacks the local hands or enemy body");
    auto& game=*r->infantryEncounter;
    bf::demand(game.shots(0)>0&&game.shots(1)>0,"Actual mouse trigger and opposing bot did not both fire");
    click(false);press(15,@"r",true);
    bf::demand(r->pendingReload,"R did not request the player's reload");frame();
    bf::demand(!r->pendingReload,"Reload edge was not consumed");
    for(int n=0;n<180&&!game.actor(0).soldier()->dead();++n)frame();
    std::cout<<"Player encounter shots "<<game.shots(0)<<"/"<<game.shots(1)<<" health "
        <<game.actor(0).soldier()->obstacleArmor()->hitpoints<<"/"<<game.actor(1).soldier()->obstacleArmor()->hitpoints<<"\n";
    r->mouseCaptured=false;press(36,@"\r",true);
    bf::demand(r->encounterPaused&&r->infantryEncounter->frames()==0&&r->infantryEncounter->shots(0)==0,"Return did not start a fresh round");
    r->mouseCaptured=true;click(true);click(false);
    const auto* marine=r->infantryEncounter->actor(0).soldier();
    const auto start=marine->state().object.worldPosition();
    press(2,@"d",true);
    auto cg=CGEventCreateMouseEvent(nullptr,kCGEventMouseMoved,CGPointZero,kCGMouseButtonLeft);
    bf::demand(cg,"Cannot make encounter look event");
    CGEventSetIntegerValueField(cg,kCGMouseEventDeltaX,10);
    auto look=[NSEvent eventWithCGEvent:cg];CFRelease(cg);[view mouseMoved:look];
    bf::demand(r->pendingControls.mouseX!=0,"Captured mouse movement did not reach soldier input");
    for(int n=0;n<8;++n)frame();
    press(2,@"d",false);
    bf::demand(r->pendingControls.mouseX==0&&simd_distance(start,marine->state().object.worldPosition())>.05f,
        "Player strafe or mouse sampling failed");
    bf::demand(r->infantryEncounter->shots(0)==0,"Marine fired without player input");
    capture(@"-moving.png");
    r->mouseCaptured=false;press(53,@"",true);
    bf::demand(!r->infantryEncounter&&r->spawnMenu.visible,"Esc did not return to human deployment");
    std::cout<<"PASS playable encounter input, replay and deployment\n";
}
static void auditWakeObjective(Renderer* r,NSString* prefix){
    auto view=[[TerrainView alloc] initWithFrame:NSMakeRect(0,0,960,540) device:r->device];
    view.paused=YES;view.renderer=r;r->focused=true;
    auto window=[[NSWindow alloc] initWithContentRect:view.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.contentView=view;
    [view bindDeploymentControls];[r startDeployment];
    [view playObjective:nil];
    bf::demand(r->infantryEncounter!=nullptr,"Flag objective fixture failed to start");
    auto& encounter=*r->infantryEncounter;
    const auto* game=encounter.objectiveGame();
    bf::demand(r->objectiveMapProfile&&game&&encounter.humanControlled()&&r->encounterPaused,"Failed to stage flag objective");
    auto capture=[&](NSString* suffix){[r snapshot:[prefix stringByAppendingString:suffix] width:1280 height:720];};
    auto press=[&](unsigned short code,NSString* key){
        auto event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
            context:nil characters:key charactersIgnoringModifiers:key isARepeat:NO keyCode:code];
        [view keyDown:event];
    };
    [r updateMovement];capture(@"-defend.png");
    const auto index=encounter.objectiveIndex();
    auto checkTeam=[&](int team){
        const auto profile=r->objectiveMapProfile->withConquest(*game);
        bf::demand(r->conquestFlags.at(index).team==team&&!r->conquestFlags.at(index).parts.empty()&&
            profile.controlPoints.at(index).team==team,"Map and rendered flag disagree with control point");
    };
    checkTeam(2);
    press(46,@"m");bf::demand(r->objectiveMap.fullscreen,"Cannot open objective map");
    r->mouseCaptured=true;r->encounterPaused=false;
    auto local=encounter.actor(0).soldier();
    const float mouseScale=bf::soldierMouseAxis(1,1.f/30,r->mouseSettings.sensitivity,false);
    auto walk=[&](bf::V3 target,bool enabled){
        const auto camera=r->infantryEncounter->actor(0).soldier()->cameraWorld();
        auto delta=target-camera.columns[3].xyz;delta.y=0;
        if(enabled&&simd_length(delta)>1){
            r->keys.insert(13);
            r->pendingControls.mouseX+=std::atan2(simd_dot(delta,camera.columns[0].xyz),
                simd_dot(delta,camera.columns[2].xyz))*(180.f/3.14159265f)/(3*mouseScale);
        }else r->keys.erase(13);
    };
    int lastTeam=2;
    for(int tick=0;tick<1200&&lastTeam!=1;++tick){
        // Move the defender off the flag with the ordinary control and camera path.
        walk(bf::V3{1204,0,778},tick<300);
        [r stepInfantryEncounter];
        const auto pose=local->cameraWorld();
        r->objectiveMap.update(r->spawnMap,1.f/30,pose.columns[3].xyz,pose.columns[2].xyz,!local->dead(),false,r->staticMinimap);
        [r updateConquestFlags:1.f/30];
        const auto team=game->points().at(index).team;
        if(team!=lastTeam){checkTeam(team);capture(team?@"-captured.png":@"-neutral.png");lastTeam=team;}
        encounter.finishDisplayFrame(1.f/30);
    }
    bf::demand(lastTeam==1,"Bot failed to capture in the Metal client");
    r->mouseCaptured=false;press(36,@"\r");
    bf::demand(r->infantryEncounter->objectiveGame()&&r->infantryEncounter->frames()==0&&r->encounterPaused,"Return failed to reset the same objective");
    // Defend on a fresh run. Only this test driver aims the Marine's BAR.
    r->mouseCaptured=true;r->encounterPaused=false;
    auto& defense=*r->infantryEncounter;
    for(int tick=0;tick<320&&defense.actor(0).player.alive&&defense.actor(1).player.alive;++tick){
        if(tick<112)walk(bf::V3{1143,0,752},true);
        else {
            r->keys.erase(13);
            const auto* enemy=defense.actor(1).soldier();
            const auto& bones=enemy->projectileGeometry()->skeleton();
            const auto head=bones.find("Bip01 Head");bf::demand(head>=0,"Missing head joint");
            const auto target=bf::originalTransformPoint(enemy->state().object.worldTransform(),bones.world.at(head).columns[3].xyz);
            const auto camera=defense.actor(0).soldier()->cameraWorld();
            const auto delta=target-camera.columns[3].xyz;const float z=simd_dot(delta,camera.columns[2].xyz);
            r->pendingControls.mouseX+=std::atan2(simd_dot(delta,camera.columns[0].xyz),z)*(180.f/3.14159265f)/(3*mouseScale);
            r->pendingControls.mouseY-=std::atan2(simd_dot(delta,camera.columns[1].xyz),z)*(180.f/3.14159265f)/(2.5f*mouseScale)*(r->mouseSettings.invert?-1:1);
            r->primaryMouseHeld=tick>=122;
        }
        [r stepInfantryEncounter];
        if(tick==121)capture(@"-intercept.png");
        defense.finishDisplayFrame(1.f/30);
    }
    std::cout<<"Defender/enemy shots "<<defense.shots(0)<<"/"<<defense.shots(1)<<" alive "
        <<defense.actor(0).player.alive<<"/"<<defense.actor(1).player.alive<<'\n';
    bf::demand(defense.actor(0).player.alive&&!defense.actor(1).player.alive&&defense.shots(0)>0&&
        defense.objectiveGame()->points().at(defense.objectiveIndex()).team==2,"Marine failed to defend flag using BAR");
    r->mouseCaptured=false;
    press(53,@"");bf::demand(!r->infantryEncounter&&r->spawnMenu.visible&&!r->objectiveMapProfile,"Esc failed to restore deployment");
    std::cout<<"PASS Wake flag objective, minimap, live flag teams, restart and deployment\n";
}
