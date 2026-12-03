// SPDX-License-Identifier: GPL-3.0-or-later
// OpenBF42 on iPhone and iPad: hosts the shared Mac view (src/viewer.mm) and
// turns keyboard, mouse, controller and touch into the events it expects.
#include "../src/viewer.mm"
#import "desktop_input_reader.h"
#import "game_importer.h"
#include "held_sources.hpp"
#include "play_input.hpp"
#import <AVFoundation/AVFoundation.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <mach/mach.h>
#include <os/proc.h>
#include <pthread.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <atomic>
#include <exception>

std::array<uint32_t,2> openbf42DisplayPixels{1334,750};

@implementation OpenBF42Sound { AVAudioPlayer* player; }
- (instancetype)initWithContentsOfURL:(NSURL*)url byReference:(BOOL)byReference {
    (void)byReference;self=[super init];if(!self)return nil;
    player=[[AVAudioPlayer alloc] initWithContentsOfURL:url error:nil];
    return player?self:nil;
}
- (BOOL)play { return [player play]; }
- (void)stop { [player stop]; }
- (void)setVolume:(float)volume { player.volume=volume; }
- (float)volume { return player.volume; }
- (BOOL)playing { return player.playing; }
- (NSTimeInterval)currentTime { return player.currentTime; }
@end

static std::atomic<uint64_t> gpuMicroseconds{0},gpuFrames{0};
void openbf42GpuFrame(double seconds){gpuMicroseconds+=uint64_t(std::max(0.,seconds)*1e6);++gpuFrames;}
static double megabytes(uint64_t bytes){return double(bytes)/(1024*1024);}
static uint64_t footprintBytes(){
    task_vm_info_data_t info{};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    if(task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count)!=KERN_SUCCESS)return 0;
    return info.phys_footprint;
}
static void logMemory(const char* stage){
    std::cout<<"[memory] "<<stage<<": app "<<int(megabytes(footprintBytes()))<<" MB, "
        <<int(megabytes(os_proc_available_memory()))<<" MB left before the iOS limit"<<std::endl;
}
static NSURL* documentsURL(){
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
}
static std::filesystem::path gameDataPath(){
    return std::filesystem::path(documentsURL().fileSystemRepresentation)/"Data";
}

// AppKit declares these for the Mac; the shared view implements them.
@interface TerrainView (Events)
- (void)keyDown:(NSEvent*)event;
- (void)keyUp:(NSEvent*)event;
- (void)flagsChanged:(NSEvent*)event;
- (void)mouseDown:(NSEvent*)event;
- (void)mouseUp:(NSEvent*)event;
- (void)mouseMoved:(NSEvent*)event;
- (void)mouseDragged:(NSEvent*)event;
- (void)scrollWheel:(NSEvent*)event;
- (BOOL)isFirstPerson;
@end

