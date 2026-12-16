// SPDX-License-Identifier: GPL-3.0-or-later
// One embedded copy, shared by the launch sheet and Game menu. Opening a
// recording or running a command-line audit never consumes the launch notice.
// Preview builds already used build 248 locally. A separate public counter
// lets those installations see the final release notes once, too.
static NSString* const changeLogKey=@"OpenBF42LastReleaseChangeLogBuild";
static NSString* const previewChangeLogKey=@"OpenBF42LastChangeLogBuild";
static constexpr const char* changeLogText=R"changes(Multiplayer
Other soldiers move more smoothly when server updates arrive unevenly.
Reduced camera shake when aiming on foot, sharing a tank, flying and taking off from carriers.
Improved jeep suspension and passenger views, and fixed cameras getting stuck after vehicle exits.
Reduced jumps when bailing out or opening a parachute.
Improved collision prediction around moving vehicles and removed stale ships sooner.
Fixed a first-join error after switching mods.

Match replays
Use Game → Record Matches to save online and co-op rounds, then Open Match Replay to watch them.
Press 1 for the recorded view, 2 to orbit a player or vehicle, or 3 for free flight. Hold Shift to fly faster.
Space pauses. Left and Right change speed. Command–Left rewinds 10, 20 or 30 seconds. H hides the controls.
Fixed disabled replay options, missing third-person bodies and close-up vehicle detail.

Installation
Use OpenBF42 Client → Import Games… to add supported games from their installed folders.

Game modes and bots
Play Capture the Flag online or host it locally on supported maps. Local CTF runs without bots.
Create Game now applies more co-op settings, including round time, spawn timing and friendly fire.
Adjust bot skill and CPU time on the second page of Create Game or under Custom in Instant Battle.
Bots make better use of vehicles and alternate exits. Scouts can spot for artillery and ship crews can use fixed stations.

HUD and sound
Restored turret direction on more tanks and steadied placed items.
Improved directional sound on headphones and restored missing impacts and explosions.
Restored friendly mine warnings, calls for help and teammate condition percentages for medics and engineers.

Graphics and performance
Fixed flooding after death in Berlin, ground discolouration and sharp lighting seams at night.
Added full-screen Game Mode support on compatible Macs.
Reduced the work needed to check nearby vehicles and update radar in busy rounds.

Desert Combat Neo
Requires the matching mod. Ejecting opens your parachute and costs health. Hold E for a normal exit.
Press X to switch the Harrier between flight and hover. The attitude indicator shows the current mode.
Added spoken altitude warnings and a tracking marker for locked aircraft.
Improved night vision, vehicle lights, airborne wrecks and fire effects.
Extended visibility, lowered moving clouds on Wake and improved boat waterlines, underwater sound and bubbles.
Fixed a return to the menu when wreckage appeared on aircraft radar.
The Coalition hangar on the updated El Alamein Night map can repair the F-117.)changes";

