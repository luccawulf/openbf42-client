// SPDX-License-Identifier: GPL-3.0-or-later
// Throwaway spike: a bare iOS app that loads one map with the shared Mac
// renderer, plays it with a game controller and logs frame rate and memory.
// Including viewer.mm compiles its Renderer; its AppKit half is guarded out.
#include "../src/viewer.mm"
#import "desktop_input_reader.h"
#include "play_input.hpp"
#import <AVFoundation/AVFoundation.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include <mach/mach.h>
#include <os/proc.h>
#include <pthread.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <atomic>
#include <exception>

std::array<uint32_t,2> openbf42DisplayPixels{1334,750};

@implementation UIWindow (OpenBF42)
- (NSString*)subtitle { return objc_getAssociatedObject(self,@selector(subtitle)); }
- (void)setSubtitle:(NSString*)text { objc_setAssociatedObject(self,@selector(subtitle),text,OBJC_ASSOCIATION_COPY_NONATOMIC); }
@end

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

static uint64_t footprintBytes(){
    task_vm_info_data_t info{};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    if(task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count)!=KERN_SUCCESS)return 0;
    return info.phys_footprint;
}
static double megabytes(uint64_t bytes){return double(bytes)/(1024*1024);}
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

// Draws the shared renderer and turns touches into spawn-menu clicks.
@interface GameView : MTKView
@property(nonatomic,strong) Renderer* renderer;
@property(nonatomic) double drawableWait; // Seconds blocked on the display or GPU, not game work.
@end
@implementation GameView { int waitDepth; }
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
- (bf::V2)menuPointForTouch:(UITouch*)touch {
    const CGPoint p=[touch locationInView:self];
    const bf::UiViewport ui(self.bounds.size.width,self.bounds.size.height);
    return ui.unproject({float(p.x),float(p.y)});
}
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    (void)event;Renderer* r=self.renderer;
    if(!r||!r->spawnMenu.visible)return;
    // While the pointer is locked, the mouse button is already handled as raw input.
    if(touches.anyObject.type==UITouchTypeIndirectPointer&&self.window.windowScene.pointerLockState.isLocked)return;
    const auto point=[self menuPointForTouch:touches.anyObject];
    try{[r menuClick:point button:1];}
    catch(const std::exception& e){std::cerr<<"Menu click failed: "<<e.what()<<std::endl;}
}
@end

@interface GameViewController : UIViewController
- (void)setActiveState:(BOOL)active;
@end

@implementation GameViewController {
    GameView* gameView;
    Renderer* renderer;
    UIStackView* startPanel;
    UILabel* status;
    UILabel* stats;
    UIButton* mapButton;
    UISegmentedControl* botChoice;
    UISegmentedControl* graphicsChoice;
    UISegmentedControl* resolutionChoice;
    std::vector<std::filesystem::path> maps;
    size_t selectedMap;
    CADisplayLink* link;
    CFTimeInterval lastTick,windowStart;
    unsigned windowFrames;
    double windowWorst,windowBusy;
    std::set<std::string> held;
    float resolution;
    NSString* shownDetail;
    DesktopInputReader* input;
    BOOL pointerReleased; // Escape gives the mouse back to iPadOS and takes it again.
    unsigned windowMoves;
    bf::ios::MenuClickGuard menuClicks;
}
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