// The shared view plus delivery of synthesized events. Pointer locations are y up.
@interface GameView : TerrainView
@property(nonatomic) double drawableWait;
- (BOOL)wantsText;
- (BOOL)wantsPointer;
- (void)sendKey:(unsigned short)code down:(BOOL)down text:(NSString*)text plain:(NSString*)plain modifiers:(NSUInteger)modifiers;
- (void)movePointer:(CGVector)delta dragging:(BOOL)dragging;
- (void)placePointer:(CGPoint)point dragging:(BOOL)dragging;
- (void)sendButton:(int)button down:(BOOL)down;
- (void)sendWheel:(int)notches;
- (void)sendLook:(CGVector)delta dragging:(BOOL)dragging;
- (void)suspendSound;
- (void)resumeSound;
@end
@implementation GameView { int waitDepth;CFTimeInterval lastClick;CGPoint lastClickPoint;NSInteger clicks;bf::ios::WholeSteps onlineSteps;int resumeTrack; }
// MTKView blocks here when no drawable is free. The depth guard avoids counting nested calls twice.
- (MTLRenderPassDescriptor*)currentRenderPassDescriptor {
    const CFTimeInterval from=CACurrentMediaTime();++waitDepth;
    MTLRenderPassDescriptor* pass=[super currentRenderPassDescriptor];
    if(--waitDepth==0)self.drawableWait+=CACurrentMediaTime()-from;
    return pass;
}
- (id<CAMetalDrawable>)currentDrawable {
    const CFTimeInterval from=CACurrentMediaTime();++waitDepth;
    id<CAMetalDrawable> drawable=[super currentDrawable];
    if(--waitDepth==0)self.drawableWait+=CACurrentMediaTime()-from;
    return drawable;
}
// The loading screen draws many frames inside one call, so free each drawable at once.
- (void)draw { @autoreleasepool { [super draw]; } }
- (BOOL)wantsText { return self.renderer&&((frontMenu&&frontEditing)||self.renderer->ingameChat.active()); }
- (BOOL)wantsPointer { return self.renderer&&!self.renderer->mouseCaptured; }
- (void)deliver:(OpenBF42Event*)event with:(void (^)(void))handler { NSApp.currentEvent=event;handler();NSApp.currentEvent=nil; }
- (void)sendKey:(unsigned short)code down:(BOOL)down text:(NSString*)text plain:(NSString*)plain modifiers:(NSUInteger)modifiers {
    OpenBF42Event* event=[OpenBF42Event new];event.keyCode=code;event.modifierFlags=modifiers;event.keyIsDown=down;
    event.characters=text;event.charactersIgnoringModifiers=plain;
    const bool modifier=code==56||code==60||code==59||code==62||code==58||code==61||code==57;
    event.type=modifier?NSEventTypeFlagsChanged:down?NSEventTypeKeyDown:NSEventTypeKeyUp;
    [self deliver:event with:^{if(modifier)[self flagsChanged:event];else if(down)[self keyDown:event];else [self keyUp:event];}];
}
- (OpenBF42Event*)pointerEvent:(NSUInteger)type {
    OpenBF42Event* event=[OpenBF42Event new];event.type=type;event.locationInWindow=openbf42PointerLocation;return event;
}
- (void)placePointer:(CGPoint)point dragging:(BOOL)dragging {
    const CGSize size=self.bounds.size;
    openbf42PointerLocation=CGPointMake(std::clamp(point.x,CGFloat(0),size.width-1),std::clamp(point.y,CGFloat(1),size.height));
    OpenBF42Event* event=[self pointerEvent:NSEventTypeMouseMoved];
    [self deliver:event with:^{if(dragging)[self mouseDragged:event];else [self mouseMoved:event];}];
    [self updateCursorPresentation];
}
- (void)movePointer:(CGVector)delta dragging:(BOOL)dragging {
    if(openbf42PointerLocation.x<0)openbf42PointerLocation=CGPointMake(self.bounds.size.width/2,self.bounds.size.height/2);
    [self placePointer:CGPointMake(openbf42PointerLocation.x+delta.dx,openbf42PointerLocation.y-delta.dy) dragging:dragging];
}
- (void)sendLook:(CGVector)delta dragging:(BOOL)dragging {
    if(self.renderer->remoteWorld){const auto [x,y]=onlineSteps.take(float(delta.dx),float(delta.dy));delta=CGVectorMake(x,y);if(x==0&&y==0)return;}
    OpenBF42Event* event=[self pointerEvent:NSEventTypeMouseMoved];event.deltaX=delta.dx;event.deltaY=delta.dy;
    [self deliver:event with:^{if(dragging)[self mouseDragged:event];else [self mouseMoved:event];}];
}
- (void)sendButton:(int)button down:(BOOL)down {
    OpenBF42Event* event=[self pointerEvent:down?NSEventTypeLeftMouseDown:NSEventTypeLeftMouseUp];event.buttonNumber=button;
    if(down&&button==0){
        const CFTimeInterval now=CACurrentMediaTime();
        const bool again=now-lastClick<.4&&std::hypot(lastClickPoint.x-openbf42PointerLocation.x,lastClickPoint.y-openbf42PointerLocation.y)<10;
        clicks=again?clicks+1:1;lastClick=now;lastClickPoint=openbf42PointerLocation;
    }
    event.clickCount=clicks;
    [self deliver:event with:^{if(down)[self mouseDown:event];else [self mouseUp:event];}];
}
- (void)sendWheel:(int)notches {
    OpenBF42Event* event=[self pointerEvent:0];event.scrollingDeltaY=notches;
    [self deliver:event with:^{[self scrollWheel:event];}];
}
// iOS stops audio when the app leaves the screen, so stop cleanly and start again on return.
- (void)suspendSound {
    Renderer* world=self.renderer->frontBackdrop?self.renderer->frontBackdrop:self.renderer;
    if(world->vehicleAudio)try{world->vehicleAudio->enable(false);}catch(const std::exception& e){std::cerr<<"Audio pause: "<<e.what()<<std::endl;}
    resumeTrack=0;
    if(frontMusic){
        for(int track=1;track<=7;++track)if(frontMusic->playing(static_cast<bf::FrontMusicTrack>(track)))resumeTrack=track;
        frontMusic->stop();
    }
}
- (void)resumeSound {
    NSError* error=nil;if(![AVAudioSession.sharedInstance setActive:YES error:&error])std::cerr<<"Audio session: "<<error.localizedDescription.UTF8String<<std::endl;
    if(!frontMusic||!resumeTrack)return;
    const auto track=static_cast<bf::FrontMusicTrack>(resumeTrack);resumeTrack=0;
    if(track==bf::FrontMusicTrack::Level){if(!self.renderer->levelMusic.empty())frontMusic->playLevel(self.renderer->levelMusic);}
    else [self playFrontMusic:track];
}
@end

@interface GameViewController : UIViewController<UIDocumentPickerDelegate>
- (void)setActiveState:(BOOL)active;
@end

