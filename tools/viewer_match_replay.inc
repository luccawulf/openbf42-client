// SPDX-License-Identifier: GPL-3.0-or-later
// Battleaxe CTF places its stationary scenery in the join script. The two
// server-owned cloth objects can disappear independently of those poles.
- (void)auditRecordedFlags:(NSString*)output observed:(unsigned&)observed {
    auto r=self.renderer;
    auto& level=*r->remoteLevel;
    std::map<bf::ObjectNode*,unsigned> poles;
    for(const auto& [id,node]:level.identities().allRegisteredObjects()){
        if(node->parent||node->templateClass!=0x947e)continue;
        const auto* owner=level.contentObjects().simpleOwner(*node);
        if(owner&&bf::canonical(owner->definition()->name)=="flagpole")poles.emplace(node,0);
    }
    bf::demand(poles.size()==2,"Expected two client-script poles in this recording");
    unsigned cloth=0;
    level.remoteWorld()->visitDisplayedMeshes([&](bf::ObjectNode& node,const bf::StandardMeshInstance& mesh,const bf::M4& pose){
        if(auto it=poles.find(&node);it!=poles.end()){
            ++it->second;
            const auto key="remote:"+bf::canonical(mesh.declaration().name);
            bf::demand(simd_equal(pose,node.worldTransform())&&r->vehicleBatches.count(key)&&!r->vehicleBatches.at(key).empty(),
                "CTF pole missing its authored pose or Metal buffers");
        }
        if(node.root().templateClass==0x949a&&mesh.skinnedMesh)++cloth;
    },true);
    for(const auto& [node,count]:poles)bf::demand(count==1,"Missing or duplicated join-script pole");
    if(cloth!=2&&cloth!=1)return;
    const unsigned state=cloth==2?1:2;
    if(observed&state)return;
    observed|=state;
    auto saved=r->demoTarget;auto eye=r->demoFreeCamera;
    r->demoTarget="free";
    unsigned index=0;
    @try{
        for(const auto& [node,count]:poles){
            auto center=node->worldPosition()+bf::V3{0,4,0};
            const auto other=node==poles.begin()->first?poles.rbegin()->first:poles.begin()->first;
            const float sign=other->worldPosition().z>center.z?1.f:-1.f;
            r->demoFreeCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{7*sign,1,-11*sign},center));
            NSString* name=[NSString stringWithFormat:@"-pole-%u-%u.png",state,++index];
            [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:name] width:800 height:600 worldOnly:YES];
        }
    }@finally{r->demoTarget=saved;r->demoFreeCamera=eye;}
    std::cout<<"CTF replay poles=2 visible cloth="<<cloth<<" at "<<r->demoSeconds<<" s"<<std::endl;
}
- (void)auditReplayTurret:(NSString*)output samples:(std::vector<float>&)samples {
    auto r=self.renderer;
    auto* world=r->remoteLevel->remoteWorld();
    if(!r->remoteHud.occupied||!r->remoteHud.vehicle.hasTurretIcon||r->remoteHud.crosshairCameraMode!=3||
       !r->demoHaveCamera||!r->demoTarget.empty()||r->spawnMenu.visible||r->scoreboardHeld)return;
    const auto actor=world->localMapPlayer();
    const auto dir=r->demoOriginalCamera.columns[2].xyz;
    const auto wanted=std::atan2(simd_dot(dir,actor.pose.columns[0].xyz),simd_dot(dir,actor.pose.columns[2].xyz));
    if(!samples.empty()&&(samples.size()>=2||std::abs(wanted-samples.front())<.01f))return;
    auto suffix=samples.empty()?@"-turret.png":@"-turret-turn.png";
    r->remoteHud.turret={};
    [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:suffix] width:1280 height:720];
    bf::demand(r->remoteHud.turret.visible&&std::abs(r->remoteHud.turret.rotation-wanted)<.0001f,
        "Remote turret indicator missed the rendered heading relative to the occupied station");
    const auto painted=r->hudProfile.paint(r->remoteHud,r->kitProfile,false);
    bf::demand(std::any_of(painted.draws.begin(),painted.draws.end(),[](const auto& draw){
        return bf::canonical(draw.texture)=="ingame/icon_tank_turn_body_32x32.tga"&&bool(draw.corners);
    }),"Remote turret indicator did not submit the rotated body");
    samples.push_back(wanted);
}
- (BOOL)auditReplayInfantry:(NSString*)output {
    auto r=self.renderer;
    auto* world=r->remoteLevel->remoteWorld();
    auto* player=world->localPlayer();
    auto* node=player&&player->alive()?player->controlState().controlled:nullptr;
    const auto* life=node?world->soldierLife(*node):nullptr;
    if(!life||!life->firstPerson||!r->remoteInfantryView.sampled||!r->demoHaveCamera||node->parent)return NO;
    const auto& data=*world->simpleOwner(*node)->definition()->soldierSkeleton;
    const auto previous=r->demoTarget;const auto saved=r->demoFreeCamera;
    const auto center=world->displayTransform(*node).columns[3].xyz;
    const auto eye=r->objectManagerCameraPosition;
    const auto root=node->worldTransform();
    const auto hand=life->visual->world;
    auto meshes=[&](bool detached){
        std::array<unsigned,2> counts{};
        world->visitDisplayedMeshes([&](auto& part,const auto& mesh,const auto&){
            if(part.parent!=node||!mesh.skinnedMesh)return;
            auto* c=node->firstChild;unsigned ordinal=0;
            for(;c&&c!=&part;c=c->sibling)++ordinal;
            if(!c||ordinal>=data.parts.size())return;
            const int mode=data.parts[ordinal].firstPerson;
            if(mode==0||mode==1)++counts[mode];
        },detached,detached?nullptr:&r->demoOriginalCamera);
        return counts;
    };
    const auto first=meshes(false);
    if(!first[1])return NO;
    @try{
        r->demoTarget="local";
        const auto body=meshes(true);
        bf::demand(body[0]>0&&body[1]==0,"Detached recording needs the soldier body without first-person arms");
        [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-orbit.png"] width:960 height:640 worldOnly:YES];
        r->demoTarget="free";
        r->demoFreeCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{2,.45f,2},center));
        [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-free.png"] width:960 height:640 worldOnly:YES];
        bf::demand(meshes(true)==body,"Free camera lost the local soldier");
        std::cout<<"PASS recorded infantry: "<<body[0]<<" body meshes and "<<first[1]<<" hands meshes in their own views at "<<r->demoSeconds<<" s"<<std::endl;
    }@finally{r->demoTarget=previous;r->demoFreeCamera=saved;r->demoHaveTarget=false;}
    bf::demand(meshes(false)==first&&life->firstPerson&&simd_equal(root,node->worldTransform())&&
        simd_equal(r->objectManagerCameraPosition,eye)&&hand.size()==life->visual->world.size(),"Replay camera changed local simulation");
    for(size_t i=0;i<hand.size();++i)bf::demand(simd_equal(hand[i],life->visual->world[i]),"Exterior projection changed first-person bones");
    return YES;
}
- (void)auditReplayAircraft:(NSString*)output counts:(std::array<unsigned,2>&)counts {
    auto r=self.renderer;
    auto* world=r->remoteLevel->remoteWorld();
    auto* player=world->localPlayer();
    auto* control=player?player->controlState().controlled:nullptr;
    if(!control||world->localCrosshairCameraMode()!=3||!r->demoHaveCamera)return;
    auto& root=control->root();auto* owner=world->simpleOwner(root);
    if(!owner||bf::canonical(owner->definition()->name)!="b17")return;
    const auto seat=bf::canonical(world->simpleOwner(*control)->definition()->name);
    if(seat!="b17_pco1"&&seat!="b17_pco2")return;
    const bool upper=seat=="b17_pco1";
    auto* camera=player->controlState().selectedCamera;
    bf::M4 liveEye;
    bf::demand(camera&&camera->parent&&world->cameraTransform(liveEye,0,true),"Gunner lost the occupied camera");
    const auto localEye=bf::originalRigidInverse(world->displayTransform(*camera->parent))*liveEye.columns[3];
    const auto mountError=simd_distance(localEye.xyz,camera->relativeTransform().columns[3].xyz);
    bf::demand(mountError<.002f,"Bocage gunner eye shifted on its moving camera mount");
    const auto saved=r->objectManagerCameraPosition;
    const auto gun=upper?"1p_b17_turret_gun_m1":"1p_b17_bellygun_m1";
    auto meshes=[&](bool detached){
        std::set<std::string> selected;
        world->visitDisplayedMeshes([&](auto& node,const auto& mesh,const auto& displayed){
            if(&node.root()!=&root)return;
            const auto name=bf::canonical(mesh.declaration().name);
            selected.insert(name);
            if(!detached&&name==gun){
                const auto live=bf::originalRigidInverse(liveEye)*world->displayTransform(node);
                const auto recorded=bf::originalRigidInverse(r->demoOriginalCamera)*displayed;
                bf::demand(simd_distance(live.columns[3].xyz,recorded.columns[3].xyz)<.002f,
                    "Recorded gun jumped relative to the first-person eye");
            }
        },detached,detached?nullptr:&r->demoOriginalCamera);
        return selected;
    };
    r->objectManagerCameraPosition=r->demoOriginalCamera.columns[3].xyz;
    const auto cockpit=meshes(false);
    r->objectManagerCameraPosition=world->displayTransform(root).columns[3].xyz+bf::V3{18,8,-24};
    const auto exterior=meshes(true);
    r->objectManagerCameraPosition=saved;
    bf::demand(cockpit.count(gun),"Moving cockpit selected the exterior gun mesh");
    bf::demand(exterior.count("b17_tur_top_m1")&&exterior.count("b17_tur_dwn_m1")&&
        !exterior.count("1p_b17_turret_m1")&&!exterior.count("1p_b17_bellyturret_m1"),
        "B-17 lost a turret exterior after switching to spectator view");
    if(++counts[upper]==100){
        auto name=upper?@"-upper-in.png":@"-lower-in.png";
        [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:name] width:960 height:640 worldOnly:YES];
        const auto previous=r->demoTarget;const auto previousFree=r->demoFreeCamera;
        const auto center=world->displayTransform(root).columns[3].xyz;
        r->demoFreeCamera=bf::originalRigidInverse(bf::viewMatrix(center+bf::V3{14,9,-17},center));
        r->demoTarget="free";
        @try{[r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:upper?@"-upper-out.png":@"-lower-out.png"] width:960 height:640 worldOnly:YES];}
        @finally{r->demoTarget=previous;r->demoFreeCamera=previousFree;}
    }
}
- (BOOL)auditRecordedVehicleDetail:(NSString*)output {
    auto r=self.renderer;auto* world=r->remoteLevel->remoteWorld();
    const auto recordedEye=r->objectManagerCameraPosition;
    const auto recordedFov=r->renderViewFieldOfView;
    for(const auto& [id,root]:world->network().objects()){
        auto* owner=root?world->simpleOwner(*root):nullptr;
        if(!owner||root->parent||bf::canonical(owner->definition()->type)!="playercontrolobject")continue;
        auto meshes=[&]{
            std::set<bf::ObjectNode*> selected;
            world->visitDisplayedMeshes([&](auto& node,const auto&,const auto&){
                if(&node.root()==root)selected.insert(&node);
            });
            return selected;
        };
        auto center=world->displayTransform(*root).columns[3].xyz;
        auto farEye=center+bf::V3{250,80,-700};
        r->objectManagerCameraPosition=farEye;auto distant=meshes();
        r->objectManagerCameraPosition=recordedEye;
        const auto oldCamera=r->demoFreeCamera;const auto oldSubject=r->demoTarget;
        r->demoTarget="free";
        auto capture=[&](auto eye,NSString* suffix){
            r->demoFreeCamera=bf::originalRigidInverse(bf::viewMatrix(eye,center));
            std::set<bf::ObjectNode*> submitted;bool ran=false;
            r->auditRemoteMeshSelection=[&]{ran=true;submitted=meshes();};
            @try { [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:suffix] width:960 height:640 worldOnly:YES]; }
            @finally { r->auditRemoteMeshSelection={}; }
            bf::demand(ran&&simd_equal(r->objectManagerCameraPosition,recordedEye)&&r->renderViewFieldOfView==recordedFov,
                "Spectating changed the recorded simulation camera");
            return submitted;
        };
        // Some vehicles spawn inside garages. Verify actual pixels as well as
        // mesh selection so a wall in front of the camera cannot pass this test.
        bool visible=false;
        for(bf::V3 offset:{bf::V3{4,3,4},bf::V3{-4,3,-4},bf::V3{-4,3,4},bf::V3{4,3,-4}}){
            auto nearEye=center+offset;
            r->objectManagerCameraPosition=nearEye;auto nearby=meshes();r->objectManagerCameraPosition=recordedEye;
            if(nearby.empty()||nearby==distant)continue;
            auto close=capture(nearEye,@"-near.png");
            bf::demand(close==nearby,"Near vehicle detail followed the recorded player instead of the spectator");
            for(auto* node:close)node->flags&=~2u;
            @try { [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-no-vehicle.png"] width:960 height:640 worldOnly:YES]; }
            @finally { for(auto* node:close)node->flags|=2u; }
            auto image=[&](NSString* suffix){return [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:
                [output.stringByDeletingPathExtension stringByAppendingString:suffix]]];};
            auto shown=image(@"-near.png"),hidden=image(@"-no-vehicle.png");
            bf::demand(shown.bitsPerPixel==32&&hidden.bitsPerPixel==32,"Invalid vehicle detail capture");
            size_t changed=0;
            for(int y=216;y<424;++y)for(int x=320;x<640;++x){
                auto p=shown.bitmapData+y*shown.bytesPerRow+4*x,q=hidden.bitmapData+y*hidden.bytesPerRow+4*x;
                if(std::abs(p[0]-q[0])+std::abs(p[1]-q[1])+std::abs(p[2]-q[2])>12)++changed;
            }
            if(changed<100)continue;
            auto far=capture(farEye,@"-distant.png");
            bf::demand(far==distant,"Distant vehicle detail followed the recorded player instead of the spectator");
            std::cout<<"PASS recorded "<<owner->definition()->name<<" switches spectator detail from "<<far.size()<<" to "<<close.size()
                <<" meshes ("<<changed<<" visible central pixels)"<<std::endl;
            visible=true;break;
        }
        r->demoFreeCamera=oldCamera;r->demoTarget=oldSubject;
        if(visible)return YES;
    }
    return NO;
}
- (void)auditMatchReplay:(NSString*)output {
    frontAuditMuted=YES;[self showFrontMenu:nil];[self musicPlayer].setVolume(0);
    auto dir=output.stringByDeletingLastPathComponent;
    [clientPreferences setObject:dir forKey:@"OpenBF42ReplayAuditDirectory"];
    [self toggleMatchRecording:nil];
    [self goFront:bf::RetailFrontPage::InstantBattle];
    auto it=std::find_if(frontLevels.begin(),frontLevels.end(),[](const auto& l){return bf::canonical(l.archive.stem().string())=="wake";});
    bf::demand(it!=frontLevels.end(),"Wake is missing");
    const bool fullRoster=std::getenv("OPENBF42_AUDIT_REPLAY_FULL_ROSTER");
    frontSelection=it-frontLevels.begin();[self beginFrontLoadWithBots:fullRoster?63:2];
    bf::demand(frontNext&&frontNext->demoWriter,frontError.empty()?"Match recording failed to start":frontError.c_str());
    [self finishFrontLoad];auto live=self.renderer;
    auto tick=[&]{live->previous=std::chrono::steady_clock::now()-std::chrono::milliseconds(34);
        [live updateMovement];[live prepareWorldFrame];[live finishWorldFrame];};
    for(int i=0;i<45;++i)tick();
    for(auto& group:live->jeepWorld->spawnMenuGroups())if(group.active&&group.team==live->jeepWorld->playerState().team){
        [live menuClick:live->spawnMap.fullMapMarkerScreen(group.position) button:1];[live menuEnter];break;
    }
    for(int i=0;i<1500&&!live->jeepWorld->playerState().alive;++i)tick();
    bf::demand(live->jeepWorld->playerState().alive,"Match recording did not deploy");
    const float initialHealth=live->physicsPreview->obstacleArmor()->hitpoints;
    live->jeepWorld->damageSoldier(*live->physicsPreview,10,live->physicsPreview->state().object.worldPosition(),{});
    auto start=live->physicsPreview->state().object.worldPosition();live->keys.insert(13);
    for(int i=0;i<35;++i)tick();
    live->keys.erase(13);
    if(fullRoster)for(int i=0;i<2400;++i)tick();
    auto end=live->physicsPreview->state().object.worldPosition();auto ticks=live->wakeRoster->ticks();
    const float recordedHealth=live->physicsPreview->obstacleArmor()->hitpoints;
    const bool recordedAlive=live->jeepWorld->playerState().alive;
    bf::demand(recordedHealth<initialHealth,"Fixture damage did not reach the recorded soldier");
    bf::demand(simd_distance(start,end)>.1f,"Recorded soldier did not move");
    auto file=live->demoOutput;const int chosen=live->spawnMenu.chosenGroup;
    {
        const auto probe=std::filesystem::path(output.fileSystemRepresentation).replace_extension(".ctf.obf42demo");
        bf::demo::Header h;h.map="CE_Fortress";h.mod="Codename_Eagle";h.settings.eagleCaptureTheFlag=true;h.restartGroup=7;
        bf::demo::Frame frame;frame.seconds=.03125;frame.player.emplace();
        {bf::demo::Writer writer(probe,h);writer.append(frame);}
        bf::demo::Reader reader(probe);bf::demo::Frame decoded;
        bf::demand(reader.version==3&&reader.header.settings.eagleCaptureTheFlag&&reader.header.restartGroup==7
            &&reader.next(decoded)&&decoded.seconds==frame.seconds&&!reader.next(decoded),"CE CTF replay lost its mode, deployment group or frames");
    }
    live->pendingRoundAction=bf::ConquestRoundAction::Replay;[live processRoundAction];
    bf::demand(live->demoWriter&&live->demoOutput!=file&&bf::demo::Reader(live->demoOutput).header.restartGroup==chosen,
        "Restarting the match lost the new recording or deployment group");
    [self returnToFrontAfterRound];live=nil;[self playReplayFile:file];
    auto r=self.renderer;bf::demand(r->demoHaveCamera,"No recorded camera");
    [self pauseMatchReplay:nil];auto stamp=r->demoSeconds;auto frozen=r->wakeRoster->ticks();
    auto press=[&](unsigned short code,NSString* label,const std::string& target){
        [self keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:label charactersIgnoringModifiers:label isARepeat:NO keyCode:code]];
        bf::demand(r->demoTarget==target&&r->demoSeconds==stamp,"Replay camera shortcut failed while paused");
    };
    press(19,@"2","local");press(20,@"3","free");press(18,@"1","");
    auto choose=[&](NSString* key){
        [NSNotificationCenter.defaultCenter postNotificationName:NSPopUpButtonWillPopUpNotification object:replaySubjects];
        [replaySubjects.menu update];
        auto index=[replaySubjects indexOfItemWithRepresentedObject:key];
        bf::demand(index>=0,"Missing replay camera subject");
        for(NSMenuItem* item in replaySubjects.itemArray)
            bf::demand(item.enabled,"AppKit disabled a replay camera choice");
        [replaySubjects.menu performActionForItemAtIndex:index];
        bf::demand(r->demoTarget==key.UTF8String&&[replaySubjects.selectedItem.representedObject isEqual:key],
            "Replay camera menu did not select the requested subject");
    };
    bf::Terrain testGround{};testGround.side=16;testGround.worldSize=16;testGround.yScale=256;testGround.heightSamples.assign(256,1);
    testGround.loadMaterialMap(bf::Bytes(256,1),16);
    for(int z=0;z<16;++z)testGround.heightSamples[z*16+6]=8;
    bf::MatchOrbit ridge;ridge.yaw=1.57079633f;ridge.pitch=0;ridge.distance=9;
    const auto blocked=ridge.camera(testGround,{2,4,5}).columns[3].xyz;
    bf::demand(blocked.x>2&&blocked.x<6&&blocked.y>=testGround.facetedCollisionSurfaceAt(blocked.x,blocked.z).height+.30f,
        "A ridge between player and camera did not shorten the orbit");
    const auto candidates=[r replayTargets];
    const auto plane=std::find_if(candidates.begin(),candidates.end(),[](const auto& choice){
        return choice.first.front()=='v'&&bf::canonical(choice.second).find("corsair")!=std::string::npos;
    });
    bf::demand(plane!=candidates.end(),"Recorded Wake round is missing the Corsair");
    choose([NSString stringWithUTF8String:plane->first.c_str()]);bf::V3 pivot;bf::demand([r replayPosition:r->demoTarget at:&pivot],"Vehicle camera did not resolve");
    r->demoOrbit.distance=35;
    for(int i=0;i<40;++i){
        r->demoOrbit.drag(55,i<20?24:-45);auto cam=r->demoOrbit.camera(r->terrain,pivot);
        const auto eye=cam.columns[3].xyz;
        bf::demand(eye.y>=r->terrain.facetedCollisionSurfaceAt(eye.x,eye.z).height+.30f,"Orbit went underground");
    }
    r->demoOrbit.yaw=.65f;r->demoOrbit.pitch=.47f;r->demoOrbit.distance=22;
    [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-orbit.png"] width:960 height:640];
    choose(@"free");auto old=r->demoFreeCamera;r->demoFreeKeys.insert(13);[r advanceReplay:.1];r->demoFreeKeys.clear();
    bf::demand(simd_distance(old.columns[3].xyz,r->demoFreeCamera.columns[3].xyz)>1&&r->demoSeconds==stamp&&
        r->wakeRoster->ticks()==frozen,"Paused camera altered the match clock or failed to move");
    const float normalDistance=simd_distance(old.columns[3].xyz,r->demoFreeCamera.columns[3].xyz);
    r->demoFreeCamera=old;r->demoFreeKeys.insert(13);
    auto shiftEvent=[&](NSEventModifierFlags flags){
        [self flagsChanged:[NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint modifierFlags:flags timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:56]];
    };
    shiftEvent(NSEventModifierFlagShift);[r advanceReplay:.1];shiftEvent(0);r->demoFreeKeys.clear();
    bf::demand(std::abs(simd_distance(old.columns[3].xyz,r->demoFreeCamera.columns[3].xyz)-4*normalDistance)<.02f,"Shift free-flight boost mismatch");
    NSButton* hide=nil;
    for(NSView* control in replayBar.arrangedSubviews)
        if([control isKindOfClass:NSButton.class]&&[(NSButton*)control action]==@selector(toggleReplayControls:))hide=(NSButton*)control;
    bf::demand(hide!=nil,"Replay toolbar has no Hide Controls button");
    [hide performClick:nil];bf::demand(replayBar.hidden,"Hide Controls button left the toolbar visible");
    press(4,@"h","free");bf::demand(!replayBar.hidden,"H did not bring the toolbar back");
    press(4,@"h","free");bf::demand(replayBar.hidden,"H did not hide replay controls");
    press(124,@"","free");press(124,@"","free");
    bf::demand(r->demoSpeed==4,"Fast forward shortcut did not select 4x");
    press(124,@"","free");bf::demand(r->demoSpeed==4,"Right wrapped at maximum speed");
    press(123,@"","free");bf::demand(r->demoSpeed==2&&!r->demoSeekTarget,"Left did not reduce speed");
    press(123,@"","free");press(123,@"","free");
    bf::demand(r->demoSpeed==1&&r->demoSeconds==stamp,"Left rewound or wrapped at normal speed");
    press(124,@"","free");press(124,@"","free");
    choose(@"");[self pauseMatchReplay:nil];[r advanceReplay:.1];
    bf::demand(r->demoSeconds-stamp>.32&&r->demoSeconds-stamp<.47,"Fast forward skipped or mis-timed recorded simulation");
    for(int i=0;i<4000&&!r->demoEnded;++i)[r advanceReplay:.25];
    bf::demand(r->demoError.empty(),r->demoError.c_str());
    bf::demand(r->demoEnded,"Playback did not reach the end of the recording");
    bf::demand(r->wakeRoster->ticks()==ticks,"Playback ended on a different server tick");
    bf::demand(r->jeepWorld->playerState().alive==recordedAlive,"Playback changed the player's final life state");
    bf::demand(simd_distance(end,r->physicsPreview->state().object.worldPosition())<.03f,"Playback changed the player's final position");
    bf::demand(r->physicsPreview->obstacleArmor()->hitpoints==recordedHealth,"Replay changed actual player damage");
    r->demoApplying=true;
    r->jeepWorld->damageSoldier(*r->physicsPreview,initialHealth*3,r->physicsPreview->state().object.worldPosition(),{});
    r->demoApplying=false;
    bf::demand(r->jeepWorld->playerState().alive==recordedAlive&&r->physicsPreview->obstacleArmor()->hitpoints==recordedHealth,
        "An unrecorded lethal hit changed the replay");
    choose(@"local");[r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-local.png"] width:960 height:640];
    choose(@"p0");bf::demand([r replayPosition:r->demoTarget at:&pivot],"Cannot follow deployed bot");
    [r snapshot:[output.stringByDeletingPathExtension stringByAppendingString:@"-bot.png"] width:960 height:640];
    choose(@"");[r snapshot:output width:960 height:640];
    const auto finished=r->demoSeconds;choose(@"local");auto rewind=[self replayRewindMenu];
    [rewind update];
    for(NSMenuItem* choice in rewind.itemArray)
        bf::demand(choice.enabled,"AppKit disabled a rewind distance during playback");
    bf::demand(rewind.numberOfItems==3&&[rewind itemAtIndex:0].tag==10&&[rewind itemAtIndex:1].tag==20&&[rewind itemAtIndex:2].tag==30,"Unexpected rewind distances");
    [rewind performActionForItemAtIndex:1];r=self.renderer;
    [rewind update];
    for(NSMenuItem* choice in rewind.itemArray)
        bf::demand(!choice.enabled,"AppKit allowed a second rewind during a seek");
    bf::demand(r->demoSeekTarget.has_value()&&r->demoSpeed==4&&replayBar.hidden,"Rewinding lost speed or recording controls");
    [self toggleReplayControls:nil];bf::demand(!replayBar.hidden,"Could not restore replay toolbar");
    while(r->demoSeekTarget)[r advanceReplaySeek];
    bf::demand(r->demoError.empty()&&r->demoPaused&&!r->demoEnded&&r->demoTarget=="local"&&
        std::abs(r->demoSeconds-std::max(0.,finished-20.))<.04,"Rewind did not preserve the paused camera at the requested time");
    [self pauseMatchReplay:nil];
    while(!r->demoEnded)[r advanceReplay:.25];
    bf::demand(r->demoError.empty()&&r->demoSeconds==finished&&r->wakeRoster->ticks()==ticks,"Rewound playback did not return to the original ending");
    [self closeMatchReplay:nil];
    bf::demand(self.renderer->menuOnly&&frontMenu&&!replayReturn,"Replay did not return to menu");
    std::cout<<"PASS replay: recorded, reopened, deployed, walked and matched "<<ticks<<" server ticks; paused vehicle orbit, free flight, bot follow and original view; file="<<file<<std::endl;
}
