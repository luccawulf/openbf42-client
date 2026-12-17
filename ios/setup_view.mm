// SPDX-License-Identifier: GPL-3.0-or-later
#import "setup_view.h"
#import <CoreMotion/CoreMotion.h>
#import <GameController/GameController.h>

// From platform.h, which this file can't include.
void openbf42ApplyMetalHud();
// The app's Automatic graphics.
bool openbf42AutomaticGraphics();
void openbf42UseAutomaticGraphics(bool automatic);
// And the HD textures: docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
int openbf42LargestTextureSize();
bool openbf42RayTracedReflectionsAvailable(); // the Reflections row only where the GPU traces rays in hardware (0.19.0)
bool openbf42SteadyByDefault();
void openbf42TextureSets(bool* original,bool* hd);
void openbf42ApplyTextureSet();

@implementation SetupView {
    UILabel* statusLabel;
    UILabel* devicesLabel;
    NSMutableArray<UIButton*>* buttons; // tagged with their SetupAction
    UISegmentedControl* graphics;
    UISegmentedControl* resolutions;
    UISegmentedControl* rates;          // only on screens that can show 120 frames a second
    UIImageView* pictureView;
    UIView* shade;
    UISegmentedControl* speeds;
    UISegmentedControl* inversion;
    UISegmentedControl* stats;
    UISegmentedControl* shadows;
    UISegmentedControl* longShadows;
    UISegmentedControl* water;
    UISegmentedControl* reflections;    // only where the GPU traces rays in hardware (0.19.0)
    UISegmentedControl* clouds;
    UISegmentedControl* cloudSky;
    UISegmentedControl* cloudMaps;
    UISegmentedControl* weather;
    UISegmentedControl* risingSea;
    UISegmentedControl* timeOfDay;
    UISegmentedControl* lensFlare;
    UISegmentedControl* sunRays;
    UISegmentedControl* wetLook;
    UISegmentedControl* steady;
    UISegmentedControl* batterySaver;
    UISegmentedControl* touchControls;
    UISegmentedControl* spatialAudio;
    UISegmentedControl* mode;           // Automatic or Custom graphics
    UISegmentedControl* textureSet;     // Original or HD, outside Automatic
    UISegmentedControl* textureSize;    // 1K, 2K or Full, part of Automatic
    UISegmentedControl* rumble;         // Off or On, outside Automatic
    UISegmentedControl* gyro;           // Off, Controller or Device
    UISegmentedControl* gyroSpeed;      // Slow, Normal or Fast
    UISegmentedControl* gyroWhen;       // Always or While aiming
    UISegmentedControl* metalHud;       // Apple's Metal Performance HUD over the game
    UISegmentedControl* recordMatches;  // the next matches to the Replays folder (0.23.0)
}
static UIColor* khaki(){return [UIColor colorWithRed:.83 green:.74 blue:.47 alpha:1];}