@implementation GameViewController {
    GameView* gameView;
    UIView* setupView;
    UILabel* status;
    UILabel* stats;
    UIButton* playButton;
    UIButton* addButton;
    UISegmentedControl* graphicsChoice;
    UISegmentedControl* resolutionChoice;
    UISegmentedControl* statsChoice;
    CADisplayLink* link;
    DesktopInputReader* input;
    bf::ios::HeldSources held;      // 0 keyboard and mouse, 1 controller; mouse buttons are 1000 and 1001
    bf::ios::KeyRouter router;
    std::vector<std::function<void()>> pending;
    std::set<std::string> padHeld;
    std::set<unsigned short> padDown;
    bool mouseLeft,mouseRight,padFire,padAltFire,inTick,importing,touchDown;
    bf::ios::TapKeeper taps;
    bf::ios::TapOrHold menuButton;
    bool modal;
    NSUInteger modifiers;
    CFTimeInterval lastTick,lastPoll,windowStart;
    unsigned windowFrames,windowMoves;
    double windowWorst,windowBusy;
    float resolution;
    NSString* shownDetail;
}
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (BOOL)canBecomeFirstResponder { return YES; }
// Locked the whole time the game is open; in menus the game draws its own pointer.
- (BOOL)prefersPointerLocked { return gameView!=nil&&link!=nil&&!self.presentedViewController; }
- (BOOL)pointerLocked { return self.view.window.windowScene.pointerLockState.isLocked; }
// An iPhone may have no system pointer to lock, so raw movement drives the menus there.
- (BOOL)rawPointer { return [self pointerLocked]||UIDevice.currentDevice.userInterfaceIdiom==UIUserInterfaceIdiomPhone; }

#pragma mark Setup screen

- (UILabel*)labelWithText:(NSString*)text size:(CGFloat)size {
    UILabel* label=[UILabel new];label.text=text;label.textColor=UIColor.whiteColor;label.numberOfLines=0;
    label.font=[UIFont systemFontOfSize:size];return label;
}
- (UISegmentedControl*)choice:(NSArray<NSString*>*)items key:(NSString*)key fallback:(NSInteger)fallback {
    UISegmentedControl* control=[[UISegmentedControl alloc] initWithItems:items];
    NSNumber* saved=[NSUserDefaults.standardUserDefaults objectForKey:key];
    control.selectedSegmentIndex=saved&&saved.integerValue<NSInteger(items.count)?saved.integerValue:fallback;
    control.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;return control;
}
- (UIButton*)buttonWithTitle:(NSString*)title size:(CGFloat)size action:(SEL)action {
    UIButton* button=[UIButton buttonWithType:UIButtonTypeSystem];[button setTitle:title forState:UIControlStateNormal];
    button.titleLabel.font=[UIFont boldSystemFontOfSize:size];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];return button;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor=UIColor.blackColor;
    openbf42CleanImports(gameDataPath());
    graphicsChoice=[self choice:@[@"Low graphics",@"High graphics"] key:@"iosGraphics" fallback:1];
    resolutionChoice=[self choice:@[@"50% resolution",@"75%",@"100%"] key:@"iosResolution" fallback:2];
    statsChoice=[self choice:@[@"Hide stats",@"Show stats"] key:@"iosStats" fallback:0];
    status=[self labelWithText:@"" size:15];
    playButton=[self buttonWithTitle:@"Play" size:26 action:@selector(play)];
    addButton=[self buttonWithTitle:@"Add game files or a mod…" size:17 action:@selector(pickFolder)];
    UIButton* keysButton=[self buttonWithTitle:@"Multiplayer CD keys…" size:17 action:@selector(editKeys)];
    UIStackView* stack=[[UIStackView alloc] initWithArrangedSubviews:@[[self labelWithText:@"OpenBF42" size:28],status,playButton,addButton,keysButton,
        graphicsChoice,resolutionChoice,statsChoice,
        [self labelWithText:@"Works with a keyboard and mouse or a game controller. Unofficial fan project, not affiliated with EA. Uses your own game files." size:12]]];
    stack.axis=UILayoutConstraintAxisVertical;stack.spacing=12;stack.translatesAutoresizingMaskIntoConstraints=NO;
    setupView=[[UIView alloc] initWithFrame:self.view.bounds];
    setupView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    [setupView addSubview:stack];[self.view addSubview:setupView];
    stats=[self labelWithText:@"" size:12];stats.font=[UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightMedium];
    stats.textColor=UIColor.yellowColor;stats.backgroundColor=[UIColor colorWithWhite:0 alpha:.55];
    stats.userInteractionEnabled=NO;stats.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:stats];
    UILayoutGuide* safe=self.view.safeAreaLayoutGuide;
    NSLayoutConstraint* wide=[stack.widthAnchor constraintEqualToConstant:600];wide.priority=UILayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[wide,
        [stack.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],[stack.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor multiplier:.9],
        [stats.topAnchor constraintEqualToAnchor:safe.topAnchor constant:4],[stats.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:8]]];
    __weak GameViewController* weakSelf=self;
    input=[DesktopInputReader new];
    input.keyChanged=^(long usage,BOOL down){[weakSelf keyboard:usage down:down];};
    input.keyboardLeft=^{[weakSelf releaseHeld];};
    input.mouseArrived=^{[weakSelf setNeedsUpdateOfPrefersPointerLocked];};
    [input start];
    openbf42PointerCaptureChanged=^{[weakSelf setNeedsUpdateOfPrefersPointerLocked];};
    NSApp.pump=^{GameViewController* current=weakSelf;@autoreleasepool {[current pollDevices];[current drainInput];}};
    [self refreshStatus];
}
- (std::filesystem::path)startupLevel { return bf::gameModFile(gameDataPath(),"Mods/BF1942/Archives/bf1942/levels/Wake.rfa"); }
- (void)refreshStatus {
    NSString* message=@"Add your Battlefield 1942 folder to begin. Pick the folder that holds BF1942.exe and Mods.";bool ready=false;
    try{
        if(!std::filesystem::is_directory(gameDataPath()))ready=false;
        else if([self startupLevel].empty())message=@"The game files are incomplete: Wake.rfa is missing. Add the Battlefield 1942 folder again.";
        else{
            ready=true;const size_t mods=bf::GameModCatalog::discover(gameDataPath()).mods().size();
            message=[NSString stringWithFormat:@"Ready. %zu %@ installed.",mods,mods==1?@"game or mod":@"games and mods"];
        }
    }catch(const std::exception& e){message=[NSString stringWithFormat:@"The game files could not be read: %s",e.what()];}
    status.text=message;playButton.enabled=ready&&!importing;addButton.enabled=!importing;
    std::cout<<message.UTF8String<<std::endl;
}
// The same three fields as the Mac client's prompt. A blank field keeps its saved key.
- (void)editKeys {
    NSAlert* alert=[NSAlert new];alert.messageText=@"Multiplayer CD keys";
    alert.informativeText=@"Saved only on this device. Hyphens and spaces are fine. Leave a field blank to keep its saved key.";
    [alert addButtonWithTitle:@"Save"];[alert addButtonWithTitle:@"Cancel"];
    UIView* fields=[UIView new];NSMutableArray<NSSecureTextField*>* inputs=[NSMutableArray new];
    for(NSString* label in @[@"Battlefield 1942",@"Road to Rome (optional)",@"Secret Weapons of WWII (optional)"]){
        NSSecureTextField* field=[[NSSecureTextField alloc] initWithFrame:CGRectZero];field.placeholderString=label;[inputs addObject:field];[fields addSubview:field];
    }
    alert.accessoryView=fields;
    [alert beginSheetModalForWindow:self.view.window completionHandler:^(NSModalResponse response){
        if(response!=NSAlertFirstButtonReturn)return;
        std::array<std::string,3> keys;bool valid=true,any=false;int32_t problem=0;
        for(size_t i=0;i<3;++i){
            const std::string typed=inputs[i].stringValue.UTF8String;inputs[i].stringValue=@"";
            if(!typed.empty()){any=true;valid&=bf::normalizeGameKey(typed,keys[i]);}
        }
        if(any&&valid)valid=bf::saveGameKeys({keys[0],keys[1],keys[2]},problem);
        for(auto& key:keys)bf::eraseCredentialText(key);
        self->status.text=!any?@"No CD keys were changed.":valid?@"CD keys saved.":problem?@"The CD keys could not be saved.":@"A CD key has characters that are not letters or numbers.";
    }];
}
- (void)pickFolder {
    UIDocumentPickerViewController* picker=[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder]];
    picker.delegate=self;picker.allowsMultipleSelection=NO;[self presentViewController:picker animated:YES completion:nil];
}
- (void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    (void)picker;NSURL* folder=urls.firstObject;if(!folder||importing)return;
    importing=true;playButton.enabled=addButton.enabled=NO;UIApplication.sharedApplication.idleTimerDisabled=YES;
    openbf42ImportFolder(folder,gameDataPath(),^(NSString* line){self->status.text=line;},^(BOOL ok,NSString* message){
        self->importing=false;UIApplication.sharedApplication.idleTimerDisabled=NO;[self refreshStatus];
        if(!ok||self->playButton.enabled)self->status.text=message;
    });
}

