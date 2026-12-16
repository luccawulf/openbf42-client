// SPDX-License-Identifier: GPL-3.0-or-later
// Used from the real local player fixture on both infantry and pilot frames.
static void auditLockFeedback190(Renderer* r,NSString* output,const char* label,bool acquired){
    auto& world=*r->jeepWorld;const auto& state=world.modWeaponLock();
    bf::demand(state.equipped&&state.targetId&&state.acquired==acquired,"Wrong gameplay phase for visible/audio cue check");
    bf::demand(r->vehicleAudio&&r->modExtensions,"Missing hosted output for lock cues");
    r->lockFeedback.present(state,true,[&](const auto& event){r->vehicleAudio->sound(event);});
    const auto camera=world.playerCamera(*r->physicsPreview);
    r->vehicleAudio->update(1.f/15,world,camera);
    auto voices=r->vehicleAudio->audibleGameplaySources();
    const char* expected=acquired?"sound/44khz/desertcombat/stinger/fire_beep.wav":
                                   "sound/44khz/desertcombat/stinger/stinger_loop.wav";
    size_t matching=0;float gain=0;
    for(const auto& voice:voices)if(voice.owner==bf::ModLockFeedback::soundOwner){
        bf::demand(voice.recording==expected&&voice.loop,"Wrong active lock recording");
        gain=std::max(voice.left,voice.right);++matching;
    }
    bf::demand(matching==1&&gain>0,"Native gameplay mixer lacks the selected lock recording");
    bf::demand(output!=nil,"Missing capture prefix for hosted lock audit");
    auto base=[output.stringByDeletingPathExtension stringByAppendingFormat:@"-%s",label];
    auto marked=[base stringByAppendingString:@".png"],plain=[base stringByAppendingString:@"-without.png"];
    const auto savedView=r->snapshotCamera;
    if(acquired){
        const auto eye=camera.columns[3].xyz;
        const auto offset=simd_distance(eye,state.targetPosition)*.065f*camera.columns[0].xyz;
        r->snapshotCamera=bf::originalRigidInverse(bf::viewMatrix(eye,state.targetPosition+offset));
    }
    [r snapshot:marked width:960 height:720];
    auto extensions=std::move(r->modExtensions);
    [r snapshot:plain width:960 height:720];
    r->modExtensions=std::move(extensions);
    auto a=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:marked]];
    auto b=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:plain]];
    bf::demand(a&&b,"Missing rendered lock snapshots");
    const auto p=state.targetPosition;
    const auto clip=r->modHudWorldToClip*simd::float4{p.x-r->extent*.5f,p.y,p.z-r->extent*.5f,1};
    r->snapshotCamera=savedView;
    bf::demand(clip.w>0,"Target behind audit camera");
    const NSInteger cx=std::lround(480*(1+clip.x/clip.w)),cy=std::lround(360*(1-clip.y/clip.w));
    if(acquired)bf::demand(std::abs(cx-480)>16,"Camera did not move the lock away from the screen centre");
    size_t changed=0;
    for(NSInteger y=std::max(0L,cy-32);y<=std::min(719L,cy+32);++y)for(NSInteger x=std::max(0L,cx-32);x<=std::min(959L,cx+32);++x){
        // Ignore the rest of the screen, including the separate flight instrument.
        NSUInteger ca[4]{},cb[4]{};
        [a getPixel:ca atX:x y:y];[b getPixel:cb atX:x y:y];
        if(std::max({std::labs(long(ca[0])-long(cb[0])),std::labs(long(ca[1])-long(cb[1])),
                     std::labs(long(ca[2])-long(cb[2]))})>=20)++changed;
    }
    bf::demand(changed>=35,"No visible local lock indicator over the projected target");
    std::cout<<"LOCK_PRESENTATION "<<label<<" phase="<<(acquired?"locked":"acquiring")
        <<" screen="<<cx<<"/"<<cy<<" target="<<*state.targetId<<" progress="<<state.progress<<" pixels="<<changed
        <<" recording="<<expected<<" gain="<<gain<<std::endl;
}
static void auditClearLockFeedback190(Renderer* r){
    auto& world=*r->jeepWorld;const auto& state=world.modWeaponLock();
    bf::demand(!state.targetId,"Loss audit still has a selected game actor");
    r->lockFeedback.present(state,true,[&](const auto& event){r->vehicleAudio->sound(event);});
    r->vehicleAudio->update(1.f/15,world,world.playerCamera(*r->physicsPreview));
    for(const auto& voice:r->vehicleAudio->audibleGameplaySources())
        bf::demand(voice.owner!=bf::ModLockFeedback::soundOwner,"Lost target left audible cues");
}
