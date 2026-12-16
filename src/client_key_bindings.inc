// SPDX-License-Identifier: GPL-3.0-or-later
// AppKit delivers device events. The active ControlMap decides their meaning.
- (void)loadFrontKeyBindings {
    frontKeys=savedFrontKeys(*frontMod);
    if(self.renderer->gameMod){
        playKeys=bf::canonical(self.renderer->gameMod->mod().id)==bf::canonical(frontMod->mod().id)?
            frontKeys:savedFrontKeys(*self.renderer->gameMod);
        self.renderer->gameplayBindings=playKeys;
    }
}
- (void)saveFrontKeyBindings {
    NSMutableArray* rows=[NSMutableArray array];
    for(const auto& [slot,token]:frontKeys.overrides()){
        [rows addObject:@[[NSString stringWithUTF8String:slot.context.c_str()],[NSString stringWithUTF8String:slot.action.c_str()],
                          @(slot.direction),@(slot.alternate),[NSString stringWithUTF8String:token.c_str()]]];
    }
    [clientPreferences setObject:rows forKey:frontKeySettingsName(*frontMod)];
    if(self.renderer->gameMod&&bf::canonical(self.renderer->gameMod->mod().id)==bf::canonical(frontMod->mod().id)){
        playKeys=frontKeys;self.renderer->gameplayBindings=playKeys;[self clearHeldInput];
    }
}
- (std::string)playingKeyContext {
    auto* r=self.renderer;
    if(r->spawnMenu.visible)return "Common";
    if(r->remoteLevel)if(auto* world=r->remoteLevel->remoteWorld()){
        if(world->controlMap()==bf::RemoteControlMap::Air)return "Air";
        if(world->controlMap()==bf::RemoteControlMap::LandSea)return "LandSea";
    }
    if(r->jeepWorld)if(auto map=r->jeepWorld->occupiedControlMap())return *map==bf::VehicleControlMap::Air?"Air":"LandSea";
    return "Infantry";
}
- (void)recordDeviceInput:(const std::string&)token down:(BOOL)down {
    if(token.empty())return;
    if(self.renderer->remoteWorld){
        if([self.renderer showingRemoteResults]){
            if(down){
                for(const auto& slot:playKeys.pressed("Common",token))if(slot.action=="c_gishowscoreboard"||slot.action=="c_pishowscoreboard"){
                    if(self.renderer->deviceHeld.insert(token).second){
                        self.renderer->remoteResultsScoreboard=!self.renderer->remoteResultsScoreboard;
                        self.renderer->remoteResultsToggled=true;
                    }
                    break;
                }
            }else self.renderer->deviceHeld.erase(token);
            return;
        }
        if(down){
            if(self.renderer->remoteVotes.active()&&!self.renderer->deviceHeld.count(token)){
                for(const auto& slot:playKeys.pressed("Common",token)){
                    if(slot.action!="c_pivoteyes"&&slot.action!="c_pivoteno")continue;
                    auto reply=self.renderer->remoteVotes.respond(slot.action=="c_pivoteyes");
                    if(reply&&frontRemoteBridge)frontRemoteBridge->submit(frontServerGeneration,std::move(*reply));
                    return; // An accepted vote press must not also select a weapon or fire a bound trigger.
                }
            }
            for(const auto& slot:playKeys.pressed([self playingKeyContext],token)){
                if(slot.action=="c_pishowscoreboard"||slot.action=="c_gishowscoreboard")heldBindings[token]={slot};
                if(!self.renderer->deviceHeld.count(token)&&self.renderer->mouseCaptured){
                    if(slot.action=="c_pimap")self.renderer->gameplayMap.toggleFullscreen();
                    if(slot.action=="c_pizoommap")self.renderer->gameplayMap.toggleZoom();
                }
            }
        }else heldBindings.erase(token);
        self.renderer->scoreboardHeld=!heldBindings.empty();
        if(down&&!self.renderer->mouseCaptured)return;
    }
    self.renderer->hardwareInputs=true;
    if(down){
        if(self.renderer->deviceHeld.insert(token).second)self.renderer->devicePresses.insert(token);
    }else self.renderer->deviceHeld.erase(token);
}
- (void)updateBoundHolds {
    auto* r=self.renderer;
    r->keys.clear();r->radioKeys.clear();r->primaryMouseHeld=false;r->alternateMouseHeld=false;r->scoreboardHeld=false;
    const unsigned short radio[]={122,120,99,118,96,97,98,100};
    for(const auto& [token,slots]:heldBindings)for(const auto& slot:slots){
        const auto& a=slot.action;
        if(!r->eagleHud&&(a=="c_pishowscoreboard"||a=="c_gishowscoreboard")){
            auto* game=r->jeepWorld->conquestState();r->scoreboardHeld=game&&game->playing();
        }
        if(a.size()==10&&a.compare(0,9,"c_piradio")==0&&a.back()>='1'&&a.back()<='8')r->radioKeys.insert(radio[a.back()-'1']);
        if(!r->mouseCaptured)continue;
        if(a=="c_pithrottle")r->keys.insert(slot.direction>0?13:1);
        else if(a=="c_piyaw")r->keys.insert(slot.direction>0?2:0);
        else if(a=="c_pipitch")r->keys.insert(slot.direction>0?126:125);
        else if(a=="c_piroll")r->keys.insert(slot.direction>0?124:123);
        else if(a=="c_piwalk"||a=="c_pimouselook")r->keys.insert(56);
        else if(a=="c_picrouch")r->keys.insert(59);
        else if(a=="c_piuse")r->keys.insert(14);
        else if(a=="c_pidrop")r->keys.insert(5);
        else if(a=="c_pifire")r->primaryMouseHeld=true;
        else if(a=="c_pialtfire")r->alternateMouseHeld=true;
    }
}
- (void)boundInput:(const std::string&)token down:(BOOL)down {
    if(token.empty()||(down&&self.renderer->gamePaused))return; // a paused round takes no new commands
    [self recordDeviceInput:token down:down];
    auto* r=self.renderer;const auto context=[self playingKeyContext];
    if(context!=heldContext){
        heldContext=context;
        for(auto& [physical,slots]:heldBindings)slots=playKeys.pressed(context,physical);
    }
    if(!down){
        if(eagleScopeKey&&eagleScopeKey->first==token){
            const auto* inventory=r->jeepWorld->soldierInventory();
            if(context=="Infantry"&&!r->spawnMenu.visible&&(!r->jeepWorld->driving()||r->jeepWorld->personalWeaponSeat())&&inventory&&
               inventory->selectedIndex()==eagleScopeKey->second&&inventory->selectedItem()&&
               inventory->selectedItem()->definition().zoom.eagleSniper)
                r->pendingSeat=eagleScopeKey->second;
            eagleScopeKey.reset();
        }
        heldBindings.erase(token);[self updateBoundHolds];return;
    }
    const auto insertion=heldBindings.emplace(token,playKeys.pressed(context,token));
    if(!insertion.second)return;
    // A UI transition can clear held input while delivering this event.
    const auto slots=insertion.first->second;
    [self updateBoundHolds];
    if(r->modExtensions&&r->modExtensions->handles("aircraftAction")&&context=="Air"&&
       r->jeepWorld->piloting()&&r->jeepWorld->occupiedControlNode()==0&&r->jeepWorld->playerState().alive){
        const auto model=*r->jeepWorld->drivenModel();
        if(!r->jeepWorld->isGuidedVehicle(model)){
            bf::ModExtensionEvent input;
            input.strings={{"button",token},{"root",r->jeepWorld->modelDefinition(model).name}};
            for(const auto& command:r->modExtensions->dispatch("aircraftAction",input)){
                const auto op=command.strings.find("op");
                if(op==command.strings.end())continue;
                if(op->second=="toggleHover"){
                    if(auto* plane=dynamic_cast<bf::PassiveVehiclePhysics*>(&r->jeepWorld->dynamics(model));plane&&plane->pilotSystems.cruiseEngine){
                        plane->toggleHoverMode();
                        if(r->demoWriter)r->demoFrame.actions.push_back({bf::demo::Gesture::ToggleHover});
                        return;
                    }
                }
                if(op->second!="toggleLandingGear")continue;
                r->jeepWorld->togglePilotLandingGear();
                if(r->demoWriter)r->demoFrame.actions.push_back({bf::demo::Gesture::ToggleGear});
                break;
            }
        }
    }
    const bool eagleOnFoot=r->jeepWorld&&(!r->jeepWorld->driving()||r->jeepWorld->personalWeaponSeat())&&r->jeepWorld->soldierInventory()&&
                           r->jeepWorld->soldierInventory()->usesEagleEquipment();
    if(eagleOnFoot&&token=="IDKey_0"&&slots.empty())r->pendingSeat=10;
    for(const auto& slot:slots){
        const auto& action=slot.action;
        if(action=="c_pimap")r->gameplayMap.toggleFullscreen();
        else if(action=="c_pizoommap")r->gameplayMap.toggleZoom();
        else if(!r->spawnMenu.visible){
            if(action=="c_pireload")r->pendingReload=true;
            else if(action=="c_piaction")r->pendingControls.jump=true;
            else if(action=="c_pilie")r->pendingControls.prone=true;
            else if(action=="c_pinextitem")++r->pendingItemScroll;
            else if(action=="c_piprevitem")--r->pendingItemScroll;
            else if(action.size()==15&&action.compare(0,14,"c_pimenuselect")==0&&action.back()>='1'&&action.back()<='9'){
                const int n=action.back()-'0';
                if(eagleOnFoot){
                    const auto* inv=r->jeepWorld->soldierInventory();
                    if(n==inv->selectedIndex()&&inv->selectedItem()&&inv->selectedItem()->definition().zoom.eagleSniper){
                        eagleScopeKey=std::make_pair(token,n);
                        continue;
                    }
                    eagleScopeKey.reset();
                }
                if(n==9&&!eagleOnFoot&&!r->jeepWorld->driving())r->pendingControls.parachute=true;
                else if(eagleOnFoot||r->jeepWorld->driving()||n<=6)r->pendingSeat=r->pendingSeat?std::min(r->pendingSeat,n):n;
            }else if(r->jeepWorld->driving()){
                if(action=="c_picameramode1")[r changeVehicleCamera:bf::VehicleCameraCommand::Cockpit];
                else if(action=="c_picameramode2")[r changeVehicleCamera:bf::VehicleCameraCommand::Chase];
                else if(action=="c_picameramode3")[r changeVehicleCamera:bf::VehicleCameraCommand::Front];
                else if(action=="c_picameramode4")[r changeVehicleCamera:bf::VehicleCameraCommand::Flyby];
                else if(action=="c_pitogglecameramode")[r changeVehicleCamera:bf::VehicleCameraCommand::Cycle];
            }
        }
    }
}