#pragma mark Starting the game

// Same order as the Mac client's main().
- (void)play {
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;
    const bool high=graphicsChoice.selectedSegmentIndex==1;
    [defaults setInteger:graphicsChoice.selectedSegmentIndex forKey:@"iosGraphics"];
    [defaults setInteger:resolutionChoice.selectedSegmentIndex forKey:@"iosResolution"];
    [defaults setInteger:statsChoice.selectedSegmentIndex forKey:@"iosStats"];
    [defaults setInteger:high?4:1 forKey:@"OpenBF42Samples"];[defaults setInteger:high?16:4 forKey:@"OpenBF42Anisotropy"];
    const float choices[]={.5f,.75f,1.f};resolution=choices[resolutionChoice.selectedSegmentIndex];
    status.text=@"Starting…";playButton.enabled=NO;
    dispatch_async(dispatch_get_main_queue(),^{[self startGame];});
}
- (void)startGame {
    logMemory("before starting");
    try{
        clientSystemClock.resetExactTime();
        const auto level=[self startupLevel];bf::demand(!level.empty(),"Wake.rfa is missing");
        bf::initializeRetailValuesForLevel(level);
        const auto game=bf::GameModCatalog::discover(gameDataPath()).activate("BF1942");
        auto assets=std::make_shared<bf::Vfs>();game.mountShared(*assets);
        Renderer* home=[[Renderer alloc] initForMenu:*assets level:level game:game];
        home->levelAssetsOwner=assets;home->focused=true;
        gameView=[[GameView alloc] initWithFrame:self.view.bounds device:home->device];
        gameView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        gameView.colorPixelFormat=clientColorFormat;gameView.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
        gameView.clearColor=MTLClearColorMake(.55,.70,.78,1);gameView.paused=YES;gameView.enableSetNeedsDisplay=NO;gameView.autoResizeDrawable=NO;
        gameView.renderer=home;gameView.delegate=home;
        [self.view insertSubview:gameView belowSubview:stats];setupView.hidden=YES;
        [gameView addGestureRecognizer:[[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hover:)]];
        [self sizeDrawable];
        openbf42PointerLocation=CGPointMake(gameView.bounds.size.width/2,gameView.bounds.size.height/2);
        [gameView bindDeploymentControls];[gameView showStartupMenu];
        link=[CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
        link.preferredFrameRateRange=CAFrameRateRangeMake(30,60,60);
        lastTick=lastPoll=windowStart=CACurrentMediaTime();
        [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        UIApplication.sharedApplication.idleTimerDisabled=YES;
        [input clearMouse];[self becomeFirstResponder];[self setNeedsUpdateOfPrefersPointerLocked];logMemory("menu ready");
    }catch(const std::exception& e){
        [gameView removeFromSuperview];gameView=nil;setupView.hidden=NO;[self refreshStatus];
        status.text=[NSString stringWithFormat:@"The game could not start: %s",e.what()];std::cerr<<"Start failed: "<<e.what()<<std::endl;
    }
}
- (void)sizeDrawable {
    if(!gameView)return;
    UIScreen* screen=self.view.window.windowScene.screen;const CGFloat scale=screen?screen.nativeScale:2;
    gameView.drawableSize=CGSizeMake(std::floor(gameView.bounds.size.width*scale*resolution),std::floor(gameView.bounds.size.height*scale*resolution));
}
- (void)viewDidLayoutSubviews { [super viewDidLayoutSubviews];[self sizeDrawable]; }

#pragma mark Keyboard

- (void)keyboard:(long)usage down:(BOOL)down {
    if(!link||modal)return;
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,usage,down]{[weakSelf gameKey:usage down:down];});
}
- (void)gameKey:(long)usage down:(BOOL)down {
    const auto code=bf::ios::macKeyFromHid(usage);
    if(!down){if(router.gameUp(usage)&&code)[self hold:*code source:0 down:NO];return;}
    if(router.gameDown(usage,[gameView wantsText])&&code)[self hold:*code source:0 down:YES];
}
// Keys and mouse buttons (1000 and up) from any source, down with the first and up with the last.
- (void)send:(unsigned short)code down:(BOOL)down { if(code>=1000)[gameView sendButton:code-1000 down:down];else [self key:code down:down]; }
- (void)hold:(unsigned short)code source:(int)source down:(BOOL)down {
    const double now=CACurrentMediaTime();
    if(down){if(held.press(source,code)){if(taps.down(code,now))[self send:code down:NO];[self send:code down:YES];}}
    else if(held.release(source,code)&&taps.up(code,now))[self send:code down:NO];
}
static NSUInteger modifierFor(unsigned short code){
    switch(code){case 56:case 60:return NSEventModifierFlagShift;case 59:case 62:return NSEventModifierFlagControl;
        case 58:case 61:return NSEventModifierFlagOption;case 57:return NSEventModifierFlagCapsLock;default:return 0;}
}
- (void)key:(unsigned short)code down:(BOOL)down {
    if(const auto flag=modifierFor(code)){if(down)modifiers|=flag;else modifiers&=~flag;}
    // Menus only need letters and digits here; typed text arrives through pressesBegan.
    const std::string token=bf::frontMacKey(code);
    NSString* plain=token.size()==7?[[NSString stringWithUTF8String:token.substr(6).c_str()] lowercaseString]:@"";
    [gameView sendKey:code down:down text:plain plain:plain modifiers:modifiers];
}
- (void)typed:(long)usage text:(NSString*)text plain:(NSString*)plain modifiers:(NSUInteger)flags {
    const auto code=bf::ios::macKeyFromHid(usage);
    if(router.textDown(usage,[gameView wantsText])&&code)[gameView sendKey:*code down:YES text:text plain:plain modifiers:flags];
}
- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
    BOOL unhandled=NO;
    for(UIPress* press in presses){
        UIKey* key=press.key;if(!key||!link||modal){unhandled=YES;continue;}
        const long usage=long(key.keyCode);NSUInteger flags=0;
        if(key.modifierFlags&UIKeyModifierCommand)flags|=NSEventModifierFlagCommand;
        if(key.modifierFlags&UIKeyModifierShift)flags|=NSEventModifierFlagShift;
        if(key.modifierFlags&UIKeyModifierControl)flags|=NSEventModifierFlagControl;
        if(key.modifierFlags&UIKeyModifierAlternate)flags|=NSEventModifierFlagOption;
        NSString* text=[key.characters hasPrefix:@"UIKeyInput"]?@"":key.characters;
        NSString* plain=[key.charactersIgnoringModifiers hasPrefix:@"UIKeyInput"]?@"":key.charactersIgnoringModifiers;
        __weak GameViewController* weakSelf=self;
        pending.push_back([weakSelf,usage,text,plain,flags]{[weakSelf typed:usage text:text plain:plain modifiers:flags];});
    }
    if(unhandled)[super pressesBegan:presses withEvent:event];
}