- (UILabel*)labelWithText:(NSString*)text font:(UIFont*)font color:(UIColor*)color {
    UILabel* label=[UILabel new];label.text=text;label.font=font;label.textColor=color;label.numberOfLines=0;return label;
}
- (UIStackView*)columnWith:(NSArray<UIView*>*)views {
    UIStackView* column=[[UIStackView alloc] initWithArrangedSubviews:views];
    column.axis=UILayoutConstraintAxisVertical;column.spacing=10;return column;
}
- (UIButton*)buttonWithTitle:(NSString*)title action:(SetupAction)action {
    const BOOL play=action==SetupActionPlay;
    UIButtonConfiguration* look=play?[UIButtonConfiguration filledButtonConfiguration]:[UIButtonConfiguration grayButtonConfiguration];
    look.attributedTitle=[[NSAttributedString alloc] initWithString:title
        attributes:@{NSFontAttributeName:play?[UIFont boldSystemFontOfSize:24]:[UIFont systemFontOfSize:16 weight:UIFontWeightSemibold]}];
    look.baseForegroundColor=play?UIColor.blackColor:khaki();if(play)look.baseBackgroundColor=khaki();
    look.buttonSize=play?UIButtonConfigurationSizeLarge:UIButtonConfigurationSizeMedium;
    __weak SetupView* weakSelf=self;
    UIButton* button=[UIButton buttonWithConfiguration:look primaryAction:[UIAction actionWithHandler:^(UIAction* sent){
        SetupView* view=weakSelf;if(view.chosen)view.chosen(action,[sent.sender isKindOfClass:UIView.class]?sent.sender:view);
    }]];
    button.tag=action;[buttons addObject:button];return button;
}
- (UISegmentedControl*)choice:(NSArray<NSString*>*)items key:(NSString*)key fallback:(NSInteger)fallback {
    UISegmentedControl* control=[[UISegmentedControl alloc] initWithItems:items];
    NSNumber* saved=[NSUserDefaults.standardUserDefaults objectForKey:key];
    const NSInteger index=[saved isKindOfClass:NSNumber.class]?saved.integerValue:fallback;
    control.selectedSegmentIndex=index>=0&&index<NSInteger(items.count)?index:fallback;
    control.accessibilityIdentifier=key;
    [control addTarget:self action:@selector(save:) forControlEvents:UIControlEventValueChanged];return control;
}
- (void)save:(UISegmentedControl*)control {
    if(control==mode){ // Automatic puts back the device's values; Custom keeps what is shown
        openbf42UseAutomaticGraphics(control.selectedSegmentIndex==0);[self showSavedGraphics];return;
    }
    [NSUserDefaults.standardUserDefaults setInteger:control.selectedSegmentIndex forKey:control.accessibilityIdentifier];
    if(control==textureSet){openbf42ApplyTextureSet();return;} // content, not speed: Automatic stays
    if(control==gyro){[self refreshGyroChoices];return;}
    if(control==cloudSky||control==cloudMaps||control==weather||control==risingSea||control==timeOfDay||control==lensFlare||control==wetLook||control==steady)return; // the look, not speed: Automatic stays
    if(control==clouds)[self refreshCloudChoices];
    if(control==shadows)[self refreshShadowChoices];
    if(control==metalHud){openbf42ApplyMetalHud();return;}
    if(control==graphics||control==resolutions||control==rates||control==shadows||control==longShadows||control==water||control==reflections||control==clouds||control==textureSize||control==sunRays){
        openbf42UseAutomaticGraphics(false);mode.selectedSegmentIndex=1;
    }
}
- (void)showSavedGraphics {
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;
    for(UISegmentedControl* control in @[graphics,resolutions,shadows,water,clouds])
        control.selectedSegmentIndex=[defaults integerForKey:control.accessibilityIdentifier];
    if(rates)rates.selectedSegmentIndex=[defaults integerForKey:rates.accessibilityIdentifier];
    textureSize.selectedSegmentIndex=[defaults integerForKey:textureSize.accessibilityIdentifier];
    mode.selectedSegmentIndex=openbf42AutomaticGraphics()?0:1;
    [self refreshTextureChoices];[self refreshCloudChoices];[self refreshShadowChoices];
}
// Long shadows only matter with shadows on.
- (void)refreshShadowChoices { longShadows.enabled=shadows.selectedSegmentIndex==1; }
// The sky and the maps the volumetric clouds come to only matter with Volumetric.
- (void)refreshCloudChoices { cloudSky.enabled=cloudMaps.enabled=clouds.selectedSegmentIndex==1; }
// A sensor nothing connected has is greyed out, and so are speed and timing while gyro is off.
- (void)refreshGyroChoices {
    BOOL controllerSensor=NO;for(GCController* controller in GCController.controllers)if(controller.motion)controllerSensor=YES;
#if TARGET_OS_VISION
    static const BOOL deviceSensor=NO; // no gyro aiming on the headset
#else
    static const BOOL deviceSensor=[[CMMotionManager new] isDeviceMotionAvailable];
#endif
    [gyro setEnabled:controllerSensor||gyro.selectedSegmentIndex==1 forSegmentAtIndex:1]; // a saved choice stays visible
    [gyro setEnabled:deviceSensor forSegmentAtIndex:2];
    gyroSpeed.enabled=gyroWhen.enabled=gyro.selectedSegmentIndex!=0;
}
// A set that isn't on the device is greyed out, and so are sizes the device can't hold. The game
// falls back to whichever set exists, so that is the one shown.
- (void)refreshTextureChoices {
    bool original=false,hd=false;openbf42TextureSets(&original,&hd);
    [textureSet setEnabled:original forSegmentAtIndex:0];[textureSet setEnabled:hd forSegmentAtIndex:1];
    NSInteger set=[NSUserDefaults.standardUserDefaults integerForKey:textureSet.accessibilityIdentifier]==1?1:0;
    if(set==1&&!hd)set=0;
    if(set==0&&!original&&hd)set=1;
    textureSet.selectedSegmentIndex=set;
    const NSInteger largest=openbf42LargestTextureSize();
    for(NSInteger size=0;size<3;++size)[textureSize setEnabled:size<=largest forSegmentAtIndex:size];
    if(textureSize.selectedSegmentIndex>largest)textureSize.selectedSegmentIndex=largest;
}
- (UIView*)setting:(NSString*)name control:(UISegmentedControl*)control {
    control.accessibilityLabel=name;
    UIStackView* setting=[self columnWith:@[[self labelWithText:name font:[UIFont systemFontOfSize:13 weight:UIFontWeightMedium] color:UIColor.lightGrayColor],control]];
    setting.spacing=4;return setting;
}
- (instancetype)initWithFrame:(CGRect)frame {
    self=[super initWithFrame:frame];if(!self)return nil;
    self.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;
    self.backgroundColor=[UIColor colorWithRed:.07 green:.08 blue:.06 alpha:1];
    pictureView=[[UIImageView alloc] initWithFrame:self.bounds];pictureView.contentMode=UIViewContentModeScaleAspectFill;pictureView.clipsToBounds=YES;
    shade=[[UIView alloc] initWithFrame:self.bounds];shade.backgroundColor=[UIColor colorWithWhite:0 alpha:.62];shade.hidden=YES;
    for(UIView* view in @[pictureView,shade]){view.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;[self addSubview:view];}
    buttons=[NSMutableArray new];
    statusLabel=[self labelWithText:@"" font:[UIFont systemFontOfSize:15] color:UIColor.whiteColor];
    devicesLabel=[self labelWithText:@"" font:[UIFont systemFontOfSize:13] color:UIColor.lightGrayColor];
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults; // before 0.6 there were only low and high
    if(![defaults objectForKey:@"iosGraphicsQuality"]&&[defaults objectForKey:@"iosGraphics"])
        [defaults setInteger:[defaults integerForKey:@"iosGraphics"]==0?0:2 forKey:@"iosGraphicsQuality"];
    mode=[self choice:@[@"Automatic",@"Custom"] key:@"iosSettingsMode" fallback:0];
    graphics=[self choice:@[@"Low",@"Medium",@"High"] key:@"iosGraphicsQuality" fallback:2];
    resolutions=[self choice:@[@"50%",@"75%",@"100%"] key:@"iosResolution" fallback:2];
#if !TARGET_OS_VISION // the headset runs at 90, with no choice
    if(UIScreen.mainScreen.maximumFramesPerSecond>=120)rates=[self choice:@[@"60 fps",@"120 fps"] key:@"iosFrameRate" fallback:0];
#endif
    speeds=[self choice:@[@"Slow",@"Normal",@"Fast",@"Fastest"] key:@"iosLookSpeed" fallback:1];
    inversion=[self choice:@[@"Normal",@"Inverted"] key:@"iosInvertLook" fallback:0];
    shadows=[self choice:@[@"Off",@"On"] key:@"iosShadows" fallback:1];
    longShadows=[self choice:@[@"Off",@"On"] key:@"iosLongShadows" fallback:0];
    water=[self choice:@[@"Original",@"Enhanced"] key:@"iosWater" fallback:0];
    if(openbf42RayTracedReflectionsAvailable())reflections=[self choice:@[@"Sky",@"Ray-traced"] key:@"iosReflections" fallback:0];
    clouds=[self choice:@[@"Original",@"Volumetric",@"Off"] key:@"iosClouds" fallback:0]; // saved 0, 1, 2: Off came later (0.15.0)
    cloudSky=[self choice:@[@"Painted",@"Clean"] key:@"iosCloudSky" fallback:0];
    cloudMaps=[self choice:@[@"Cloud maps",@"Every map"] key:@"iosCloudMaps" fallback:0];
    weather=[self choice:@[@"Clear",@"Rain",@"Storm",@"Random",@"Changing",@"Snow"] key:@"iosWeather" fallback:0]; // saved 0-5: the last two came in 0.24.0
    weather.apportionsSegmentWidthsByContent=YES; // six names on a phone
    risingSea=[self choice:@[@"Off",@"On"] key:@"iosRisingSea" fallback:1];
    timeOfDay=[self choice:@[@"Day",@"Dawn",@"Random",@"Dusk"] key:@"iosTimeOfDay" fallback:0]; // saved 0-3: Dusk came last (0.18.0)
    lensFlare=[self choice:@[@"Off",@"On"] key:@"iosLensFlare" fallback:1];
    sunRays=[self choice:@[@"Off",@"On"] key:@"iosSunRays" fallback:1];
    wetLook=[self choice:@[@"Off",@"On"] key:@"iosWetLook" fallback:1];
    steady=[self choice:@[@"Off",@"On"] key:@"iosSteady" fallback:openbf42SteadyByDefault()?1:0];
    batterySaver=[self choice:@[@"Off",@"On"] key:@"iosBatterySaver" fallback:0];
    textureSet=[self choice:@[@"Original",@"HD"] key:@"iosTextureSet" fallback:0];
    textureSize=[self choice:@[@"1K",@"2K",@"Full"] key:@"iosTextureSize" fallback:openbf42LargestTextureSize()];
    stats=[self choice:@[@"Hide",@"Show"] key:@"iosStats" fallback:0];
    rumble=[self choice:@[@"Off",@"On"] key:@"iosRumble" fallback:1];
    gyro=[self choice:@[@"Off",@"Controller",@"Device"] key:@"iosGyro" fallback:0];
    gyroSpeed=[self choice:@[@"Slow",@"Normal",@"Fast"] key:@"iosGyroSpeed" fallback:1];
    gyroWhen=[self choice:@[@"Always",@"While aiming"] key:@"iosGyroWhen" fallback:0];
    metalHud=[self choice:@[@"Off",@"On"] key:@"iosMetalHud" fallback:0];
    recordMatches=[self choice:@[@"Off",@"On"] key:@"OpenBF42RecordMatches" fallback:0]; // the Mac client's own key
    touchControls=[self choice:@[@"Automatic",@"On",@"Off"] key:@"iosTouchControls" fallback:0];
    spatialAudio=[self choice:@[@"Off",@"On"] key:@"iosSpatialAudio" fallback:0];
    NSString* version=[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"]?:@"";
    NSString* client=[NSBundle.mainBundle objectForInfoDictionaryKey:@"OpenBF42ClientBuild"]?:@"";
    UIStackView* left=[self columnWith:@[
        [self labelWithText:@"OpenBF42" font:[UIFont boldSystemFontOfSize:32] color:khaki()],statusLabel,
        [self buttonWithTitle:@"Play" action:SetupActionPlay],
        [self buttonWithTitle:@"Add game files or a mod…" action:SetupActionAdd],
        [self buttonWithTitle:@"Installed mods…" action:SetupActionMods],
        [self buttonWithTitle:@"Match replays…" action:SetupActionMatchReplays],
        [self buttonWithTitle:@"Controller buttons…" action:SetupActionControllerButtons],
        [self buttonWithTitle:@"Multiplayer CD keys…" action:SetupActionKeys],
        [self buttonWithTitle:@"Master server address…" action:SetupActionMaster],
        [self buttonWithTitle:@"Share logs…" action:SetupActionLogs],
        [self buttonWithTitle:@"Credits and licences…" action:SetupActionCredits]]];
#if TARGET_OS_VISION
    // Replay Table (0.22.0): BattleView recordings as a model battlefield, before a game starts.
    [left insertArrangedSubview:[self buttonWithTitle:@"Replays…" action:SetupActionReplays] atIndex:3];
#endif
    NSMutableArray<UIView*>* settings=[NSMutableArray arrayWithObjects:[self setting:@"Settings" control:mode],[self setting:@"Graphics" control:graphics],[self setting:@"Resolution" control:resolutions],nil];
    if(rates)[settings addObject:[self setting:@"Frame rate" control:rates]];
    [settings addObject:[self setting:@"Hold 60 fps (lowers the resolution when it has to)" control:steady]];
    [settings addObject:[self setting:@"Shadows" control:shadows]];
    [settings addObject:[self setting:@"Long shadows (planes overhead too)" control:longShadows]];
    [settings addObject:[self setting:@"Water (from the next map)" control:water]];
    if(reflections)[settings addObject:[self setting:@"Reflections, with Enhanced water (from the next map)" control:reflections]];
    [settings addObject:[self setting:@"Clouds (from the next map)" control:clouds]];
    [settings addObject:[self setting:@"Volumetric sky" control:cloudSky]];
    [settings addObject:[self setting:@"Volumetric clouds on" control:cloudMaps]];
    [settings addObject:[self setting:@"Weather (from the next map)" control:weather]];
    [settings addObject:[self setting:@"Rising sea in storms (your own games)" control:risingSea]];
    [settings addObject:[self setting:@"Time of day (from the next map)" control:timeOfDay]];
    [settings addObject:[self setting:@"Lens flare" control:lensFlare]];
    [settings addObject:[self setting:@"Sun rays" control:sunRays]];
    [settings addObject:[self setting:@"Wet look in rain" control:wetLook]];
    [settings addObject:[self setting:@"Textures (from the next map)" control:textureSet]];
    [settings addObject:[self setting:@"Texture size (from the next map)" control:textureSize]];
    [self refreshTextureChoices];[self refreshCloudChoices];[self refreshShadowChoices];
    [settings addObjectsFromArray:@[
        [self setting:@"Record matches (from the next match)" control:recordMatches],[self setting:@"Touch controls" control:touchControls],[self setting:@"AirPods spatial audio (turns with your head)" control:spatialAudio],[self setting:@"Rumble" control:rumble],
        [self setting:@"Gyro aiming" control:gyro],[self setting:@"Gyro speed" control:gyroSpeed],[self setting:@"Gyro" control:gyroWhen],
        [self setting:@"Controller look speed" control:speeds],[self setting:@"Controller look up and down" control:inversion],
        [self setting:@"Battery saver (30 fps; also in Low Power Mode)" control:batterySaver],[self setting:@"Performance numbers" control:stats],[self setting:@"Metal HUD" control:metalHud],devicesLabel,
        [self labelWithText:[NSString stringWithFormat:@"Version %@, from OpenBF42 Client build %@. Unofficial fan project, not affiliated with EA. Uses your own game files. Weather and its sounds by ZaliaS (Battlefield 1943 Reborn), with his permission.",version,client]
            font:[UIFont systemFontOfSize:12] color:UIColor.lightGrayColor]]];
    UIStackView* right=[self columnWith:settings];
    UIStackView* columns=[[UIStackView alloc] initWithArrangedSubviews:@[left,right]];
    columns.distribution=UIStackViewDistributionFillEqually;columns.alignment=UIStackViewAlignmentTop;columns.spacing=32;
    columns.translatesAutoresizingMaskIntoConstraints=NO;
    // Small screens scroll; on larger ones the columns sit in the middle.
    UIScrollView* scroll=[UIScrollView new];scroll.translatesAutoresizingMaskIntoConstraints=NO;scroll.alwaysBounceVertical=NO;
    UIView* page=[UIView new];page.translatesAutoresizingMaskIntoConstraints=NO;
    [page addSubview:columns];[scroll addSubview:page];[self addSubview:scroll];
    UILayoutGuide* safe=self.safeAreaLayoutGuide;
    NSLayoutConstraint* wide=[columns.widthAnchor constraintEqualToConstant:860];wide.priority=UILayoutPriorityRequired-1;
    NSLayoutConstraint* noTaller=[page.heightAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.heightAnchor];noTaller.priority=UILayoutPriorityDefaultLow;
    [NSLayoutConstraint activateConstraints:@[wide,noTaller,
        [scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],[scroll.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
        [scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],[scroll.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        [page.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor],[page.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor],
        [page.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor],[page.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor],
        [page.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor],
        [page.heightAnchor constraintGreaterThanOrEqualToAnchor:scroll.frameLayoutGuide.heightAnchor],
        [columns.centerXAnchor constraintEqualToAnchor:page.centerXAnchor],[columns.centerYAnchor constraintEqualToAnchor:page.centerYAnchor],
        [columns.topAnchor constraintGreaterThanOrEqualToAnchor:page.topAnchor constant:12],
        [columns.bottomAnchor constraintLessThanOrEqualToAnchor:page.bottomAnchor constant:-12],
        [columns.widthAnchor constraintLessThanOrEqualToAnchor:page.widthAnchor constant:-24]]];
    return self;
}
- (void)refreshButtons {
    for(UIButton* button in buttons)
        button.enabled=button.tag==SetupActionLogs||(!_busy&&(_canPlay||button.tag!=SetupActionPlay));
}
- (void)setCanPlay:(BOOL)canPlay { _canPlay=canPlay;[self refreshButtons]; }
- (void)setBusy:(BOOL)busy { _busy=busy;[self refreshButtons]; }
- (NSString*)status { return statusLabel.text; }
- (void)setStatus:(NSString*)status { statusLabel.text=status; }
- (NSString*)devices { return devicesLabel.text; }
- (void)setDevices:(NSString*)devices { devicesLabel.text=devices; }
- (UIImage*)picture { return pictureView.image; }
- (void)setPicture:(UIImage*)picture { pictureView.image=picture;shade.hidden=picture==nil; }
- (BOOL)showStats { return stats.selectedSegmentIndex==1; }
- (BOOL)invertLook { return inversion.selectedSegmentIndex==1; }
- (float)lookSpeed { const float choices[]={.6f,1.f,1.5f,2.2f};return choices[speeds.selectedSegmentIndex]; }
@end
