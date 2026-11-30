// SPDX-License-Identifier: GPL-3.0-or-later
if(std::getenv("OPENBF42_AUDIT_VEHICLE_RADIO")){
    auto sendMusicKey=[&](unsigned short code,NSString* characters){
        for(auto type:{NSEventTypeKeyDown,NSEventTypeKeyUp}){
            NSEvent* e=[NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0
                windowNumber:self.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters
                isARepeat:NO keyCode:code];
            if(type==NSEventTypeKeyDown)[self keyDown:e];else [self keyUp:e];
        }
    };
    const auto& songs=active->modExtensions->vehiclePlaylist();
    bf::demand(songs.size()==16,"Install the sixteen owned BFV radio tracks before the radio check");
    sendMusicKey(29,@"0");
    bf::demand(active->vehicleMusic.visible(),"Top-row zero did not open the vehicle music list");
    image(@"vehicle-music-list");
    sendMusicKey(53,@"\x1b");
    bf::demand(!frontMenu&&!active->vehicleMusic.visible(),"Escape opened the game menu while picking a track");
    sendMusicKey(29,@"0");sendMusicKey(0,@"a");
    bf::demand(active->vehicleMusic.track()==0&&!active->vehicleMusic.visible(),"Song A did not start");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(active->vehicleMusic.playbackTime()<.08&&std::chrono::steady_clock::now()<deadline)
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
    bf::demand(active->vehicleMusic.playbackTime()>=.08,"Vehicle music output clock did not advance");
    sendMusicKey(29,@"0");sendMusicKey(5,@"g");
    bf::demand(active->vehicleMusic.track()==6&&!world.pilotGearNotice(),"Song G leaked into landing gear input");
    sendMusicKey(29,@"0");sendMusicKey(14,@"e");
    bf::demand(active->vehicleMusic.track()==4&&world.drivenModel()==model,"Song E did not play in the vehicle");
    sendMusicKey(29,@"0");sendMusicKey(0,@"a");
    sendMusicKey(29,@"0");
    // Include the interval before key-up. A flight modifier, an input method
    // and an outstanding Use binding used to let this press reach the pilot.
    const auto useToken=bf::frontMacKey(14);
    [self boundInput:useToken down:YES];
    for(auto type:{NSEventTypeKeyDown,NSEventTypeKeyDown,NSEventTypeKeyUp}){
        auto e=[NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:NSEventModifierFlagControl timestamp:0
            windowNumber:self.window.windowNumber context:nil characters:@"\x05" charactersIgnoringModifiers:@"\x05"
            isARepeat:active->vehicleMusic.track()==4 keyCode:14];
        if(type==NSEventTypeKeyUp)[self keyUp:e];else [self keyDown:e];
        bf::demand(!active->keys.count(14)&&!heldBindings.count(useToken)&&!active->deviceHeld.count(useToken)&&
            !active->devicePresses.count(useToken),"Playlist E reached the game's Use control");
        bf::JeepLiveInput input;input.use=active->keys.count(14);step(input);
        bf::demand(active->vehicleMusic.track()==4&&world.drivenModel()==model,"Song E exited the pilot seat");
    }
    sendMusicKey(29,@"0");sendMusicKey(51,@"\b");
    bf::demand(!active->vehicleMusic.track()&&!active->vehicleMusic.visible(),"Radio off left music playing");
    std::cout<<"PASS vehicle music list, Escape, WAV playback, letter/seat/gear isolation and stop"<<std::endl;
}