#pragma mark Mouse, controller and touch

- (void)hover:(UIHoverGestureRecognizer*)gesture {
    if([self rawPointer]||![gameView wantsPointer])return;
    const CGPoint p=[gesture locationInView:gameView];
    [gameView placePointer:CGPointMake(p.x,gameView.bounds.size.height-p.y) dragging:NO];
}
// A finger, or an unlocked iPad pointer, works like the mouse in menus.
- (void)touch:(UITouch*)touch phase:(UITouchPhase)phase {
    if(!link||(touch.type==UITouchTypeIndirectPointer&&[self pointerLocked]))return;
    const CGPoint p=[touch locationInView:gameView];const CGPoint point=CGPointMake(p.x,gameView.bounds.size.height-p.y);
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,point,phase]{[weakSelf menuTouch:point phase:phase];});
}
- (void)menuTouch:(CGPoint)point phase:(UITouchPhase)phase {
    if(phase==UITouchPhaseBegan){
        if(![gameView wantsPointer])return;
        touchDown=true;[gameView placePointer:point dragging:NO];[self button:0 source:2 down:YES];
    }else if(touchDown){
        if(phase==UITouchPhaseMoved){[gameView placePointer:point dragging:YES];return;}
        touchDown=false;[self button:0 source:2 down:NO];
    }
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { (void)event;[self touch:touches.anyObject phase:UITouchPhaseBegan]; }
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { (void)event;[self touch:touches.anyObject phase:UITouchPhaseMoved]; }
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { (void)event;[self touch:touches.anyObject phase:UITouchPhaseEnded]; }
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { (void)event;[self touch:touches.anyObject phase:UITouchPhaseCancelled]; }

- (void)button:(int)button source:(int)source down:(BOOL)down { [self hold:(unsigned short)(1000+button) source:source down:down]; }
- (void)look:(CGVector)delta {
    if(delta.dx==0&&delta.dy==0)return;
    const BOOL dragging=mouseLeft||padFire||touchDown;
    if([gameView wantsPointer])[gameView movePointer:delta dragging:dragging];else [gameView sendLook:delta dragging:dragging];
}
// True only on the frame the button goes down.
- (bool)pressed:(const char*)name button:(GCControllerButtonInput*)button {
    if(!button.pressed){padHeld.erase(name);return false;}
    return padHeld.insert(name).second;
}
- (void)pollMouse {
    const auto frame=[input takeMouseFrame];windowMoves+=frame.moves;
    if(![self rawPointer]&&[gameView wantsPointer]){ // UIKit delivers the pointer here; only finish a press that began while playing
        if(mouseLeft&&!frame.left){mouseLeft=false;[self button:0 source:0 down:NO];}
        if(mouseRight&&!frame.right){mouseRight=false;[self button:1 source:0 down:NO];}
        if(frame.wheel)[gameView sendWheel:frame.wheel>0?1:-1];
        return;
    }
    [self look:CGVectorMake(frame.mouseX,frame.mouseY)];
    if((frame.leftPressed||frame.left)&&!mouseLeft){mouseLeft=true;[self button:0 source:0 down:YES];}
    if((frame.rightPressed||frame.right)&&!mouseRight){mouseRight=true;[self button:1 source:0 down:YES];}
    if(!frame.left&&mouseLeft){mouseLeft=false;[self button:0 source:0 down:NO];}
    if(!frame.right&&mouseRight){mouseRight=false;[self button:1 source:0 down:NO];}
    for(int i=0;i<std::min(5,std::abs(frame.wheel));++i)[gameView sendWheel:frame.wheel>0?1:-1];
}
- (void)tapKey:(unsigned short)code { [self hold:code source:1 down:YES];[self hold:code source:1 down:NO]; }
- (void)pollController:(double)dt {
    GCExtendedGamepad* pad=GCController.current.extendedGamepad;
    if(!pad)for(GCController* controller in GCController.controllers)if((pad=controller.extendedGamepad))break;
    if(!pad||[gameView wantsText]){[self releaseController];return;} // the stick must not type into chat
    auto curve=[](float v){return v*std::fabs(v);};
    const bool menu=[gameView wantsPointer];bf::ios::PadFrame frame;
    const bool b=[self pressed:"b" button:pad.buttonB];
    switch(menuButton.update(pad.buttonMenu.pressed,CACurrentMediaTime())){ // tap: spawn menu, hold: main menu
        case bf::ios::TapOrHold::Result::Tap:[self tapKey:36];break;
        case bf::ios::TapOrHold::Result::Hold:[self tapKey:53];break;
        case bf::ios::TapOrHold::Result::None:break;
    }
    if(menu){
        [self look:CGVectorMake(curve(pad.leftThumbstick.xAxis.value)*dt*900,-curve(pad.leftThumbstick.yAxis.value)*dt*900)];
        if(pad.buttonA.pressed!=padFire){padFire=pad.buttonA.pressed;[self button:0 source:1 down:padFire];}
        if(b)[self tapKey:53];
        if([self pressed:"rb" button:pad.rightShoulder])[gameView sendWheel:-1];
        if([self pressed:"lb" button:pad.leftShoulder])[gameView sendWheel:1];
    }else{
        frame.moveX=pad.leftThumbstick.xAxis.value;frame.moveY=pad.leftThumbstick.yAxis.value;
        frame.crouch=pad.buttonB.pressed;frame.use=pad.buttonY.pressed;frame.jump=pad.buttonA.pressed;frame.reload=pad.buttonX.pressed;
        frame.kit=pad.dpad.left.pressed;frame.map=pad.dpad.right.pressed;frame.parachute=pad.dpad.up.pressed;frame.prone=pad.dpad.down.pressed;
        frame.camera=pad.rightThumbstickButton.pressed;
        [self look:CGVectorMake(curve(pad.rightThumbstick.xAxis.value)*dt*900,-curve(pad.rightThumbstick.yAxis.value)*dt*700)];
        if([self pressed:"rb" button:pad.rightShoulder])[gameView sendWheel:1];
        if([self pressed:"lb" button:pad.leftShoulder])[gameView sendWheel:-1];
        const bool fire=pad.rightTrigger.value>.3f,alternate=pad.leftTrigger.value>.3f;
        if(fire!=padFire){padFire=fire;[self button:0 source:1 down:fire];}
        if(alternate!=padAltFire){padAltFire=alternate;[self button:1 source:1 down:alternate];}
    }
    auto wanted=bf::ios::padKeys(frame);if(!menu&&pad.buttonOptions.pressed)wanted.insert(48); // scoreboard
    const auto before=padDown;padDown=wanted;
    for(const auto code:before)if(!wanted.count(code))[self hold:code source:1 down:NO];
    for(const auto code:wanted)if(!before.count(code))[self hold:code source:1 down:YES];
}
- (void)releaseController {
    if(padFire){padFire=false;[self button:0 source:1 down:NO];}
    if(padAltFire){padAltFire=false;[self button:1 source:1 down:NO];}
    const auto before=padDown;padDown.clear();padHeld.clear();
    for(const auto code:before)[self hold:code source:1 down:NO];
}
- (void)releaseHeld {
    if(!gameView)return;
    for(const auto code:held.releaseAll(0))[self send:code down:NO];
    for(const auto code:held.releaseAll(2))[self send:code down:NO];
    for(const auto code:taps.due(INFINITY))[self send:code down:NO];
    mouseLeft=mouseRight=touchDown=false;modifiers=0;router.clear();[input clearMouse];
}
- (void)finishTaps { for(const auto code:taps.due(CACurrentMediaTime()))[self send:code down:NO]; }
// While a prompt is up, its text fields get the keyboard and the pointer, not the game.
- (bool)updateModal {
    const bool now=self.presentedViewController!=nil;
    if(now!=modal){
        modal=now;pending.clear();[self releaseHeld];[self releaseController];[self setNeedsUpdateOfPrefersPointerLocked];
        if(!now)[self becomeFirstResponder];
    }
    return modal;
}
- (void)pollDevices {
    if(!link||[self updateModal])return;
    const CFTimeInterval now=CACurrentMediaTime();const double dt=std::min(.1,now-lastPoll);lastPoll=now;
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,dt]{[weakSelf finishTaps];[weakSelf pollMouse];[weakSelf pollController:dt];});
}
// Handlers can start a map load, whose progress callback drains input again.
- (void)drainInput {
    std::vector<std::function<void()>> events;events.swap(pending);
    for(auto& event:events){
        try{event();}
        catch(const std::exception& e){
            std::cerr<<"Input: "<<e.what()<<std::endl;
            if(self.presentedViewController)continue; // one prompt is enough
            NSAlert* alert=[NSAlert new];alert.messageText=@"Something went wrong";alert.informativeText=[NSString stringWithUTF8String:e.what()];[alert runModal];
        }
    }
}

