// SPDX-License-Identifier: GPL-3.0-or-later
// Included within TerrainView's implementation; original chat state and
// routing remain platform-independent in ingame_chat.*.
- (BOOL)handleChatKey:(NSEvent*)event {
    auto* r=self.renderer;if(!r||r->infantryEncounter)return NO;
    auto* world=r->remoteLevel?r->remoteLevel->remoteWorld():nullptr;
    auto* remotePlayer=world?world->localPlayer():nullptr;
    if(!r->jeepWorld&&(!remotePlayer||!r->remoteBridge||!r->remoteBridge->ready(r->remoteGeneration)))return NO;
    auto& chat=r->ingameChat;
    auto clearActions=[&]{
        r->keys.clear();r->radioKeys.clear();r->pendingSeat=0;r->pendingItemScroll=0;
        r->pendingReload=false;r->jumpRequested=false;r->primaryMouseHeld=false;r->alternateMouseHeld=false;
        r->pendingControls.jump=false;r->pendingControls.prone=false;r->pendingControls.parachute=false;
        r->scoreboardHeld=false;
    };
    if(!chat.active()){
        if(event.isARepeat)return NO;
        NSString* key=event.charactersIgnoringModifiers.uppercaseString;
        std::string identifier;
        if(key.length==1){const unichar c=[key characterAtIndex:0];
            if((c>='A'&&c<='Z')||(c>='0'&&c<='9'))identifier="IDKey_"+std::string(1,char(c));}
        auto context=bf::ChatControlContext::Infantry;
        if(r->spawnMenu.visible)context=bf::ChatControlContext::Game;
        else if(world){
            if(world->controlMap()==bf::RemoteControlMap::Air)context=bf::ChatControlContext::Air;
            else if(world->controlMap()==bf::RemoteControlMap::LandSea)context=bf::ChatControlContext::LandSea;
        }else if(auto map=r->jeepWorld->occupiedControlMap())context=*map==bf::VehicleControlMap::Air?bf::ChatControlContext::Air:bf::ChatControlContext::LandSea;
        std::optional<bf::ChatChannel> channel;
        if(r->eagleHud&&(event.keyCode==38||event.keyCode==40||event.keyCode==98||event.keyCode==100)){
            // J/K provide global/team chat alongside CE's original F8/F7.
            channel=(event.keyCode==40||event.keyCode==98)?bf::ChatChannel::Team:bf::ChatChannel::All;
        }else if(r->gameMod){
            for(const auto& slot:playKeys.pressed([self playingKeyContext],bf::frontMacKey(event.keyCode))){
                if(slot.action=="c_pisayall"||slot.action=="c_gisayall")channel=bf::ChatChannel::All;
                if(slot.action=="c_pisayteam"||slot.action=="c_gisayteam")channel=bf::ChatChannel::Team;
            }
        }else if(!identifier.empty())channel=r->chatControls.pressed(identifier,context);
        if(!channel)return NO;
        if(r->eagleHud)r->eagleMapHeld=false;
        const float throttle=r->spawnMenu.visible?0:world?r->gameplayBindings.sample(
            [self playingKeyContext],r->deviceHeld,{},0,0).get(3):[r heldInfantryKeys].forward;
        chat.begin(*channel,throttle);heldBindings.clear();clearActions();return YES;
    }
    if(event.keyCode==53){chat.cancel();clearActions();return NO;} // Existing Escape menu owns its visibility transition.
    if(event.keyCode==36||event.keyCode==76){
        bf::ChatSender sender;
        if(remotePlayer)sender={remotePlayer->identity().id(),remotePlayer->team(),bf::menuByteStringUTF8(remotePlayer->identity().name())};
        else{const auto& player=r->jeepWorld->playerState();sender={player.id,player.team,r->localPlayerName};}
        chat.submit(sender,[&](const bf::ChatMessage& message){
            if(remotePlayer&&!r->remoteChatOutbox.enqueue(message.channel==bf::ChatChannel::Team,message.text))return;
            if(bf::originalChatVisibleTo(message,sender.team)){
                const auto text=r->eagleHud?
                    (message.channel==bf::ChatChannel::Team?"From Team member ":"From ")+message.sender.name+"\n\n"+bf::menuByteStringUTF8(message.text):
                    bf::originalChatText(message,r->lexicon);
                [r presentChatText:text team:message.sender.team];
            }
            if(r->chatMessagePublished)r->chatMessagePublished(message);
        });
        clearActions();return YES;
    }
    if(event.keyCode==123)chat.key(bf::ChatEditKey::Left);
    else if(event.keyCode==124)chat.key(bf::ChatEditKey::Right);
    else if(event.keyCode==51)chat.key(bf::ChatEditKey::Backspace);
    else if(event.keyCode==117)chat.key(bf::ChatEditKey::Delete);
    else if(event.keyCode!=48){
        NSString* text=event.characters;
        if(event.modifierFlags&NSEventModifierFlagCommand){
            if([[event.charactersIgnoringModifiers lowercaseString] isEqualToString:@"v"])
                text=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
            else return YES;
        }
        if(text)chat.insert(bf::menuUTF32(text.UTF8String));
    }
    return YES;
}
