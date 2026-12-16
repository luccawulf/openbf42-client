// SPDX-License-Identifier: GPL-3.0-or-later
// Match replays on a touch screen (0.23.0). The recorder, the playback and the cameras are OpenBF42 build 248's
// (client_match_replay.inc, client_replay_controls.inc); this is their bar of buttons in UIKit. One finger turns
// the camera, two fingers zoom it, and a keyboard or a controller works too.
static void setReplayTitle(UIButton* button,NSString* title){
    if(!button||[button.configuration.title isEqualToString:title])return;
    UIButtonConfiguration* look=[button.configuration copy];look.title=title;button.configuration=look;
}
- (UIButton*)replayButton:(NSString*)title action:(SEL)action {
    UIButtonConfiguration* look=[UIButtonConfiguration grayButtonConfiguration];look.title=title;look.baseForegroundColor=UIColor.whiteColor;
    look.contentInsets=NSDirectionalEdgeInsetsMake(8,12,8,12);
    UIButton* button=[UIButton buttonWithConfiguration:look primaryAction:nil];
    button.titleLabel.lineBreakMode=NSLineBreakByTruncatingTail;
    [button setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    if(action)[button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return button;
}
- (BOOL)watchingReplay { return replayReturn!=nil; }
// The menu is at its first page, the intro over: a recording can be opened.
- (BOOL)readyForReplay { return [self canOpenReplay]&&frontPage==bf::RetailFrontPage::Home; }
- (void)skipIntroForReplay { if(frontIntroEnd)[self finishFrontIntro]; }
- (void)watchReplaySubject:(const std::string&)key {
    auto r=self.renderer;if(!replayReturn)return;
    if(key=="free"){
        if(r->demoHaveTarget)r->demoFreeCamera=r->demoOrbit.camera(r->terrain,r->demoLastTarget);
        else if(r->demoTarget!="free")r->demoFreeCamera=r->demoOriginalCamera;
    }
    r->demoHaveTarget=false;r->demoTarget=key;r->demoFreeKeys.clear();
    if(!key.empty()&&key!="free")r->demoOrbit.distance=std::clamp([r replayTargetRadius:key]*2.5f,6.f,360.f);
    [self refreshReplaySubjects];
}
// The camera button names what is watched.
- (void)refreshReplaySubjects {
    auto r=self.renderer;NSString* name=r->demoTarget.empty()?@"Recorded view":r->demoTarget=="free"?@"Free camera":nil;
    if(!name)for(const auto& [key,label]:[r replayTargets])if(key==r->demoTarget){name=[NSString stringWithUTF8String:label.c_str()];break;}
    setReplayTitle(replaySubjects,name.length?name:@"Camera");
}
// Made each time the menu opens: players come and go.
- (NSArray<UIMenuElement*>*)replaySubjectMenu {
    auto r=self.renderer;const std::string chosen=r->demoTarget;__weak TerrainView* weak=self;
    auto entry=[&](NSString* title,const std::string& key)->UIAction*{
        UIAction* action=[UIAction actionWithTitle:title image:nil identifier:nil handler:^(UIAction*){[weak watchReplaySubject:key];}];
        action.state=key==chosen?UIMenuElementStateOn:UIMenuElementStateOff;return action;
    };
    NSMutableArray<UIMenuElement*>* players=[NSMutableArray new];NSMutableArray<UIMenuElement*>* vehicles=[NSMutableArray new];
    for(const auto& [key,label]:[r replayTargets]){
        NSString* name=[NSString stringWithUTF8String:label.c_str()];
        [(key.front()=='v'?vehicles:players) addObject:entry(name.length?name:@"Unnamed player",key)];
    }
    return @[entry(@"Recorded view",""),entry(@"Free camera","free"),[UIMenu menuWithTitle:@"Players" children:players],[UIMenu menuWithTitle:@"Vehicles" children:vehicles]];
}
- (void)selectReplayCameraKey:(unsigned short)code { [self watchReplaySubject:code==18||code==83?"":code==20||code==85?"free":"local"]; }
- (void)nextReplayCamera { const auto& now=self.renderer->demoTarget;[self watchReplaySubject:now.empty()?"local":now=="free"?"":"free"]; }
- (void)refreshReplayBar {
    auto r=self.renderer;if(!r->demoReader)return;
    const auto seconds=(long long)r->demoSeconds;
    replayTime.text=[NSString stringWithFormat:r->demoSeekTarget?@"Seeking %lld:%02lld":@"%lld:%02lld",seconds/60,seconds%60];
    setReplayTitle(replayPause,r->demoEnded?@"Finished":r->demoPaused?@"Resume":@"Pause");
    setReplayTitle(replaySpeed,[NSString stringWithFormat:@"%u×",r->demoSpeed]);
    replayPause.enabled=replaySpeed.enabled=!r->demoEnded&&!r->demoSeekTarget;
    if(!r->demoError.empty())self.window.subtitle=[NSString stringWithUTF8String:r->demoError.c_str()];
    else if(r->demoEnded&&r->demoReader->incompleteTail)self.window.subtitle=@"Recording ended during its last frame";
    else if(r->demoLegacyDiverged)self.window.subtitle=@"Legacy replay · The simulated match has diverged from the recorded view.";
}
- (void)chooseRewindDistance:(id)sender { (void)sender;[self rewindReplayBy:10]; } // the keyboard's; the button has a menu
- (void)pinchReplay:(UIPinchGestureRecognizer*)pinch {
    if(!replayReturn||pinch.state!=UIGestureRecognizerStateChanged||pinch.scale<=0)return;
    auto r=self.renderer;const float amount=std::log(float(pinch.scale));pinch.scale=1;
    if(r->demoTarget=="free"){ // a pinch flies ahead or back
        auto& c=r->demoFreeCamera;c.columns[3].xyz+=c.columns[2].xyz*(amount*45);
        c.columns[3].y=std::max(float(c.columns[3].y),r->terrain.facetedCollisionSurfaceAt(c.columns[3].x,c.columns[3].z).height+.32f);
    }else if(!r->demoTarget.empty())r->demoOrbit.zoom(amount*10);
}
// A controller: the left stick flies the free camera, the triggers lower and raise it.
- (void)flyReplayX:(float)x y:(float)y down:(bool)down up:(bool)up fast:(bool)fast {
    auto r=self.renderer;if(!replayReturn)return;
    const std::pair<int,bool> keys[]={{13,y>.35f},{1,y<-.35f},{2,x>.35f},{0,x<-.35f},{12,down},{14,up}};
    for(const auto& [key,held]:keys){
        if(held){if(r->demoFreeKeys.insert(key).second)replayPadKeys.insert(key);}
        else if(replayPadKeys.erase(key))r->demoFreeKeys.erase(key);
    }
    if(fast!=replayPadFast){replayPadFast=fast;r->demoFreeBoost=fast;}
}
- (void)showReplayBar {
    __weak TerrainView* weak=self;
    UIButton* rewind=[self replayButton:@"Rewind" action:nil];NSMutableArray<UIMenuElement*>* distances=[NSMutableArray new];
    for(int seconds:{10,20,30})[distances addObject:[UIAction actionWithTitle:[NSString stringWithFormat:@"Back %d seconds",seconds] image:nil identifier:nil
        handler:^(UIAction*){[weak rewindReplayBy:seconds];}]];
    rewind.menu=[UIMenu menuWithChildren:distances];rewind.showsMenuAsPrimaryAction=YES;
    replayPause=[self replayButton:@"Pause" action:@selector(pauseMatchReplay:)];
    replaySpeed=[self replayButton:@"1×" action:@selector(cycleReplaySpeed:)];
    replayTime=[UILabel new];replayTime.text=@"0:00";replayTime.textColor=UIColor.whiteColor;
    replayTime.font=[UIFont monospacedDigitSystemFontOfSize:15 weight:UIFontWeightMedium];
    replaySubjects=[self replayButton:@"Recorded view" action:nil];
    replaySubjects.menu=[UIMenu menuWithChildren:@[[UIDeferredMenuElement elementWithUncachedProvider:^(void (^done)(NSArray<UIMenuElement*>*)){
        TerrainView* view=weak;done(view&&[view watchingReplay]?[view replaySubjectMenu]:@[]);}]]];
    replaySubjects.showsMenuAsPrimaryAction=YES;
    UIStackView* row=[[UIStackView alloc] initWithArrangedSubviews:@[rewind,replayPause,replaySpeed,replayTime,replaySubjects,
        [self replayButton:@"Hide" action:@selector(toggleReplayControls:)],[self replayButton:@"Close" action:@selector(closeMatchReplay:)]]];
    row.spacing=8;row.alignment=UIStackViewAlignmentCenter;row.translatesAutoresizingMaskIntoConstraints=NO;
    replayBar=[UIView new];replayBar.backgroundColor=[UIColor colorWithWhite:.1 alpha:.82];replayBar.layer.cornerRadius=10;
    replayBar.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;replayBar.translatesAutoresizingMaskIntoConstraints=NO;
    [replayBar addSubview:row];[self addSubview:replayBar];
    UILayoutGuide* safe=self.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [row.topAnchor constraintEqualToAnchor:replayBar.topAnchor constant:6],[row.bottomAnchor constraintEqualToAnchor:replayBar.bottomAnchor constant:-6],
        [row.leadingAnchor constraintEqualToAnchor:replayBar.leadingAnchor constant:8],[row.trailingAnchor constraintEqualToAnchor:replayBar.trailingAnchor constant:-8],
        [replayBar.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],[replayBar.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-8],
        [replayBar.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor constant:-16],[replaySubjects.widthAnchor constraintLessThanOrEqualToConstant:240]]];
    replayPinch=[[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pinchReplay:)];[self addGestureRecognizer:replayPinch];
    replayPadKeys.clear();replayPadFast=false;[self refreshReplaySubjects];
    replayRefresh=[NSTimer scheduledTimerWithTimeInterval:.25 repeats:YES block:^(NSTimer*){[weak refreshReplayBar];}];
    if(openbf42PointerCaptureChanged)openbf42PointerCaptureChanged(); // an iPad's pointer is let go for the buttons
    static bool told=false;if(!told){told=true;self.window.subtitle=@"Drag to turn the camera, pinch to zoom. Double-tap brings hidden controls back.";}
}
- (void)removeReplayBar {
    if(replayPinch)[self removeGestureRecognizer:replayPinch];
    [replayBar removeFromSuperview];replayBar=nil;replaySubjects=nil;replayPause=nil;replaySpeed=nil;replayTime=nil;replayPinch=nil;
}
// The list is the app's own (GameViewController), which hands the chosen file to openReplayFile.
- (void)openMatchReplay:(id)sender { (void)sender;if([self canOpenReplay])openbf42ShowMatchReplays(); }
- (void)openReplayFile:(const std::filesystem::path&)path {
    try{[self playReplayFile:path];}
    catch(const std::exception& e){
        NSAlert* alert=[NSAlert new];alert.messageText=@"Unable to open match replay";
        alert.informativeText=[NSString stringWithUTF8String:e.what()];[alert runModal];
    }
}