#pragma mark Frames

- (void)setActiveState:(BOOL)active {
    link.paused=!active;
    if(!gameView)return;
    Renderer* world=gameView.renderer->frontBackdrop?gameView.renderer->frontBackdrop:gameView.renderer;
    if(active){
        world->previous=gameView.renderer->previous=std::chrono::steady_clock::now();lastTick=lastPoll=CACurrentMediaTime();
        [gameView resumeSound];[gameView setGameFocused:YES];if([gameView isFirstPerson])[gameView requestMouseCapture];
        [self setNeedsUpdateOfPrefersPointerLocked];if(!self.presentedViewController)[self becomeFirstResponder];
    }else{
        pending.clear();[self releaseHeld];[self releaseController];touchDown=false;
        // iOS suspends the app soon after this, so a local round pauses instead of running on a timer.
        [gameView setGameFocused:NO];[gameView stopHostedTimer];[gameView suspendSound];
    }
}
- (void)stopWith:(NSString*)message {
    [link invalidate];link=nil;stats.text=[@" Stopped: " stringByAppendingString:message];
    [self setNeedsUpdateOfPrefersPointerLocked];std::cerr<<"Stopped: "<<message.UTF8String<<std::endl;
    NSAlert* alert=[NSAlert new];alert.messageText=@"The game stopped";
    alert.informativeText=[message stringByAppendingString:@"\n\nClose the app and open it again."];[alert runModal];
}
- (void)tick:(CADisplayLink*)sender {
    (void)sender;if(inTick)return; // the loading screen lets the run loop turn inside a frame
    inTick=true;
    const CFTimeInterval now=CACurrentMediaTime();
    windowWorst=std::max(windowWorst,now-lastTick);lastTick=now;
    try{
        [self pollDevices];[self drainInput];
        if(link)[gameView draw];
    }catch(const std::exception& e){inTick=false;[self stopWith:[NSString stringWithUTF8String:e.what()]?:@"Unknown error"];return;}
    inTick=false;
    windowBusy+=CACurrentMediaTime()-now;++windowFrames;
    const double elapsed=now-windowStart;if(elapsed<1)return;
    const uint64_t finished=gpuFrames.exchange(0),gpuTime=gpuMicroseconds.exchange(0);
    const double wait=gameView.drawableWait;gameView.drawableWait=0;
    NSString* line=[NSString stringWithFormat:@"%.0f fps  game %.1f ms  gpu %.1f ms  wait %.1f ms  worst %.0f ms  memory %.0f MB  (%.0f MB left)  %.0fx%.0f",
        windowFrames/elapsed,1000*(windowBusy-wait)/windowFrames,finished?gpuTime/1000./finished:0.,1000*wait/windowFrames,
        1000*windowWorst,megabytes(footprintBytes()),megabytes(os_proc_available_memory()),gameView.drawableSize.width,gameView.drawableSize.height];
    NSString* devices=[NSString stringWithFormat:@"keyboard %@  mouse %@  pointer %@  mouse %.0f moves/s",input.keyboardConnected?@"yes":@"no",
        input.mouseConnected?@"yes":@"no",[self pointerLocked]?@"locked":@"free",windowMoves/elapsed];
    const std::string problem=gameView.renderer->previewProblem;
    NSString* detail=problem.empty()?(self.view.window.subtitle?:@""):[NSString stringWithUTF8String:problem.c_str()];
    // Problems and menu status always show; the numbers only when asked for.
    NSString* message=detail.length&&(!problem.empty()||[gameView wantsPointer])?detail:@"";
    stats.text=statsChoice.selectedSegmentIndex==1?[NSString stringWithFormat:@" %@ \n %@%@%@",line,devices,detail.length?@"\n ":@"",detail]:message;
    if(detail.length&&![detail isEqualToString:shownDetail?:@""]){shownDetail=detail;std::cout<<"[status] "<<detail.UTF8String<<std::endl;}
    std::cout<<"[frame] "<<line.UTF8String<<std::endl<<"[input] "<<devices.UTF8String<<std::endl;
    windowMoves=0;windowFrames=0;windowBusy=windowWorst=0;windowStart=now;
}
- (void)didReceiveMemoryWarning { [super didReceiveMemoryWarning];logMemory("iOS LOW-MEMORY WARNING"); }
@end