- (UILabel*)labelWithText:(NSString*)text {
    UILabel* label=[UILabel new];label.text=text;label.textColor=UIColor.whiteColor;label.numberOfLines=0;
    label.font=[UIFont systemFontOfSize:15];return label;
}
- (UISegmentedControl*)choice:(NSArray<NSString*>*)items selected:(NSInteger)index {
    auto control=[[UISegmentedControl alloc] initWithItems:items];control.selectedSegmentIndex=index;
    control.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;return control;
}
- (UIButton*)buttonWithTitle:(NSString*)title action:(SEL)action {
    UIButton* button=[UIButton buttonWithType:UIButtonTypeSystem];
    [button setTitle:title forState:UIControlStateNormal];button.titleLabel.font=[UIFont systemFontOfSize:17];
    if(action)[button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return button;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor=UIColor.blackColor;
    gameView=[[GameView alloc] initWithFrame:self.view.bounds device:nil];
    gameView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    gameView.paused=YES;gameView.enableSetNeedsDisplay=NO;gameView.autoResizeDrawable=NO;gameView.hidden=YES;
    [self.view addSubview:gameView];
    [gameView addGestureRecognizer:[[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hover:)]];
    input=[DesktopInputReader new];[input start];
    stats=[self labelWithText:@""];stats.font=[UIFont monospacedDigitSystemFontOfSize:13 weight:UIFontWeightMedium];
    stats.textColor=UIColor.yellowColor;stats.backgroundColor=[UIColor colorWithWhite:0 alpha:.55];
    stats.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:stats];

    const bool iPad=UIDevice.currentDevice.userInterfaceIdiom==UIUserInterfaceIdiomPad;
    status=[self labelWithText:@""];
    mapButton=[self buttonWithTitle:@"Map" action:nullptr];mapButton.showsMenuAsPrimaryAction=YES;
    botChoice=[self choice:@[@"No bots",@"15 bots",@"63 bots"] selected:0];
    graphicsChoice=[self choice:@[@"Low graphics",@"High graphics"] selected:iPad?0:1];
    resolutionChoice=[self choice:@[@"50% resolution",@"75%",@"100%"] selected:iPad?0:1];
    UIButton* start=[self buttonWithTitle:@"Load map" action:@selector(loadMap)];
    start.titleLabel.font=[UIFont boldSystemFontOfSize:22];
    UIButton* refresh=[self buttonWithTitle:@"Check game files again" action:@selector(refreshMaps)];
    startPanel=[[UIStackView alloc] initWithArrangedSubviews:@[[self labelWithText:@"OpenBF42 iOS test"],status,mapButton,
        botChoice,graphicsChoice,resolutionChoice,start,refresh]];
    startPanel.axis=UILayoutConstraintAxisVertical;startPanel.spacing=10;
    startPanel.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:startPanel];
    auto safe=self.view.safeAreaLayoutGuide;
    auto wide=[startPanel.widthAnchor constraintEqualToConstant:620];wide.priority=UILayoutPriorityDefaultHigh;
    [NSLayoutConstraint activateConstraints:@[wide,
        [stats.topAnchor constraintEqualToAnchor:safe.topAnchor constant:4],
        [stats.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:8],
        [startPanel.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
        [startPanel.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
        [startPanel.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor multiplier:.9]]];
    [self refreshMaps];
}
- (void)selectMap:(size_t)index {
    selectedMap=index;
    NSString* name=[NSString stringWithUTF8String:maps.at(index).stem().string().c_str()];
    [mapButton setTitle:[@"Map: " stringByAppendingString:[name stringByReplacingOccurrencesOfString:@"_" withString:@" "]]
        forState:UIControlStateNormal];
}
- (void)refreshMaps {
    maps.clear();mapButton.hidden=YES;
    NSString* text=@"";
    try{
        const auto levels=bf::gameModFile(gameDataPath(),"Mods/BF1942/Archives/bf1942/levels");
        if(!levels.empty())maps=bf::Vfs::levelArchives(levels);
        if(maps.empty())text=@"Game files not found. Copy the prepared Data folder into this app's folder "
            "(Files app, On My iPhone/iPad, OpenBF42 Test), then tap Check game files again.";
        else{
            NSMutableArray<UIAction*>* actions=[NSMutableArray new];size_t wake=0;
            __weak GameViewController* weakSelf=self;
            for(size_t i=0;i<maps.size();++i){
                NSString* name=[NSString stringWithUTF8String:maps[i].stem().string().c_str()];
                if([name caseInsensitiveCompare:@"Wake"]==NSOrderedSame)wake=i;
                [actions addObject:[UIAction actionWithTitle:[name stringByReplacingOccurrencesOfString:@"_" withString:@" "]
                    image:nil identifier:nil handler:^(UIAction*){[weakSelf selectMap:i];}]];
            }
            mapButton.menu=[UIMenu menuWithTitle:@"Map" children:actions];mapButton.hidden=NO;
            [self selectMap:wake];
            text=[NSString stringWithFormat:@"Found %zu maps. Connect the controller before loading.",maps.size()];
        }
    }catch(const std::exception& e){text=[NSString stringWithFormat:@"Game files could not be read: %s",e.what()];}
    status.text=text;
    std::cout<<text.UTF8String<<std::endl;
}
- (void)loadMap {
    if(maps.empty()){[self refreshMaps];return;}
    const auto level=maps.at(selectedMap);
    const unsigned bots=botChoice.selectedSegmentIndex==0?0u:botChoice.selectedSegmentIndex==1?15u:63u;
    const bool high=graphicsChoice.selectedSegmentIndex==1;
    const float choices[]={.5f,.75f,1.f};resolution=choices[resolutionChoice.selectedSegmentIndex];
    [NSUserDefaults.standardUserDefaults setInteger:high?4:1 forKey:@"OpenBF42Samples"];
    [NSUserDefaults.standardUserDefaults setInteger:high?16:4 forKey:@"OpenBF42Anisotropy"];
    std::cout<<"Loading "<<level.filename().string()<<", bots "<<bots<<", graphics "<<(high?"high":"low")
        <<", resolution "<<resolution<<std::endl;
    startPanel.userInteractionEnabled=NO;
    status.text=@"Loading. This can take a minute the first time.";
    // The Mac loads on an 8 MB main-thread stack. iOS threads default to far less.
    auto thread=[[NSThread alloc] initWithBlock:^{
        @autoreleasepool {
            NSString* problem=nil;Renderer* loaded=nil;
            try{loaded=[self openLevel:level bots:bots];}
            catch(const std::exception& e){problem=[NSString stringWithUTF8String:e.what()]?:@"Unknown error";}
            dispatch_async(dispatch_get_main_queue(),^{
                if(problem){
                    self->startPanel.userInteractionEnabled=YES;
                    self->status.text=[@"Loading failed: " stringByAppendingString:problem];
                    std::cerr<<"Loading failed: "<<problem.UTF8String<<std::endl;
                }else [self present:loaded];
            });
        }
    }];
    thread.stackSize=64*1024*1024;thread.qualityOfService=NSQualityOfServiceUserInitiated;[thread start];
}
- (Renderer*)openLevel:(std::filesystem::path)level bots:(unsigned)bots {
    const auto began=std::chrono::steady_clock::now();
    logMemory("before loading");
    clientSystemClock.resetExactTime();
    bf::initializeRetailValuesForLevel(level);
    const auto mod=bf::GameModCatalog::discover(gameDataPath()).activate("BF1942");
    auto assets=std::make_shared<bf::Vfs>();mod.mountLevel(*assets,level);
    const auto terrain=bf::Terrain::load(*assets,level.stem().string());
    logMemory("archives and terrain read");
    // Same order as the Mac client when it joins a local round.
    Renderer* next=loadMapRenderer(terrain,*assets,level,bots>0,false,&mod);
    next->levelAssetsOwner=assets;
    if(bots)next->wakeBotCount=bots;
    logMemory("map, models and textures loaded");
    [next startDeployment];
    next->focused=true;
    std::cout<<"Loaded in "<<std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count()<<" s"<<std::endl;
    logMemory("round ready");
    return next;
}
- (void)present:(Renderer*)next {
    renderer=next;gameView.renderer=next;
    [input clear];[self setNeedsUpdateOfPrefersPointerLocked];
    gameView.device=next->device;
    gameView.colorPixelFormat=clientColorFormat;gameView.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
    gameView.clearColor=MTLClearColorMake(.55,.70,.78,1);gameView.sampleCount=next->worldSamples;
    gameView.delegate=next;gameView.hidden=NO;startPanel.hidden=YES;
    [self sizeDrawable];
    next->roundFinished=[]{std::cout<<"Round finished"<<std::endl;};
    next->previous=std::chrono::steady_clock::now();
    link=[CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
    link.preferredFrameRateRange=CAFrameRateRangeMake(30,60,60);
    lastTick=windowStart=CACurrentMediaTime();
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    UIApplication.sharedApplication.idleTimerDisabled=YES;
}
- (void)sizeDrawable {
    UIScreen* screen=self.view.window.windowScene.screen;
    const CGFloat scale=screen?screen.nativeScale:2;
    gameView.drawableSize=CGSizeMake(std::floor(self.view.bounds.size.width*scale*resolution),
        std::floor(self.view.bounds.size.height*scale*resolution));
}
- (void)viewDidLayoutSubviews { [super viewDidLayoutSubviews];if(renderer)[self sizeDrawable]; }
- (void)setActiveState:(BOOL)active {
    link.paused=!active;[input clear];
    if(!renderer)return;
    renderer->focused=active;renderer->previous=std::chrono::steady_clock::now();lastTick=CACurrentMediaTime();
    renderer->keys.clear();renderer->radioKeys.clear();renderer->primaryMouseHeld=renderer->alternateMouseHeld=false;held.clear();
}
// Returns true only on the frame the button goes down.
- (bool)pressed:(const char*)name button:(GCControllerButtonInput*)button {
    if(!button.pressed){held.erase(name);return false;}
    return held.insert(name).second;
}
- (BOOL)pointerLocked { return self.view.window.windowScene.pointerLockState.isLocked; }
// An iPhone may have no system pointer to lock, so raw movement drives the menu there.
- (BOOL)rawMenuPointer { return [self pointerLocked]||UIDevice.currentDevice.userInterfaceIdiom==UIUserInterfaceIdiomPhone; }
- (BOOL)prefersPointerLocked { return renderer!=nil&&!pointerReleased; }
- (void)hover:(UIHoverGestureRecognizer*)gesture {
    if(!renderer||!renderer->spawnMenu.visible||[self rawMenuPointer])return;
    const CGPoint p=[gesture locationInView:gameView];
    const bf::UiViewport ui(gameView.bounds.size.width,gameView.bounds.size.height);
    renderer->menuMouse=ui.unproject({float(p.x),float(p.y)});
}
- (void)pollInput:(double)dt {
    Renderer* r=renderer;
    const bf::ios::DesktopFrame desktop=[input takeFrame];
    windowMoves+=desktop.moves;
    GCExtendedGamepad* pad=GCController.current.extendedGamepad;
    if(!pad)for(GCController* controller in GCController.controllers)if((pad=controller.extendedGamepad))break;
    const bool menu=r->spawnMenu.visible,raw=[self rawMenuPointer]&&input.mouseConnected;
    const bf::ios::DesktopFrame playing=menuClicks.filter(desktop,menu); // leftPressed still clicks the menu
    r->menuPointerVisible=menu&&(pad!=nil||raw);r->mouseCaptured=!menu;
    if(!r->jeepWorld)return;
    bf::ios::PadFrame padFrame;float lookX=0,lookY=0;
    bool a=false,x=false,up=false,down=false,right=false,previousItem=false,nextItem=false,stick=false,padMenu=false,padScores=false;
    if(pad){
        padFrame={true,pad.leftThumbstick.xAxis.value,pad.leftThumbstick.yAxis.value,bool(pad.buttonB.pressed),bool(pad.buttonY.pressed),
            bool(pad.dpad.left.pressed),pad.rightTrigger.value>.3f,pad.leftTrigger.value>.3f};
        a=[self pressed:"a" button:pad.buttonA];x=[self pressed:"x" button:pad.buttonX];
        up=[self pressed:"up" button:pad.dpad.up];down=[self pressed:"down" button:pad.dpad.down];
        right=[self pressed:"right" button:pad.dpad.right];
        previousItem=[self pressed:"lb" button:pad.leftShoulder];nextItem=[self pressed:"rb" button:pad.rightShoulder];
        stick=[self pressed:"r3" button:pad.rightThumbstickButton];
        padMenu=[self pressed:"menu" button:pad.buttonMenu];padScores=pad.buttonOptions.pressed;
        auto curve=[](float v){return v*std::fabs(v);};
        lookX=curve(pad.rightThumbstick.xAxis.value)*float(dt)*900;lookY=-curve(pad.rightThumbstick.yAxis.value)*float(dt)*700;
    }else held.clear();
    const bool driving=r->jeepWorld->driving();
    bool enter=padMenu,jump=a,reload=x,prone=down,parachute=up,fullMap=right,zoomMap=false,camera=stick;int seat=0;
    for(const unsigned short code:desktop.pressed)switch(code){
        case 36:enter=true;break;
        case 49:jump=true;break;
        case 6:prone=true;break;
        case 15:reload=true;break;
        case 46:fullMap=true;break;
        case 45:zoomMap=true;break;
        case 8:camera=true;break;
        case 53:pointerReleased=!pointerReleased;[self setNeedsUpdateOfPrefersPointerLocked];break;
        default:{
            const auto digit=bf::ios::digitAction(code,driving);
            if(digit.seat)seat=seat?std::min(seat,digit.seat):digit.seat;
            parachute|=digit.parachute;
        }
    }
    r->radioKeys=bf::ios::radioHeld(desktop);
    const auto* game=r->jeepWorld->conquestState();
    r->scoreboardHeld=(padScores||desktop.held.count(48))&&game&&game->playing();
    if(enter)[r menuEnter];
    if(menu){
        // 800x600 menu canvas: move the game's own pointer, then click with A or the left button.
        if((pad||raw)&&(r->menuMouse.x<0||r->menuMouse.y<0))r->menuMouse={400,300};
        if(pad||raw){
            const float mx=raw?desktop.mouseX:0,my=raw?desktop.mouseY:0;
            r->menuMouse.x=std::clamp(r->menuMouse.x+mx+padFrame.moveX*std::fabs(padFrame.moveX)*float(dt)*700,0.f,799.f);
            r->menuMouse.y=std::clamp(r->menuMouse.y+my-padFrame.moveY*std::fabs(padFrame.moveY)*float(dt)*700,0.f,599.f);
        }
        if(a||(raw&&desktop.leftPressed))[r menuClick:r->menuMouse button:1];
        return;
    }
    const auto map=r->jeepWorld->occupiedControlMap();
    const auto play=bf::ios::mergeHeld(playing,padFrame,map&&*map==bf::VehicleControlMap::Air);
    r->keys=play.keys;r->primaryMouseHeld=play.fire;r->alternateMouseHeld=play.altFire;
    r->pendingControls.mouseX+=lookX+desktop.mouseX;r->pendingControls.mouseY+=lookY+desktop.mouseY;
    if(jump)r->pendingControls.jump=true;
    if(reload)r->pendingReload=true;
    if(parachute)r->pendingControls.parachute=true;
    if(prone)r->pendingControls.prone=true;
    if(seat)r->pendingSeat=r->pendingSeat?std::min(r->pendingSeat,seat):seat;
    if(fullMap)r->gameplayMap.toggleFullscreen();
    if(zoomMap)r->gameplayMap.toggleZoom();
    if(nextItem||desktop.wheel<0)r->pendingItemScroll=1;
    if(previousItem||desktop.wheel>0)r->pendingItemScroll=-1;
    if(camera&&driving)r->jeepWorld->selectCamera(bf::VehicleCameraCommand::Cycle);
}
- (void)stopWith:(NSString*)message {
    [link invalidate];link=nil;
    stats.text=[@" Stopped: " stringByAppendingString:message];
    std::cerr<<"Stopped: "<<message.UTF8String<<std::endl;
}
- (void)tick:(CADisplayLink*)sender {
    (void)sender;
    const CFTimeInterval now=CACurrentMediaTime();const double dt=std::min(.1,now-lastTick);
    windowWorst=std::max(windowWorst,now-lastTick);lastTick=now;
    try{
        [self pollInput:dt];
        [gameView draw];
    }catch(const std::exception& e){[self stopWith:[NSString stringWithUTF8String:e.what()]?:@"Unknown error"];return;}
    windowBusy+=CACurrentMediaTime()-now;++windowFrames;
    const double elapsed=now-windowStart;
    if(elapsed<1)return;
    const uint64_t finished=gpuFrames.exchange(0),gpuTime=gpuMicroseconds.exchange(0);
    const double wait=gameView.drawableWait;gameView.drawableWait=0;
    NSString* line=[NSString stringWithFormat:@"%.0f fps  game %.1f ms  gpu %.1f ms  wait %.1f ms  worst %.0f ms  memory %.0f MB  (%.0f MB left)  %.0fx%.0f",
        windowFrames/elapsed,1000*(windowBusy-wait)/windowFrames,finished?gpuTime/1000./finished:0.,1000*wait/windowFrames,
        1000*windowWorst,megabytes(footprintBytes()),
        megabytes(os_proc_available_memory()),gameView.drawableSize.width,gameView.drawableSize.height];
    const std::string problem=renderer->previewProblem;
    NSString* detail=problem.empty()?(self.view.window.subtitle?:@""):[NSString stringWithUTF8String:problem.c_str()];
    NSString* devices=[NSString stringWithFormat:@"keyboard %@  mouse %@  pointer %@  mouse %.0f moves/s",input.keyboardConnected?@"yes":@"no",
        input.mouseConnected?@"yes":@"no",[self pointerLocked]?@"locked":@"free",windowMoves/elapsed];
    stats.text=[NSString stringWithFormat:@" %@ \n %@%@%@",line,devices,detail.length?@"\n ":@"",detail];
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
        // Keep one readable log in the app's folder, next to Data.
        const std::string log=[documentsURL() URLByAppendingPathComponent:@"openbf42-log.txt"].fileSystemRepresentation;
        std::freopen(log.c_str(),"w",stdout);dup2(fileno(stdout),fileno(stderr));
        setvbuf(stdout,nullptr,_IOLBF,0);setvbuf(stderr,nullptr,_IOLBF,0);
        std::set_terminate([]{
            try{if(auto current=std::current_exception())std::rethrow_exception(current);}
            catch(const std::exception& e){std::cerr<<"Fatal: "<<e.what()<<std::endl;}
            catch(...){std::cerr<<"Fatal: unknown exception"<<std::endl;}
            std::abort();
        });
        utsname machine{};uname(&machine);
        std::cout<<"OpenBF42 iOS test on "<<machine.machine<<", iOS "<<UIDevice.currentDevice.systemVersion.UTF8String
            <<", main stack "<<pthread_get_stacksize_np(pthread_self())/1024<<" KB"<<std::endl;
        logMemory("launch");
        return UIApplicationMain(argc,argv,nil,NSStringFromClass(AppDelegate.class));
    }
}