static bool shouldPresentChanges(NSInteger current, NSInteger previous, bool existingProfile){
    return current>previous && (previous>0||existingProfile);
}
- (void)dismissChangeLog:(id)sender {
    NSWindow* sheet=[sender window];
    [sheet.sheetParent endSheet:sheet];
}
- (NSPanel*)changeLogPanel:(NSInteger)build {
    const CGFloat width=std::max<CGFloat>(360,std::min<CGFloat>(600,self.window.contentView.bounds.size.width-32));
    const CGFloat height=std::max<CGFloat>(280,std::min<CGFloat>(570,self.window.contentView.bounds.size.height-38));
    NSPanel* panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,width,height)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
    panel.title=@"Change Log";panel.titleVisibility=NSWindowTitleHidden;panel.titlebarAppearsTransparent=YES;
    panel.releasedWhenClosed=NO;panel.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    panel.backgroundColor=[NSColor colorWithRed:.105 green:.122 blue:.106 alpha:1];
    auto gold=[NSColor colorWithRed:.92 green:.79 blue:.48 alpha:1];
    auto label=[&](NSString* text,NSRect rect,CGFloat size,NSColor* color){
        auto l=[NSTextField labelWithString:text];l.font=[NSFont systemFontOfSize:size weight:NSFontWeightSemibold];
        l.frame=rect;l.textColor=color;[panel.contentView addSubview:l];
    };
    label([NSString stringWithFormat:@"OPENBF42 CLIENT    /    BUILD %ld",(long)build],NSMakeRect(24,height-36,width-48,16),11,gold);
    label(@"What’s changed since build 215",NSMakeRect(23,height-74,width-46,34),width<450?18:24,NSColor.whiteColor);
    NSScrollView* scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,62,width,height-146)];
    scroll.drawsBackground=NO;scroll.hasVerticalScroller=YES;scroll.autohidesScrollers=NO;
    auto content=scroll.contentSize;
    NSTextView* body=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,content.width,content.height)];
    body.drawsBackground=NO;body.editable=NO;body.selectable=YES;body.verticallyResizable=YES;
    body.horizontallyResizable=NO;body.autoresizingMask=NSViewWidthSizable;
    body.minSize=content;body.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    body.textContainer.containerSize=NSMakeSize(content.width,CGFLOAT_MAX);body.textContainer.widthTracksTextView=YES;
    body.textContainerInset=NSMakeSize(19,6);
    bool heading=true;
    for(NSString* line in [[NSString stringWithUTF8String:changeLogText] componentsSeparatedByString:@"\n"]){
        if(!line.length){heading=true;continue;}
        auto style=[NSMutableParagraphStyle new];style.lineSpacing=2;style.paragraphSpacing=8;
        style.paragraphSpacingBefore=heading&&body.string.length?9:0;
        if(!heading){style.headIndent=17;style.tabStops=@[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:17 options:@{}]];}
        auto font=heading?[NSFont systemFontOfSize:16 weight:NSFontWeightSemibold]:[NSFont systemFontOfSize:14];
        auto text=[NSString stringWithFormat:@"%@%@\n",heading?@"":@"•\t",line];
        [body.textStorage appendAttributedString:[[NSAttributedString alloc] initWithString:text attributes:@{
            NSFontAttributeName:font,NSForegroundColorAttributeName:heading?gold:[NSColor colorWithWhite:.93 alpha:1],
            NSParagraphStyleAttributeName:style}]];
        heading=false;
    }
    scroll.documentView=body;[panel.contentView addSubview:scroll];
    [body.layoutManager ensureLayoutForTextContainer:body.textContainer];
    [body scrollPoint:NSZeroPoint];
    NSButton* done=[NSButton buttonWithTitle:@"Done" target:self action:@selector(dismissChangeLog:)];
    done.frame=NSMakeRect(width-115,15,96,32);done.keyEquivalent=@"\r";
    [panel.contentView addSubview:done];panel.initialFirstResponder=done;
    label(@"Reopen from Game → Change Log",NSMakeRect(24,22,width-147,17),11,[NSColor colorWithWhite:.72 alpha:1]);
    return panel;
}
- (void)showChangeLog:(id)sender {
    if(!self.window||self.window.attachedSheet)return;
    const NSInteger build=[NSBundle.mainBundle.infoDictionary[@"CFBundleVersion"] integerValue];
    auto sheet=[self changeLogPanel:build?build:248];
    const bool captured=self.renderer->mouseCaptured;
    if(captured)[self releaseMouseCapture];
    [self.window beginSheet:sheet completionHandler:^(NSModalResponse){
        if(captured)[self requestMouseCapture];
        [self updateCursorPresentation];
    }];
}
- (void)checkChangeLogForBuild:(NSInteger)build existingProfile:(BOOL)existing {
    NSInteger previous=[clientPreferences integerForKey:changeLogKey];
    if(build<=previous)return;
    if(shouldPresentChanges(build,previous,existing||[clientPreferences integerForKey:previewChangeLogKey]>0)){
        if(self.window.attachedSheet)return;
        [self showChangeLog:nil];
        if(!self.window.attachedSheet)return;
    }
    [clientPreferences setInteger:build forKey:changeLogKey];
}
- (void)auditChangeLog:(NSString*)output {
    bf::demand(![clientPreferences objectForKey:changeLogKey],"Expected an isolated audit domain");
    bf::demand(self.renderer->menuOnly&&!self.renderer->frontFrame,"Expected a menu awaiting its first frame");
    [self.renderer drawInMTKView:self];
    const NSInteger version=[NSBundle.mainBundle.infoDictionary[@"CFBundleVersion"] integerValue];
    const NSInteger build=version?version:248;
    [self checkChangeLogForBuild:build existingProfile:NO];
    bf::demand(!self.window.attachedSheet&&[clientPreferences integerForKey:changeLogKey]==build,"Fresh install gate failed");
    [clientPreferences removeObjectForKey:changeLogKey];
    [self checkChangeLogForBuild:build existingProfile:YES];
    NSWindow* sheet=self.window.attachedSheet;
    bf::demand(sheet&&[clientPreferences integerForKey:changeLogKey]==build,"Upgrade from a previous profile missed change log");
    NSView* v=sheet.contentView;[v layoutSubtreeIfNeeded];[v displayIfNeeded];
    NSScrollView* scroll=nil;
    for(NSView* sub in v.subviews)if([sub isKindOfClass:NSScrollView.class])scroll=(NSScrollView*)sub;
    auto* body=(NSTextView*)scroll.documentView;
    bf::demand([body.string containsString:@"Multiplayer"]&&[body.string containsString:@"aircraft radar"]&&
        body.frame.size.height>scroll.contentSize.height&&scroll.contentView.bounds.origin.y==0,"Log needs scrollable complete text at top");
    auto* bitmap=[v bitmapImageRepForCachingDisplayInRect:v.bounds];[v cacheDisplayInRect:v.bounds toBitmapImageRep:bitmap];
    bf::demand([[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:output atomically:YES],"Cannot capture change log");
    [self.window endSheet:sheet];
    auto drain=[]{[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.45]];};drain();
    [self checkChangeLogForBuild:build existingProfile:YES];[self checkChangeLogForBuild:build-1 existingProfile:YES];
    bf::demand(!self.window.attachedSheet&&[clientPreferences integerForKey:changeLogKey]==build,"Repeated or older launch showed update");
    NSMenu* menu=[self gameMenu];auto item=[menu itemWithTitle:@"Change Log…"];[menu update];
    bf::demand(item&&item.enabled&&item.target==self,"Missing Game menu action");
    [menu performActionForItemAtIndex:[menu indexOfItem:item]];
    bf::demand(self.window.attachedSheet!=nil,"Manual reopen failed");[self.window endSheet:self.window.attachedSheet];drain();
    [clientPreferences removeObjectForKey:changeLogKey];
    [clientPreferences setInteger:build forKey:previewChangeLogKey];
    [self checkChangeLogForBuild:build existingProfile:NO];
    bf::demand(self.window.attachedSheet!=nil,"The preview build suppressed the public notice");
    [self.window endSheet:self.window.attachedSheet];drain();
    [self checkChangeLogForBuild:build existingProfile:NO];
    bf::demand(!self.window.attachedSheet,"Public notice repeated after preview");
    [clientPreferences removeObjectForKey:previewChangeLogKey];
    [clientPreferences setInteger:build-1 forKey:changeLogKey];
    [self checkChangeLogForBuild:build existingProfile:NO];
    bf::demand(self.window.attachedSheet!=nil,"An existing installation missed the upgrade notice");
    [self.window endSheet:self.window.attachedSheet];drain();
    [self checkChangeLogForBuild:build+1 existingProfile:NO];bf::demand(self.window.attachedSheet!=nil,"Next update missed notice");
    [self.window endSheet:self.window.attachedSheet];drain();
    std::cout<<"PASS change log fresh / upgrade / repeated / downgrade / menu / same-number preview / next update\n";
}