@interface SceneDelegate : UIResponder<UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow* window;
@end
@implementation SceneDelegate
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)session;(void)options;
    UIWindowScene* windowScene=(UIWindowScene*)scene;
    const CGSize pixels=windowScene.screen.nativeBounds.size;
    openbf42DisplayPixels={uint32_t(std::max(pixels.width,pixels.height)),uint32_t(std::min(pixels.width,pixels.height))};
    self.window=[[UIWindow alloc] initWithWindowScene:windowScene];
    self.window.rootViewController=[GameViewController new];
    [self.window makeKeyAndVisible];
}
- (void)sceneDidBecomeActive:(UIScene*)scene { (void)scene;[(GameViewController*)self.window.rootViewController setActiveState:YES]; }
- (void)sceneWillResignActive:(UIScene*)scene { (void)scene;[(GameViewController*)self.window.rootViewController setActiveState:NO]; }
@end

@interface AppDelegate : UIResponder<UIApplicationDelegate>
@end
@implementation AppDelegate
- (BOOL)application:(UIApplication*)application didFinishLaunchingWithOptions:(NSDictionary*)options {
    (void)application;(void)options;
    NSError* error=nil;AVAudioSession* session=AVAudioSession.sharedInstance;
    if(![session setCategory:AVAudioSessionCategoryPlayback error:&error]||![session setActive:YES error:&error])
        std::cerr<<"Audio session: "<<error.localizedDescription.UTF8String<<std::endl;
    return YES;
}
@end

