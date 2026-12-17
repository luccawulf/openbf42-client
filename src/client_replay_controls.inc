// SPDX-License-Identifier: GPL-3.0-or-later
- (BOOL)canOpenReplay {
    return frontMenu&&frontMods&&!frontNext&&!frontLoadActive&&!frontServerConnecting&&!replayReturn&&
        self.renderer->menuOnly&&!frontIntroEnd;
}
- (void)toggleMatchRecording:(id)sender {
    const bool enabled=![clientPreferences boolForKey:@"OpenBF42RecordMatches"];
    [clientPreferences setBool:enabled forKey:@"OpenBF42RecordMatches"];
    self.window.subtitle=enabled?@"Recording will start with the next match.":@"Future matches will not be recorded.";
}
#if TARGET_OS_IPHONE
#include "client_replay_controls_ios.inc"
#else
- (void)refreshReplaySubjects {
    auto r=self.renderer;
    [replaySubjects removeAllItems];
    auto add=[&](NSString* title,const std::string& key){
        NSMenuItem* item=[replaySubjects.menu addItemWithTitle:title action:@selector(chooseReplaySubject:) keyEquivalent:@""];
        item.target=self;
        item.representedObject=[NSString stringWithUTF8String:key.c_str()];
        if(key==r->demoTarget)[replaySubjects selectItem:item];
    };
    add(@"Recorded view","");add(@"Free camera","free");
    for(const auto& [key,label]:[r replayTargets]){
        NSString* name=[NSString stringWithUTF8String:label.c_str()];
        add(name.length?name:@"Unnamed player",key);
    }
}
- (void)replayPopupOpening:(NSNotification*)notification {
    [self refreshReplaySubjects];
}
- (void)chooseReplaySubject:(id)sender {
    if([sender isKindOfClass:NSMenuItem.class])[replaySubjects selectItem:sender];
    auto r=self.renderer;NSString* key=replaySubjects.selectedItem.representedObject;
    if(!key)return;
    if([key isEqual:@"free"]){
        if(r->demoHaveTarget)r->demoFreeCamera=r->demoOrbit.camera(r->terrain,r->demoLastTarget);
        else r->demoFreeCamera=r->demoOriginalCamera;
    }
    r->demoHaveTarget=false;r->demoTarget=key.UTF8String;
    if(!r->demoTarget.empty()&&r->demoTarget!="free"){
        r->demoOrbit.distance=std::clamp([r replayTargetRadius:r->demoTarget]*2.5f,6.f,360.f);
    }
    [self.window makeFirstResponder:self];
}
- (void)selectReplayCameraKey:(unsigned short)code {
    NSString* key=code==18||code==83?@"":code==20||code==85?@"free":@"local";
    [self refreshReplaySubjects];
    auto index=[replaySubjects indexOfItemWithRepresentedObject:key];
    if(index>=0)[self chooseReplaySubject:[replaySubjects itemAtIndex:index]];
}
#endif
- (void)dragReplayCamera:(NSEvent*)event {
    auto r=self.renderer;
    if(r->demoTarget=="free"){
        auto& c=r->demoFreeCamera;const auto forward=c.columns[2].xyz;
        const float yaw=std::atan2(forward.x,forward.z)+float(event.deltaX)*.007f;
        const float pitch=std::clamp(std::asin(std::clamp(float(forward.y),-1.f,1.f))-float(event.deltaY)*.007f,-1.54f,1.54f);
        auto eye=c.columns[3].xyz;
        c=bf::originalRigidInverse(bf::viewMatrix(eye,eye+bf::V3{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)}));
    }else if(!r->demoTarget.empty())r->demoOrbit.drag(event.deltaX,event.deltaY);
}
#if !TARGET_OS_IPHONE
- (void)refreshReplayBar {
    auto r=self.renderer;
    const auto seconds=(long long)r->demoSeconds;
    replayTime.stringValue=[NSString stringWithFormat:r->demoSeekTarget?@"Seeking %lld:%02lld":@"%lld:%02lld",seconds/60,seconds%60];
    replayPause.title=r->demoEnded?@"Finished":r->demoPaused?@"Resume":@"Pause";
    replayPause.enabled=!r->demoEnded&&!r->demoSeekTarget;
    replaySpeed.title=[NSString stringWithFormat:@"%u×",r->demoSpeed];
    replaySpeed.enabled=!r->demoEnded&&!r->demoSeekTarget;
    if(!r->demoError.empty())self.window.subtitle=[NSString stringWithUTF8String:r->demoError.c_str()];
    else if(r->demoEnded&&r->demoReader->incompleteTail)self.window.subtitle=@"Recording ended during its last frame";
    else if(r->demoLegacyDiverged)self.window.subtitle=@"Legacy replay · The simulated match has diverged from the recorded view.";
}
- (NSMenu*)replayRewindMenu {
    NSMenu* menu=[[NSMenu alloc] initWithTitle:@"Rewind"];
    for(int seconds:{10,20,30}){
        auto item=[menu addItemWithTitle:[NSString stringWithFormat:@"Back %d seconds",seconds]
                                  action:@selector(rewindMatchReplay:) keyEquivalent:@""];
        item.target=self;item.tag=seconds;
    }
    return menu;
}
- (void)chooseRewindDistance:(id)sender {
    if(!replayReturn||self.renderer->demoSeekTarget)return;
    NSPoint anchor=NSMakePoint(NSMidX(self.bounds),NSMidY(self.bounds));
    if([sender isKindOfClass:NSButton.class]&&!replayBar.hidden)
        anchor=[sender convertPoint:NSMakePoint(NSMinX([sender bounds]),NSMaxY([sender bounds])) toView:self];
    [[self replayRewindMenu] popUpMenuPositioningItem:nil atLocation:anchor inView:self];
}
- (void)rewindMatchReplay:(NSMenuItem*)sender { [self rewindReplayBy:sender.tag]; }
#endif
- (void)rewindReplayBy:(double)seconds {
    if(!replayReturn||self.renderer->demoSeekTarget)return;
    const double target=std::max(0.,self.renderer->demoSeconds-seconds);
    const bool paused=self.renderer->demoPaused;
    const auto subject=self.renderer->demoTarget;
    const auto orbit=self.renderer->demoOrbit;
    const auto freeCamera=self.renderer->demoFreeCamera;
    const auto file=replayFile;
    const auto speed=self.renderer->demoSpeed;
    const BOOL hidden=replayBar.hidden;
    [self closeMatchReplay:nil];
    try {
        [self playReplayFile:file];
        auto r=self.renderer;
        r->demoTarget=subject;r->demoOrbit=orbit;r->demoFreeCamera=freeCamera;
        r->demoSpeed=speed;replayBar.hidden=hidden;
        r->demoSeekTarget=target;r->demoPauseAfterSeek=paused;r->demoMuteAfterSeek=frontAuditMuted;
        r->vehicleMusic.pauseForReplay(true);
        if(r->vehicleAudio)r->vehicleAudio->setMenuMuted(true);
        [self refreshReplaySubjects];[self refreshReplayBar];
    }catch(const std::exception& e){self.window.subtitle=[NSString stringWithUTF8String:e.what()];}
}
- (void)pauseMatchReplay:(id)sender {
    auto r=self.renderer;if(r->demoEnded||r->demoSeekTarget)return;
    r->demoPaused=!r->demoPaused;r->vehicleMusic.pauseForReplay(r->demoPaused);r->demoPrevious=std::chrono::steady_clock::now();
    if(r->vehicleAudio){r->vehicleAudio->setMenuMuted(r->demoPaused||frontAuditMuted);r->vehicleAudio->enable(!r->demoPaused);}
    [self refreshReplayBar];[self.window makeFirstResponder:self];
}
- (void)stepReplaySpeed:(int)direction {
    auto r=self.renderer;
    if(!replayReturn||r->demoEnded||r->demoSeekTarget)return;
    r->demoSpeed=direction<0?std::max(1u,r->demoSpeed/2):std::min(4u,r->demoSpeed*2);
    [self refreshReplayBar];[self.window makeFirstResponder:self];
}
- (void)cycleReplaySpeed:(id)sender {
    auto r=self.renderer;
    if(!replayReturn||r->demoEnded||r->demoSeekTarget)return;
    r->demoSpeed=r->demoSpeed==4?1:r->demoSpeed*2;
    [self refreshReplayBar];[self.window makeFirstResponder:self];
}
- (void)toggleReplayControls:(id)sender {
    replayBar.hidden=!replayBar.hidden;
    [self.window makeFirstResponder:self];
}
#if !TARGET_OS_IPHONE
- (void)showReplayBar {
    replaySubjects=[[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    replaySubjects.target=self;replaySubjects.action=@selector(chooseReplaySubject:);
    [self refreshReplaySubjects];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(replayPopupOpening:)
        name:NSPopUpButtonWillPopUpNotification object:replaySubjects];
    replayPause=[NSButton buttonWithTitle:@"Pause" target:self action:@selector(pauseMatchReplay:)];
    replayTime=[NSTextField labelWithString:@"0:00"];
    replayTime.font=[NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium];
    NSButton* close=[NSButton buttonWithTitle:@"Close Replay" target:self action:@selector(closeMatchReplay:)];
    NSButton* rewind=[NSButton buttonWithTitle:@"Rewind…" target:self action:@selector(chooseRewindDistance:)];
    rewind.toolTip=@"Choose 10, 20 or 30 seconds (⌘←)";
    replaySpeed=[NSButton buttonWithTitle:@"1×" target:self action:@selector(cycleReplaySpeed:)];
    replaySpeed.toolTip=@"Change playback speed (← slower, → faster)";
    NSButton* hide=[NSButton buttonWithTitle:@"Hide Controls" target:self action:@selector(toggleReplayControls:)];
    hide.toolTip=@"Hide controls for recording. Press H to show them again.";
    replayBar=[NSStackView stackViewWithViews:@[rewind,replayPause,replaySpeed,replayTime,replaySubjects,hide,close]];
    replayBar.edgeInsets=NSEdgeInsetsMake(5,8,5,8);replayBar.wantsLayer=YES;
    replayBar.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    replayBar.layer.backgroundColor=[NSColor colorWithWhite:.12 alpha:.94].CGColor;replayBar.layer.cornerRadius=6;
    replayBar.translatesAutoresizingMaskIntoConstraints=NO;[self addSubview:replayBar];
    [NSLayoutConstraint activateConstraints:@[[replayBar.centerXAnchor constraintEqualToAnchor:self.centerXAnchor],
        [replayBar.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-9],
        [replaySubjects.widthAnchor constraintEqualToConstant:220]]];
    replayBar.toolTip=@"1: Recorded view. 2: Orbit your player. 3: Free camera. Space pauses. Drag to look or orbit. Scroll to zoom. WASD flies and Q/E changes height. Hold Shift to fly faster. H hides or shows controls.";
    __weak TerrainView* weak=self;
    replayRefresh=[NSTimer scheduledTimerWithTimeInterval:.25 repeats:YES block:^(NSTimer*){[weak refreshReplayBar];}];
}
#endif
- (void)closeMatchReplay:(id)sender {
    if(!replayReturn)return;
    [replayRefresh invalidate];replayRefresh=nil;
#if TARGET_OS_IPHONE
    [self removeReplayBar];
#else
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSPopUpButtonWillPopUpNotification object:replaySubjects];
    [replayBar removeFromSuperview];replayBar=nil;replaySubjects=nil;replayPause=nil;replaySpeed=nil;replayTime=nil;
#endif
    auto r=self.renderer;
    if(r->remoteBridge){r->remoteBridge->close(r->remoteGeneration);frontRemoteBridge.reset();}
    if(r->vehicleAudio)r->vehicleAudio->setMenuMuted(true);
    self.renderer=replayReturn;self.delegate=replayReturn;replayReturn=nil;replayFile.clear();
    hostedSpawnRandomState=replayPriorSeed;
    frontMenu=YES;self.sampleCount=self.renderer->worldSamples;
    self.window.title=replayPriorTitle;self.window.subtitle=@"";
    [self playFrontMusic:bf::FrontMusicTrack::Menu];[self refreshFront];[self updateCursorPresentation];
    [self.window makeFirstResponder:self];
}
- (void)playReplayFile:(const std::filesystem::path&)path {
    bf::demand([self canOpenReplay],"Return to the main menu before opening a match replay");
    auto reader=std::make_unique<bf::demo::Reader>(path);const auto h=reader->header;
    const auto mod=frontMods->activate(h.mod);
    auto files=std::make_shared<bf::Vfs>();
    std::optional<bf::net::NetworkJoinContent> remote;
    std::filesystem::path archive;
    if(h.remote){
        remote=bf::net::resolveNetworkJoinContent(*frontMods,{"",h.mod,""},*h.remote,h.rules,h.status);
        archive=remote->levelArchive;bf::net::mountNetworkJoinContent(*files,*remote);
    }else{
        for(const auto& a:mod.levelArchives())if(bf::canonical(a.stem().string())==bf::canonical(h.map)){archive=a;break;}
        bf::demand(!archive.empty(),"Install the recorded map and mod to watch this replay");
        mod.mountLevel(*files,archive);
    }
    auto terrain=bf::Terrain::load(*files,archive.stem().string());
#if TARGET_OS_IPHONE
    replayWeatherSeed=uint32_t(std::hash<std::string>{}(path.filename().string()));
    replayWeather=h.weather;
    struct SeedEnds{~SeedEnds(){replayWeatherSeed.reset();replayWeather.reset();}} seedEnds;
#endif
    auto r=loadMapRenderer(terrain,*files,archive,h.bots!=0,h.settings.cooperative||h.settings.versusAI,
        &mod,remote?nullptr:&h.settings,remote?&*remote:nullptr);
    r->levelAssetsOwner=files;r->demoReader=std::move(reader);r->demoSpeed=1;
    r->demoFreeBoost=([NSEvent modifierFlags]&NSEventModifierFlagShift)!=0;
    const uint32_t seed=hostedSpawnRandomState;
    try{
        if(remote){
            const auto generation=++frontServerGeneration;
            frontRemoteBridge=std::make_shared<bf::net::NetworkClientBridge143>(generation);
            // Recordings predate the profile handoff. All six retail rows
            // have identical receive timing, including the initial type 0.
            frontRemoteBridge->setConnectionType(generation,0);
            [self bindFrontRemoteLevel:r files:files content:*remote generation:generation loadPictures:{} mainPictures:{} menuRoute:bf::net::InternetJoinMenu::Restart];
            bf::demand(r->remoteLevel->loaded(),"Could not load the recorded online map");
            __weak TerrainView* weak=self;
            r->demoReceive=[weak,generation]{[weak applyFrontRemotePackets:generation forGameUpdate:YES];};
            r->spawnMenu.activate(true);
        }else{
            if(!h.playerName.empty())r->localPlayerName=h.playerName;
            r->wakeBotCount=h.bots;r->deploymentTeam=h.settings.team;hostedSpawnRandomState=h.seed;
            [r startDeploymentWithGroup:h.restartGroup];
        }
    }catch(...){hostedSpawnRandomState=seed;if(remote)frontRemoteBridge.reset();throw;}
    replayPriorSeed=seed;replayPriorTitle=self.window.title;replayFile=path;
    [self releaseMouseCapture];[self stopHostedTimer];if(frontMusic)frontMusic->stop();
    replayReturn=self.renderer;self.renderer=r;self.delegate=r;frontMenu=NO;self.sampleCount=r->worldSamples;
    self.window.title=[NSString stringWithFormat:@"OpenBF42 Replay — %s",h.map.c_str()];self.window.subtitle=@"";
    r->focused=true;r->demoPrevious=std::chrono::steady_clock::now();[r advanceReplay:0];
    [self showReplayBar];[self updateCursorPresentation];[self.window makeFirstResponder:self];
}
#if !TARGET_OS_IPHONE
- (void)openMatchReplay:(id)sender {
    if(![self canOpenReplay])return;
    NSOpenPanel* panel=[NSOpenPanel openPanel];panel.allowedFileTypes=@[@"obf42demo"];
    panel.directoryURL=[[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject URLByAppendingPathComponent:@"OpenBF42/Replays"];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if(response!=NSModalResponseOK)return;
        try{[self playReplayFile:std::filesystem::path(panel.URL.fileSystemRepresentation)];}
        catch(const std::exception& e){NSAlert* alert=[NSAlert new];alert.messageText=@"Unable to open match replay";
            alert.informativeText=[NSString stringWithUTF8String:e.what()];[alert beginSheetModalForWindow:self.window completionHandler:nil];}
    }];
}
#endif