int main(int argc,char** argv) {
    @autoreleasepool {
        // Keep one readable log in the app's folder, next to Data, and the one before it.
        NSURL* current=[documentsURL() URLByAppendingPathComponent:@"openbf42-log.txt"];
        NSURL* previous=[documentsURL() URLByAppendingPathComponent:@"openbf42-log-previous.txt"];
        std::rename(current.fileSystemRepresentation,previous.fileSystemRepresentation);
        std::freopen(current.fileSystemRepresentation,"w",stdout);dup2(fileno(stdout),fileno(stderr));
        setvbuf(stdout,nullptr,_IOLBF,0);setvbuf(stderr,nullptr,_IOLBF,0);
        std::set_terminate([]{
            try{if(auto failure=std::current_exception())std::rethrow_exception(failure);}
            catch(const std::exception& e){std::cerr<<"Fatal: "<<e.what()<<std::endl;}
            catch(...){std::cerr<<"Fatal: unknown exception"<<std::endl;}
            std::abort();
        });
        utsname machine{};uname(&machine);
        std::cout<<"OpenBF42 iOS "<<[[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] UTF8String]<<" on "<<machine.machine
            <<", iOS "<<UIDevice.currentDevice.systemVersion.UTF8String<<", main stack "<<pthread_get_stacksize_np(pthread_self())/1024<<" KB"<<std::endl;
        logMemory("launch");
        return UIApplicationMain(argc,argv,nil,NSStringFromClass(AppDelegate.class));
    }
}
