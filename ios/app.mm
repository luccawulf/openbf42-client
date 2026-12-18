// SPDX-License-Identifier: GPL-3.0-or-later
// OpenBF42 on iPhone and iPad: hosts the shared Mac view (src/viewer.mm) and
// turns keyboard, mouse, controller and touch into the events it expects.
#include "device_graphics.hpp"
#include "../src/viewer.mm"
static bool openbf42MainScreenIsFast(){
#if TARGET_OS_VISION
    return false;
#else
    return UIScreen.mainScreen.maximumFramesPerSecond>=120;
#endif
}
// The native Vision Pro app (phase 1, 2026-12-06) runs in a window with no UIScreen, no
// gyro and a 90 Hz display. These stand in for the screen's scale and refresh rate.
static CGFloat openbf42DisplayScale(UIView* view){
#if TARGET_OS_VISION
    const CGFloat scale=view.traitCollection.displayScale;return scale>0?scale:2;
#else
    UIScreen* screen=view.window.windowScene.screen;return screen?screen.nativeScale:2;
#endif
}
static bool openbf42Headset(){
#if TARGET_OS_VISION
    return true;
#else
    return false;
#endif
}
#if TARGET_OS_VISION
#include "vision_surround.mm" // surround mode: the battlefield all around (0.21.0)
extern "C" void openbf42OpenReplays(void);  // vision_replay.swift: Replay Table (0.22.0)
extern "C" void openbf42CloseReplays(void);
#endif
#import "desktop_input_reader.h"
#import "game_importer.h"
#import "setup_view.h"
#include "frame_share.hpp"
#include "game_import.hpp"
#include "rumble_mix.hpp"
#include "gyro_look.hpp"
#include "pad_layout.hpp"
#import "haptics.h"
#include "texture_archives.hpp"
#include "held_sources.hpp"
#include "play_input.hpp"
#import <AVFoundation/AVFoundation.h>
#import <GameController/GameController.h>
#import <CoreMotion/CoreMotion.h>
#include "head_turn.hpp"
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <mach/mach.h>
#include <os/proc.h>
#include <pthread.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <atomic>
#include <exception>
#include <mutex>
#include "steady_rate.hpp"

std::array<uint32_t,2> openbf42DisplayPixels{1334,750};

@implementation OpenBF42Sound { AVAudioPlayer* player; }
- (instancetype)initWithContentsOfURL:(NSURL*)url byReference:(BOOL)byReference {
    (void)byReference;self=[super init];if(!self)return nil;
    player=[[AVAudioPlayer alloc] initWithContentsOfURL:url error:nil];
    return player?self:nil;
}
- (BOOL)play { return [player play]; }
- (void)stop { [player stop]; }
- (BOOL)pause { [player pause];return YES; }   // a replay's pause (build 248)
- (BOOL)resume { return [player play]; }
- (void)setVolume:(float)volume { player.volume=volume; }
- (float)volume { return player.volume; }
- (BOOL)playing { return player.playing; }
- (NSTimeInterval)currentTime { return player.currentTime; }
@end

static std::atomic<uint64_t> gpuMicroseconds{0},gpuFrames{0};
static std::mutex gpuBusyLock;static bf::GpuBusy gpuBusy; // the passes overlap: their time counted once (steady_rate.hpp)
static void countGpu(double start,double end){std::lock_guard<std::mutex> lock(gpuBusyLock);gpuBusy.add(start,end);}
static double takeGpuBusy(){std::lock_guard<std::mutex> lock(gpuBusyLock);return gpuBusy.take();}
void openbf42GpuFrame(double start,double end){countGpu(start,end);gpuMicroseconds+=uint64_t(std::max(0.,end-start)*1e6);++gpuFrames;}
static std::atomic<uint64_t> cloudMicroseconds{0},cloudFrames{0}; // the volumetric clouds' own pass
static std::atomic<int> cloudFewestSteps{1<<20}; // the fewest steps the clouds took this second
void openbf42CloudGpu(double start,double end,int steps){const double seconds=end-start;countGpu(start,end);cloudMicroseconds+=uint64_t(std::max(0.,seconds)*1e6);++cloudFrames;
    for(int seen=cloudFewestSteps.load();steps<seen&&!cloudFewestSteps.compare_exchange_weak(seen,steps););}
static std::atomic<uint64_t> reflectionMicroseconds{0},reflectionFrames{0}; // the ray-traced water reflections' pass (0.19.0)
static uint64_t scenePictures=0,sceneSoldiers=0,sceneBent=0,sceneTrees=0,sceneGround=0; // the main thread's (0.28.1)
void openbf42SceneCounts(unsigned soldiers,unsigned bent,unsigned trees,unsigned ground){++scenePictures;sceneSoldiers+=soldiers;sceneBent+=bent;sceneTrees+=trees;sceneGround+=ground;}
void openbf42ReflectionGpu(double start,double end){const double seconds=end-start;countGpu(start,end);reflectionMicroseconds+=uint64_t(std::max(0.,seconds)*1e6);++reflectionFrames;}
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
// HD Remaster texture archives, laid out like Data, next to it.
static std::filesystem::path hdTexturesPath(){
    return std::filesystem::path(documentsURL().fileSystemRepresentation)/"HD Textures";
}

// Recorded matches (0.23.0), next to Data, so the Files app can copy them.
std::string openbf42ReplayFolder(){return (std::filesystem::path(documentsURL().fileSystemRepresentation)/"Replays").string();}
static std::vector<std::filesystem::path> recordedMatches(){ // newest first: the names begin with the date and time
    std::vector<std::filesystem::path> files;std::error_code problem;
    for(const auto& entry:std::filesystem::directory_iterator(openbf42ReplayFolder(),problem))
        if(entry.path().extension()==".obf42demo"&&entry.is_regular_file(problem))files.push_back(entry.path());
    std::sort(files.begin(),files.end(),[](const auto& x,const auto& y){return x.filename().string()>y.filename().string();});
    return files;
}

// Choices made on the first screen or in the game's Video page.
static NSInteger savedChoice(NSString* key,NSInteger fallback,NSInteger count){
    NSNumber* saved=[NSUserDefaults.standardUserDefaults objectForKey:key];
    const NSInteger value=[saved isKindOfClass:NSNumber.class]?saved.integerValue:fallback;
    return value>=0&&value<count?value:fallback;
}
static float savedResolution(){const float choices[]={.5f,.75f,1.f};return choices[savedChoice(@"iosResolution",2,3)];}
int openbf42GraphicsQuality(){return int(savedChoice(@"iosGraphicsQuality",2,3))+1;}
// Read every frame, so kept here instead of asking the defaults each time.
static bool lightmapsOn=true,shadowsOn=true,longShadowsOn=false,lensFlareOn=true,sunRaysOn=true,wetLookOn=true,risingSeaOn=true,steadyOn=false;
static void loadLightChoices(){
    lightmapsOn=savedChoice(@"iosLightmaps",1,2)==1;shadowsOn=savedChoice(@"iosShadows",1,2)==1;longShadowsOn=savedChoice(@"iosLongShadows",0,2)==1;
    lensFlareOn=savedChoice(@"iosLensFlare",1,2)==1;sunRaysOn=savedChoice(@"iosSunRays",1,2)==1;wetLookOn=savedChoice(@"iosWetLook",1,2)==1;risingSeaOn=savedChoice(@"iosRisingSea",1,2)==1;
    steadyOn=savedChoice(@"iosSteady",openbf42SteadyByDefault()?1:0,2)==1;
}
bool openbf42LensFlare(){return lensFlareOn;}
bool openbf42SunRays(){return sunRaysOn;}
bool openbf42WetLook(){return wetLookOn;}
bool openbf42RisingSea(){return risingSeaOn;}
static float safeEdgeShareNow=0;
float openbf42SafeEdgeShare(){return safeEdgeShareNow;}
bool openbf42ObjectLightmaps(){return lightmapsOn;}
bool openbf42Shadows(){return shadowsOn;}
bool openbf42LongShadows(){return shadowsOn&&longShadowsOn;}
// A choice the player makes ends Automatic.
static void markCustomGraphics(){[NSUserDefaults.standardUserDefaults setInteger:1 forKey:@"iosSettingsMode"];}
void openbf42SetLight(bool lightmaps,bool shadows){
    [NSUserDefaults.standardUserDefaults setInteger:lightmaps forKey:@"iosLightmaps"];[NSUserDefaults.standardUserDefaults setInteger:shadows forKey:@"iosShadows"];
    loadLightChoices();markCustomGraphics();
}
bool openbf42EnhancedWater(){return savedChoice(@"iosWater",0,2)==1;}
int openbf42WeatherChoice(){return int(savedChoice(@"iosWeather",0,6));}
int openbf42TimeOfDayChoice(){return int(savedChoice(@"iosTimeOfDay",0,4));} // 0 Day, 1 Dawn, 2 Random, 3 Dusk (0.18.0)
// The weather's sounds: ThatZaliaSGuy's (ZaliaS's) recordings for Battlefield 1943 Reborn (CC0), in the
// app as weather_*.m4a, each loop's end faded into its start (ios/weather/LICENSE.txt). The loops
// follow the weather; a thunder plays once, after the time its sound takes, panned to its strike. All
// at the game's effects volume, beside the game's own mix.
static AVAudioPlayer* weatherPlayer(NSString* name,bool loop){
    NSURL* url=[NSBundle.mainBundle URLForResource:name withExtension:@"m4a"];if(!url)return nil;
    AVAudioPlayer* player=[[AVAudioPlayer alloc] initWithContentsOfURL:url error:nil];if(!player)return nil;
    if(loop){player.numberOfLoops=-1;player.volume=0;[player play];}else [player prepareToPlay];
    return player;
}
static float weatherGain(){return std::clamp(bf::NativeVehicleAudio::outputLevelNow()*.75f,0.f,1.f);} // the effects volume
// The loops, the thunder on its way (each kept until it has played), and when the world last asked:
// the world asks every frame it is drawn, so in the menus, while loading and away it falls silent.
// 0.24.0: light rain, the rain close by and the wind's whistle beside the first four; five close strikes.
static constexpr int weatherLoops=7,weatherStrikes=7;
static struct {AVAudioPlayer *loops[weatherLoops];float sent[weatherLoops]={-1,-1,-1,-1,-1,-1,-1};double asked=0;bool quiet=true;
    NSMutableArray<AVAudioPlayer*>* thunder;std::vector<double> thunderEnds;NSData* strikes[weatherStrikes];int lastClose=0;} weatherSounds;
static void quietWeather(){ // everything faded out, the thunder on its way stopped
    auto& w=weatherSounds;if(w.quiet)return;w.quiet=true;
    for(int i=0;i<weatherLoops;++i)if(w.loops[i]){[w.loops[i] setVolume:0 fadeDuration:.3];w.sent[i]=0;}
    for(AVAudioPlayer* player in w.thunder)[player stop];[w.thunder removeAllObjects];w.thunderEnds.clear();
}
void openbf42WeatherAudio(float rain,float storm,float wind,float covered){
    auto& w=weatherSounds;w.asked=CACurrentMediaTime();
    const bool wanted=rain>0||storm>0||wind>0;
    if(!w.loops[0]){
        if(!wanted)return; // a clear map loads nothing
        w.loops[0]=weatherPlayer(@"weather_rain",true);w.loops[1]=weatherPlayer(@"weather_rain_storm",true);
        w.loops[2]=weatherPlayer(@"weather_wind",true);w.loops[3]=weatherPlayer(@"weather_thunder_rumble",true);
        w.loops[4]=weatherPlayer(@"weather_rain_light",true);w.loops[5]=weatherPlayer(@"weather_rain_close",true);w.loops[6]=weatherPlayer(@"weather_wind_whistle",true);
    }
    w.quiet=!wanted;
    const float gain=weatherGain();
    const float rainHeard=gain*(1-.55f*std::clamp(covered,0.f,1.f)),windHeard=gain*(1-.35f*std::clamp(covered,0.f,1.f)); // muffled inside
    const float shower=std::clamp(rain*2.2f,0.f,1.f)*(1-std::clamp((rain-.3f)/.35f,0.f,1.f)); // the first and the last of the rain
    const float target[weatherLoops]={rain*(1-storm)*(1-.7f*shower)*.7f*rainHeard,rain*storm*.8f*rainHeard,wind*(.12f+.25f*std::max(storm,wind*wind))*windHeard,storm*.3f*gain,
        shower*.6f*rainHeard,rain*.35f*gain*std::max(0.f,1-1.6f*covered),std::clamp((wind-.55f)/.45f,0.f,1.f)*.22f*windHeard};
    for(int i=0;i<weatherLoops;++i)if(AVAudioPlayer* loop=w.loops[i]){
        if(target[i]>0&&!loop.playing)[loop play]; // started again after iOS stopped it (the app away, a call)
        if(std::fabs(target[i]-w.sent[i])>.01f){[loop setVolume:target[i] fadeDuration:1.5];w.sent[i]=target[i];}
    }
}
// Each display frame: the world no longer drawn (a menu, loading, away) silences the weather.
static void checkWeatherSounds(){if(!weatherSounds.quiet&&CACurrentMediaTime()-weatherSounds.asked>.3)quietWeather();}
void openbf42Thunder(int kind,double delay,float volume,float pan){
    auto& w=weatherSounds;if(!w.thunder)w.thunder=[NSMutableArray new];
    const double now=CACurrentMediaTime();
    for(size_t i=w.thunderEnds.size();i-->0;)if(w.thunderEnds[i]<now){[w.thunder removeObjectAtIndex:i];w.thunderEnds.erase(w.thunderEnds.begin()+long(i));}
    NSString* names[weatherStrikes]={@"weather_strike_close",@"weather_strike_distant",@"weather_strike_clouds",
        @"weather_strike_close2",@"weather_strike_close3",@"weather_strike_close4",@"weather_strike_close5"};
    int which=std::clamp(kind,0,2);
    if(which==0){const int close[5]={0,3,4,5,6};w.lastClose=(w.lastClose+1+int(arc4random_uniform(4)))%5;which=close[w.lastClose];} // never the same one twice running
    if(!w.strikes[which]){NSURL* url=[NSBundle.mainBundle URLForResource:names[which] withExtension:@"m4a"];if(url)w.strikes[which]=[NSData dataWithContentsOfURL:url];}
    if(!w.strikes[which])return; // read once; each strike plays from memory
    AVAudioPlayer* player=[[AVAudioPlayer alloc] initWithData:w.strikes[which] error:nil];if(!player)return;
    player.volume=std::clamp(volume,0.f,1.f)*weatherGain();player.pan=std::clamp(pan,-1.f,1.f);
    [player playAtTime:player.deviceCurrentTime+std::max(0.,delay)];
    [w.thunder addObject:player];w.thunderEnds.push_back(now+std::max(0.,delay)+player.duration+.5);
}
// The in-game Video page's More page (more_video_page.hpp): the first screen's settings that the
// original Video page has no rows for. All but Long shadows take effect from the next map.
std::vector<bf::MoreVideoRow> openbf42MoreVideoRows(){
    // Asked on every redraw of the page (each pointer move): what is on the disk and the device is
    // looked up again at most every two seconds.
    static bool original=false,hd=false;static NSInteger largest=0;static CFTimeInterval checked=-10;
    if(const CFTimeInterval now=CACurrentMediaTime();now-checked>2){openbf42TextureSets(&original,&hd);largest=openbf42LargestTextureSize();checked=now;}
    const bool volumetric=savedChoice(@"iosClouds",0,3)==1;
    std::vector<std::string> sizes{"1K","2K","FULL"};sizes.resize(size_t(std::clamp<NSInteger>(largest,0,2)+1)); // only what the device can hold
    std::vector<bf::MoreVideoRow> rows{
        {"OpenBF42/Video/TextureSize","TEXTURE SIZE:",sizes,int(std::min(savedChoice(@"iosTextureSize",largest,3),largest)),largest>0,true,true},
        {"OpenBF42/Video/HDTextures","HD TEXTURES:",{"OFF","ON"},int(hd&&(savedChoice(@"iosTextureSet",0,2)==1||!original)),hd&&original,true},
        {"OpenBF42/Video/Water","ENHANCED WATER:",{"OFF","ON"},int(savedChoice(@"iosWater",0,2)),true,true},
        {"OpenBF42/Video/Clouds","CLOUDS:",{"ORIGINAL","3D","OFF"},int(savedChoice(@"iosClouds",0,3)),true,true,true},
        {"OpenBF42/Video/CleanSky","CLEAN SKY:",{"OFF","ON"},int(savedChoice(@"iosCloudSky",0,2)),volumetric,true},
        {"OpenBF42/Video/EveryMap","CLOUDS ON EVERY MAP:",{"OFF","ON"},int(savedChoice(@"iosCloudMaps",0,2)),volumetric,true},
        {"OpenBF42/Video/LongShadows","LONG SHADOWS:",{"OFF","ON"},int(savedChoice(@"iosLongShadows",0,2)),openbf42Shadows(),false},
        {"OpenBF42/Video/Weather","WEATHER:",{"CLEAR","RAIN","STORM","RANDOM","CHANGING","SNOW"},int(savedChoice(@"iosWeather",0,6)),true,true,true},
        {"OpenBF42/Video/RisingSea","RISING SEA:",{"OFF","ON"},int(savedChoice(@"iosRisingSea",1,2)),true,false},
        {"OpenBF42/Video/TimeOfDay","TIME OF DAY:",{"DAY","DAWN","RANDOM","DUSK"},int(savedChoice(@"iosTimeOfDay",0,4)),true,true,true},
        {"OpenBF42/Video/LensFlare","LENS FLARE:",{"OFF","ON"},int(savedChoice(@"iosLensFlare",1,2)),true,false},
        {"OpenBF42/Video/SunRays","SUN RAYS:",{"OFF","ON"},int(savedChoice(@"iosSunRays",1,2)),true,false},
        {"OpenBF42/Video/WetLook","WET LOOK:",{"OFF","ON"},int(savedChoice(@"iosWetLook",1,2)),true,false},
        {"OpenBF42/Video/Steady","HOLD 60 FPS:",{"OFF","ON"},int(steadyOn),true,false}};
    if(openbf42RayTracedReflectionsAvailable()) // 0.19.0: only where the GPU traces in hardware, after Enhanced water
        rows.insert(rows.begin()+3,{"OpenBF42/Video/Reflections","REFLECTIONS:",{"SKY","RAY-TRACED"},int(savedChoice(@"iosReflections",0,2)),openbf42EnhancedWater(),true});
    return rows;
}
void openbf42SetMoreVideo(const std::string& binding,float value){
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;const NSInteger on=value>.5f?1:0;
    if(binding=="OpenBF42/Video/TextureSize"){ // speed: Custom, as on the first screen
        [defaults setInteger:std::clamp<NSInteger>(NSInteger(std::lround(value)),0,openbf42LargestTextureSize()) forKey:@"iosTextureSize"];markCustomGraphics();
    }else if(binding=="OpenBF42/Video/HDTextures"){[defaults setInteger:on forKey:@"iosTextureSet"];openbf42ApplyTextureSet();}
    else if(binding=="OpenBF42/Video/Water"){[defaults setInteger:on forKey:@"iosWater"];markCustomGraphics();}
    else if(binding=="OpenBF42/Video/Reflections"){[defaults setInteger:on forKey:@"iosReflections"];markCustomGraphics();} // 0.19.0
    else if(binding=="OpenBF42/Video/Clouds"){[defaults setInteger:std::clamp<NSInteger>(NSInteger(std::lround(value)),0,2) forKey:@"iosClouds"];markCustomGraphics();} // 0 Original, 1 Volumetric, 2 Off
    else if(binding=="OpenBF42/Video/CleanSky")[defaults setInteger:on forKey:@"iosCloudSky"];
    else if(binding=="OpenBF42/Video/EveryMap")[defaults setInteger:on forKey:@"iosCloudMaps"];
    else if(binding=="OpenBF42/Video/Weather")[defaults setInteger:std::clamp<NSInteger>(NSInteger(std::lround(value)),0,5) forKey:@"iosWeather"]; // the look, not speed
    else if(binding=="OpenBF42/Video/RisingSea"){[defaults setInteger:on forKey:@"iosRisingSea"];loadLightChoices();} // 0.24.0
    else if(binding=="OpenBF42/Video/TimeOfDay")[defaults setInteger:std::clamp<NSInteger>(NSInteger(std::lround(value)),0,3) forKey:@"iosTimeOfDay"]; // the look
    else if(binding=="OpenBF42/Video/LensFlare"){[defaults setInteger:on forKey:@"iosLensFlare"];loadLightChoices();} // the look
    else if(binding=="OpenBF42/Video/WetLook"){[defaults setInteger:on forKey:@"iosWetLook"];loadLightChoices();} // the look
    else if(binding=="OpenBF42/Video/SunRays"){[defaults setInteger:on forKey:@"iosSunRays"];loadLightChoices();markCustomGraphics();}
    else if(binding=="OpenBF42/Video/Steady"){[defaults setInteger:on forKey:@"iosSteady"];loadLightChoices();} // 0.24.1
    else if(binding=="OpenBF42/Video/LongShadows"){[defaults setInteger:on forKey:@"iosLongShadows"];loadLightChoices();markCustomGraphics();}
}
bool openbf42VolumetricClouds(){return savedChoice(@"iosClouds",0,3)==1;}
bool openbf42CloudsOff(){return savedChoice(@"iosClouds",0,3)==2;}
bool openbf42CleanCloudSky(){return savedChoice(@"iosCloudSky",0,2)==1;}
bool openbf42CloudsOnEveryMap(){return savedChoice(@"iosCloudMaps",0,2)==1;}
void openbf42SetGraphicsQuality(int quality){[NSUserDefaults.standardUserDefaults setInteger:quality-1 forKey:@"iosGraphicsQuality"];markCustomGraphics();}

// Automatic: the device's own settings, written over the saved ones at every launch, so an
// update can improve them. docs/superpowers/specs/2026-12-03-ios-automatic-graphics-design.md
bool openbf42AutomaticGraphics(){return savedChoice(@"iosSettingsMode",0,2)==0;} // a new or older install starts Automatic
static int highestAppleGpuFamily(){
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();if(!device)return 0;
    const std::pair<MTLGPUFamily,int> families[]={{MTLGPUFamilyApple9,9},{MTLGPUFamilyApple8,8},{MTLGPUFamilyApple7,7},
        {MTLGPUFamilyApple6,6},{MTLGPUFamilyApple5,5},{MTLGPUFamilyApple4,4},{MTLGPUFamilyApple3,3}};
    for(const auto& [family,number]:families)if([device supportsFamily:family])return number;
    return 0;
}
static bf::ios::DeviceFacts currentDeviceFacts(){
    static const bool bcTextures=[]{ // the question itself only exists from iOS 16.4: before that, textures are unpacked
        if(@available(iOS 16.4,*))return bool([MTLCreateSystemDefaultDevice() supportsBCTextureCompression]);
        return false;
    }();
    static const bool rayTracing=[MTLCreateSystemDefaultDevice() supportsRaytracing];
    return {NSProcessInfo.processInfo.physicalMemory,highestAppleGpuFamily(),openbf42MainScreenIsFast(),bcTextures,
            UIDevice.currentDevice.userInterfaceIdiom==UIUserInterfaceIdiomPhone,rayTracing};
}
bool openbf42SteadyByDefault(){return bf::ios::deviceClass(currentDeviceFacts())==bf::ios::DeviceClass::Older;}
bool openbf42RayTracedReflectionsAvailable(){return bf::ios::rayTracedReflectionsAvailable(currentDeviceFacts());}
int openbf42ReflectionChoice(){return openbf42RayTracedReflectionsAvailable()?int(savedChoice(@"iosReflections",0,2)):0;}
// The Texture size choice, never above what the device can hold.
static bf::ios::TextureSize chosenTextureSize(){
    const auto allowed=bf::ios::largestAllowedTextures(currentDeviceFacts());
    return bf::ios::TextureSize(std::min<NSInteger>(savedChoice(@"iosTextureSize",NSInteger(allowed),3),NSInteger(allowed)));
}
uint32_t openbf42TextureLimit(){return bf::ios::textureLimit(chosenTextureSize());}
bool openbf42CompressedTextures(){return currentDeviceFacts().bcTextures;}
uint64_t openbf42MemoryLeft(){return os_proc_available_memory();}
int openbf42LargestTextureSize(){return int(bf::ios::largestAllowedTextures(currentDeviceFacts()));}
void openbf42TextureSets(bool* original,bool* hd){
    *original=bf::ios::holdsTextureArchives(gameDataPath());*hd=bf::ios::holdsTextureArchives(hdTexturesPath());
}
// The Original/HD switch, read whenever the game mounts a mod's archives.
void openbf42ApplyTextureSet(){
    const bool hd=savedChoice(@"iosTextureSet",0,2)==1;bf::setTextureArchiveChoice({hdTexturesPath(),hd});
    std::cout<<"[textures] "<<(hd?"HD":"original")<<" texture archives chosen"<<std::endl;
}
static void applyAutomaticGraphics(){
    const auto facts=currentDeviceFacts();const auto choices=bf::ios::automaticGraphics(facts);
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;
    [defaults setInteger:choices.quality forKey:@"iosGraphicsQuality"];[defaults setInteger:choices.resolution forKey:@"iosResolution"];
    [defaults setInteger:choices.frameRate forKey:@"iosFrameRate"];[defaults setInteger:choices.shadows forKey:@"iosShadows"];
    [defaults setInteger:choices.lightmaps forKey:@"iosLightmaps"];[defaults setInteger:choices.enhancedWater forKey:@"iosWater"];
    [defaults setInteger:choices.volumetricClouds forKey:@"iosClouds"];[defaults setInteger:0 forKey:@"iosLongShadows"]; // Automatic leaves long shadows off
    [defaults setInteger:NSInteger(choices.largestTextures) forKey:@"iosTextureSize"];
    loadLightChoices();
    const char* names[]={"older","middle","strong"};
    std::cout<<"[graphics] automatic: "<<names[int(bf::ios::deviceClass(facts))]<<" "<<int(double(facts.memoryBytes)/double(1ull<<30)*10+.5)/10.
        <<" GB, GPU family "<<facts.appleGpuFamily<<", BC textures "<<(facts.bcTextures?"yes":"no")<<(facts.phone?", phone":"")
        <<", textures up to "<<bf::ios::textureLimit(choices.largestTextures)<<" px"<<std::endl;
}
void openbf42UseAutomaticGraphics(bool automatic){
    if(automatic){[NSUserDefaults.standardUserDefaults setInteger:0 forKey:@"iosSettingsMode"];applyAutomaticGraphics();}
    else markCustomGraphics();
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
@interface TerrainView (Replays) // client_replay_controls.inc and client_replay_controls_ios.inc
- (BOOL)watchingReplay;
- (BOOL)readyForReplay;
- (void)skipIntroForReplay;
- (void)openReplayFile:(const std::filesystem::path&)path;
- (void)closeMatchReplay:(id)sender;
- (void)pauseMatchReplay:(id)sender;
- (void)toggleReplayControls:(id)sender;
- (void)stepReplaySpeed:(int)direction;
- (void)rewindReplayBy:(double)seconds;
- (void)nextReplayCamera;
- (void)flyReplayX:(float)x y:(float)y down:(bool)down up:(bool)up fast:(bool)fast;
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
- (BOOL)wantsText { return self.renderer&&((frontMenu&&frontEditing)||self.renderer->ingameChat.active()||bf::theGameConsole().open); }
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
    const CGSize size=self.bounds.size;const CGPoint from=openbf42PointerLocation;
    const auto inside=bf::ios::insideView({point.x,point.y},size.width,size.height);openbf42PointerLocation=CGPointMake(inside.x,inside.y);
    OpenBF42Event* event=[self pointerEvent:NSEventTypeMouseMoved];
    if(replayReturn&&dragging){event.deltaX=openbf42PointerLocation.x-from.x;event.deltaY=from.y-openbf42PointerLocation.y;} // a finger turns the replay's camera
    [self deliver:event with:^{if(dragging)[self mouseDragged:event];else [self mouseMoved:event];}];
    [self updateCursorPresentation];
}
- (void)movePointer:(CGVector)delta dragging:(BOOL)dragging {
    if(replayReturn){ // a mouse with its button down, or a controller's stick: no screen edge to stop at
        OpenBF42Event* event=[self pointerEvent:NSEventTypeMouseMoved];event.deltaX=delta.dx;event.deltaY=delta.dy;
        if(dragging)[self deliver:event with:^{[self mouseDragged:event];}];
        return;
    }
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
    quietWeather();for(AVAudioPlayer* loop:weatherSounds.loops)[loop pause]; // played again when the world next asks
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

// Brings up the on-screen keyboard for a menu text box when no real keyboard is connected.
@interface TypingField : UIView<UIKeyInput>
@property(nonatomic,copy) void (^typed)(NSString* text); // nil means Backspace
@property(nonatomic,copy) void (^dismissed)(void);       // closed by the player, not by close
@property(nonatomic) UITextAutocorrectionType autocorrectionType;
@property(nonatomic) UITextAutocapitalizationType autocapitalizationType;
@property(nonatomic) UITextSpellCheckingType spellCheckingType;
@property(nonatomic) UITextSmartQuotesType smartQuotesType;
@property(nonatomic) UITextSmartDashesType smartDashesType;
@property(nonatomic) UIKeyboardAppearance keyboardAppearance;
@property(nonatomic) UIReturnKeyType returnKeyType;
- (void)close;
@end
@implementation TypingField { BOOL closing; }
- (instancetype)initWithFrame:(CGRect)frame {
    self=[super initWithFrame:frame];if(!self)return nil;
    self.autocorrectionType=UITextAutocorrectionTypeNo;self.spellCheckingType=UITextSpellCheckingTypeNo;
    self.autocapitalizationType=UITextAutocapitalizationTypeNone;self.smartQuotesType=UITextSmartQuotesTypeNo;self.smartDashesType=UITextSmartDashesTypeNo;
    self.keyboardAppearance=UIKeyboardAppearanceDark;self.returnKeyType=UIReturnKeyDone;return self;
}
- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)hasText { return YES; }
- (void)insertText:(NSString*)text { if(self.typed&&text.length)self.typed(text); }
- (void)deleteBackward { if(self.typed)self.typed(nil); }
- (void)close { closing=YES;[self resignFirstResponder];closing=NO; }
- (BOOL)resignFirstResponder {
    const BOOL was=self.isFirstResponder,left=[super resignFirstResponder];
    if(was&&left&&!closing&&self.dismissed)self.dismissed();
    return left;
}
@end

@interface GameViewController : UIViewController<UIDocumentPickerDelegate>
- (void)setActiveState:(BOOL)active;
- (std::vector<std::string>)displayModes; // highest resolution first, and 60 before 120 Hz
- (size_t)displayMode;
- (void)setDisplayMode:(size_t)mode;
- (void)showMatchReplays;
- (void)startProfile; // openbf42.profile
- (CAMetalLayer*)gameLayer; // nil until a game view exists
@end
static __weak GameViewController* gameController;
// Apple's Metal Performance HUD over the game, by the first screen's choice. The system switch in
// Developer settings only reaches some apps; this asks for it directly.
void openbf42ApplyMetalHud(){
    if(!gameController)return;
    CAMetalLayer* layer=[gameController gameLayer];if(!layer)return;
    const bool on=savedChoice(@"iosMetalHud",0,2)==1;
    if(@available(iOS 16.0,*))layer.developerHUDProperties=on?@{@"mode":@"default",@"logging":@"default"}:nil;
    else{std::cout<<"[graphics] Metal HUD needs iOS 16"<<std::endl;return;} // iOS 15 (0.17.0): only the system's own switch
    std::cout<<"[graphics] Metal HUD "<<(on?"on":"off")<<std::endl;
}
std::vector<std::string> openbf42DisplayModes(){return gameController?[gameController displayModes]:std::vector<std::string>{};}
size_t openbf42DisplayMode(){return gameController?[gameController displayMode]:0;}
void openbf42SetDisplayMode(size_t mode){[gameController setDisplayMode:mode];}
void openbf42ShowMatchReplays(){[gameController showMatchReplays];}

@implementation GameViewController {
    GameView* gameView;
    SetupView* setupView;
    UILabel* stats;
    TypingField* typing;
    CADisplayLink* link;
    DesktopInputReader* input;
    bf::ios::HeldSources held;      // 0 keyboard and mouse, 1 controller; mouse buttons are 1000 and 1001
    bf::ios::KeyRouter router;
    std::vector<std::function<void()>> pending;
    std::set<std::string> padHeld;
    std::set<unsigned short> padDown;
    bool mouseLeft,mouseRight,padFire,padAltFire,inTick,touchDown;
#if !TARGET_OS_VISION // neither exists on the headset
    GCVirtualController* touchPad; // on-screen touch controls (0.18.0)
    CMHeadphoneMotionManager* headMotion; // AirPods spatial audio (0.18.0)
#endif
    UIButton* touchMenu;UIButton* touchPack;bool touchShown,headFollowing;
    UIButton* replaysButton;std::filesystem::path replayToOpen;CFTimeInterval replaysChecked;bool haveReplays; // recorded matches (0.23.0)
    bf::ios::TapKeeper taps;
    bf::ios::TapOrHold menuButton;
    bf::ios::KeyRepeat repeats;
    bf::ios::RumbleMix rumbleMix;OpenBF42Rumble* rumble; // docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
    CMMotionManager* deviceMotion;std::array<double,3> padGravity; // gyro aiming
    bf::ios::PadLayout padLayout; // which button does what: docs/superpowers/specs/2026-12-04-ios-controller-layout-design.md
    bool modal;
    NSUInteger modifiers;
    CFTimeInterval lastTick,lastPoll,windowStart;
    unsigned windowFrames,windowMoves,windowHovers,windowTouches;float lastStickX,lastStickY;
    bf::SteadyRate steadyRate; // the picture's size while the GPU can't keep up (0.24.1)
    struct {bool on=false;int seconds=0,count=0;double sum=0;std::vector<bf::ClientSwitches::Switch> list;std::vector<double> ms;} profile;
    double windowWorst,windowBusy;
    NSString* shownDetail;
}
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (BOOL)canBecomeFirstResponder { return YES; }
// Locked the whole time the game is open; in menus the game draws its own pointer.
- (BOOL)prefersPointerLocked { return gameView!=nil&&link!=nil&&!self.presentedViewController&&![gameView watchingReplay]; }
- (BOOL)pointerLocked { return self.view.window.windowScene.pointerLockState.isLocked; }
// An iPhone may have no system pointer to lock, so raw movement drives the menus there.
- (BOOL)rawPointer { return [self pointerLocked]||UIDevice.currentDevice.userInterfaceIdiom==UIUserInterfaceIdiomPhone; }

#pragma mark Setup screen

- (UILabel*)labelWithText:(NSString*)text size:(CGFloat)size {
    UILabel* label=[UILabel new];label.text=text;label.textColor=UIColor.whiteColor;label.numberOfLines=0;
    label.font=[UIFont systemFontOfSize:size];return label;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor=UIColor.blackColor;gameController=self;
    openbf42CleanImports(gameDataPath());
    [self loadPadLayout];
    openbf42ApplyTextureSet(); // before anything mounts the game's archives
    __weak GameViewController* weakSelf=self;
    if(openbf42AutomaticGraphics())applyAutomaticGraphics(); // before the first screen shows the settings
    setupView=[[SetupView alloc] initWithFrame:self.view.bounds];
    setupView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    setupView.chosen=^(SetupAction action,UIView* button){
        switch(action){
            case SetupActionPlay:[weakSelf play];break;
            case SetupActionAdd:[weakSelf pickFolder];break;
            case SetupActionMods:[weakSelf showMods];break;
            case SetupActionKeys:[weakSelf editKeys];break;
            case SetupActionMaster:[weakSelf editMaster];break;
            case SetupActionLogs:[weakSelf shareLogsFrom:button];break;
            case SetupActionControllerButtons:[weakSelf showControllerButtons];break;
            case SetupActionCredits:[weakSelf showCredits];break;
            case SetupActionMatchReplays:[weakSelf showMatchReplays];break;
            case SetupActionReplays:
#if TARGET_OS_VISION
                openbf42OpenReplays();
#endif
                break;
        }
    };
    [self.view addSubview:setupView];
    stats=[self labelWithText:@"" size:12];stats.font=[UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightMedium];
    stats.textColor=UIColor.yellowColor;stats.backgroundColor=[UIColor colorWithWhite:0 alpha:.55];
    stats.userInteractionEnabled=NO;stats.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:stats];
    UILayoutGuide* safe=self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [stats.topAnchor constraintEqualToAnchor:safe.topAnchor constant:4],[stats.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:8]]];
    typing=[[TypingField alloc] initWithFrame:CGRectZero];[self.view addSubview:typing];
    typing.typed=^(NSString* text){[weakSelf screenTyped:text];};
    typing.dismissed=^{[weakSelf screenKeyboardDismissed];};
    NSNotificationCenter* center=NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(screenKeyboardMoved:) name:UIKeyboardWillChangeFrameNotification object:nil];
    [center addObserver:self selector:@selector(powerStateChanged) name:NSProcessInfoPowerStateDidChangeNotification object:nil]; // Low Power Mode: 30 fps
    for(NSNotificationName name in @[GCKeyboardDidConnectNotification,GCKeyboardDidDisconnectNotification,GCMouseDidConnectNotification,
        GCMouseDidDisconnectNotification,GCControllerDidConnectNotification,GCControllerDidDisconnectNotification])
        [center addObserver:self selector:@selector(showDevices) name:name object:nil];
    input=[DesktopInputReader new];
    input.keyChanged=^(long usage,BOOL down){[weakSelf keyboard:usage down:down];};
    input.keyboardLeft=^{[weakSelf releaseHeld];};
    input.mouseArrived=^{[weakSelf setNeedsUpdateOfPrefersPointerLocked];};
    [input start];
    openbf42PointerCaptureChanged=^{[weakSelf setNeedsUpdateOfPrefersPointerLocked];};
    NSApp.pump=^{GameViewController* current=weakSelf;@autoreleasepool {[current pollDevices];[current drainInput];}};
    [self refreshStatus];[self showDevices];
}
- (void)viewDidAppear:(BOOL)animated { [super viewDidAppear:animated];if(!typing.isFirstResponder)[self becomeFirstResponder]; }
- (BOOL)controllerConnected {
#if TARGET_OS_VISION
    for(GCController* controller in GCController.controllers)if(controller.extendedGamepad)return YES;
#else
    for(GCController* controller in GCController.controllers)if(controller.extendedGamepad&&controller!=touchPad.controller)return YES; // not the on-screen one
#endif
    return NO;
}
// On-screen touch controls (0.18.0): Apple's virtual controller, which the game reads as any controller
// (the controller's button layout works unchanged), and a menu button that presses Escape. Automatic shows
// them in a round when no controller, keyboard or mouse is connected.
- (void)updateTouchControls {
#if TARGET_OS_VISION
    // The headset has no on-screen controls: a gamepad, keyboard or mouse plays.
#else
    auto* r=gameView.renderer;
    const bool inRound=link&&!modal&&r&&(r->jeepWorld||r->remoteLevel)&&r->mouseCaptured;
    const bool show=bf::ios::touchControlsShown(int(savedChoice(@"iosTouchControls",0,3)),[self controllerConnected],input.keyboardConnected,input.mouseConnected,inRound);
    if(show==touchShown)return;
    touchShown=show;
    if(show){
        if(!touchPad){
            GCVirtualControllerConfiguration* config=[GCVirtualControllerConfiguration new];
            config.elements=[NSSet setWithArray:@[GCInputLeftThumbstick,GCInputRightThumbstick,GCInputButtonA,GCInputButtonB,GCInputButtonX,GCInputButtonY,
                                                  GCInputLeftShoulder,GCInputRightShoulder,GCInputLeftTrigger,GCInputRightTrigger]];
            touchPad=[[GCVirtualController alloc] initWithConfiguration:config];
        }
        [touchPad connectWithReplyHandler:^(NSError* error){if(error)std::cout<<"[input] touch controls: "<<error.localizedDescription.UTF8String<<std::endl;}];
        if(!touchMenu){
            touchMenu=[UIButton buttonWithType:UIButtonTypeSystem];[touchMenu setTitle:@"☰" forState:UIControlStateNormal];
            touchMenu.titleLabel.font=[UIFont systemFontOfSize:28 weight:UIFontWeightBold];touchMenu.tintColor=UIColor.whiteColor;
            touchMenu.backgroundColor=[UIColor colorWithWhite:0 alpha:.35];touchMenu.layer.cornerRadius=8;
            touchMenu.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:touchMenu];
            UILayoutGuide* safe=self.view.safeAreaLayoutGuide;
            [NSLayoutConstraint activateConstraints:@[[touchMenu.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
                [touchMenu.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-8],
                [touchMenu.widthAnchor constraintEqualToConstant:48],[touchMenu.heightAnchor constraintEqualToConstant:44]]];
            [touchMenu addTarget:self action:@selector(touchMenuPressed) forControlEvents:UIControlEventTouchUpInside];
        }
        if(!touchPack){ // Battle Royale's inventory: the virtual controller has no button left for it
            touchPack=[UIButton buttonWithType:UIButtonTypeSystem];[touchPack setTitle:@"Pack" forState:UIControlStateNormal];
            touchPack.titleLabel.font=[UIFont systemFontOfSize:17 weight:UIFontWeightBold];touchPack.tintColor=UIColor.whiteColor;
            touchPack.backgroundColor=[UIColor colorWithWhite:0 alpha:.35];touchPack.layer.cornerRadius=8;
            touchPack.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:touchPack];
            [NSLayoutConstraint activateConstraints:@[[touchPack.topAnchor constraintEqualToAnchor:touchMenu.topAnchor],
                [touchPack.trailingAnchor constraintEqualToAnchor:touchMenu.leadingAnchor constant:-8],
                [touchPack.widthAnchor constraintEqualToConstant:64],[touchPack.heightAnchor constraintEqualToConstant:44]]];
            [touchPack addTarget:self action:@selector(touchPackPressed) forControlEvents:UIControlEventTouchUpInside];
        }
        touchMenu.hidden=NO;touchPack.hidden=!r->royale;
    }else{[touchPad disconnect];touchMenu.hidden=touchPack.hidden=YES;}
    std::cout<<"[input] touch controls "<<(show?"on":"off")<<std::endl;
#endif
}
// AirPods spatial audio (0.18.0, a setting, off by default): the head's turn from AirPods' motion turns
// the game's listener (head_turn.hpp), so sounds stay put as the head turns.
- (void)updateHeadMotion {
#if TARGET_OS_VISION
    // The headset turns the sound with the head itself.
#else
    const bool want=link&&savedChoice(@"iosSpatialAudio",0,2)==1;
    if(want==headFollowing)return;
    headFollowing=want;
    if(!headMotion)headMotion=[CMHeadphoneMotionManager new];
    if(want&&headMotion.deviceMotionAvailable){
        [headMotion startDeviceMotionUpdatesToQueue:NSOperationQueue.mainQueue withHandler:^(CMDeviceMotion* motion,NSError* error){
            if(motion&&!error)bf::headTurnNow().store(float(-motion.attitude.yaw)); // counter-clockwise positive: right is negative
        }];
        std::cout<<"[audio] following the head (AirPods)"<<std::endl;
    }else{[headMotion stopDeviceMotionUpdates];bf::headTurnNow().store(0);}
#endif
}
- (void)touchPackPressed {
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf]{[weakSelf tapKey:34];});
}
- (void)touchMenuPressed {
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf]{[weakSelf tapKey:53];}); // Escape: the game's menu
}
- (void)showDevices {
    NSMutableArray<NSString*>* found=[NSMutableArray new];
    if(input.keyboardConnected)[found addObject:@"keyboard"];
    if(input.mouseConnected)[found addObject:@"mouse"];
    if([self controllerConnected])[found addObject:@"controller"];
    [setupView refreshGyroChoices];
    setupView.devices=found.count?[@"Connected: " stringByAppendingString:[found componentsJoinedByString:@", "]]:
        @"Touch controls show in a round; a Bluetooth keyboard and mouse or a game controller also work.";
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
    setupView.status=message;setupView.canPlay=ready;if(ready&&!setupView.picture)[self showPicture];
    std::cout<<message.UTF8String<<std::endl;
}
// One of the original loading pictures, read from the player's own files.
- (void)showPicture {
    const std::array<const char*,7> names{"desert","eastern","eastern2","pacific","pacific2","western","western2"};
    try{
        const auto archive=bf::gameModFile(gameDataPath(),"Mods/BF1942/Archives/menu.rfa");if(archive.empty())return;
        bf::Vfs files;files.mount(archive);
        const auto image=bf::decodeMenuTGA(files.read(std::string("menu/texture/load/")+names[arc4random_uniform(uint32_t(names.size()))]+".tga"));
        NSData* pixels=[NSData dataWithBytes:image.rgba.data() length:image.rgba.size()];
        CGDataProviderRef provider=CGDataProviderCreateWithCFData((__bridge CFDataRef)pixels);CGColorSpaceRef colors=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGImageRef made=CGImageCreate(image.width,image.height,8,32,image.width*4,colors,kCGImageAlphaNoneSkipLast|kCGBitmapByteOrderDefault,provider,nullptr,true,kCGRenderingIntentDefault);
        if(made)setupView.picture=[UIImage imageWithCGImage:made];
        CGImageRelease(made);CGColorSpaceRelease(colors);CGDataProviderRelease(provider);
    }catch(const std::exception& e){std::cerr<<"First screen picture: "<<e.what()<<std::endl;} // only decoration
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
        NSString* result=!any?@"No CD keys were changed.":valid?@"CD keys saved.":problem?@"The CD keys could not be saved.":@"A CD key has characters that are not letters or numbers.";
        self->setupView.status=result;std::cout<<"[keys] "<<result.UTF8String<<std::endl;
    }];
}
// The Mac client has this in its Game menu.
- (void)editMaster {
    UIAlertController* alert=[UIAlertController alertControllerWithTitle:@"Master server address" message:
        @"An IPv4 address or host name. You can include a port, such as example.org:28900. The Internet page also searches OpenSpy." preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field){
        field.text=[clientPreferences stringForKey:@"OpenBF42MasterServer"]?:@(bf::net::defaultMasterHost);
        field.keyboardType=UIKeyboardTypeURL;field.clearButtonMode=UITextFieldViewModeWhileEditing;
        field.autocorrectionType=UITextAutocorrectionTypeNo;field.autocapitalizationType=UITextAutocapitalizationTypeNone;
    }];
    __weak UIAlertController* weakAlert=alert;
    [alert addAction:[UIAlertAction actionWithTitle:@"Save" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        NSString* typed=[weakAlert.textFields.firstObject.text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]?:@"";
        try{(void)bf::net::parseMasterAddress(typed.UTF8String);}
        catch(const std::exception&){self->setupView.status=@"That is not a valid address, so nothing was changed.";return;}
        [clientPreferences setObject:typed forKey:@"OpenBF42MasterServer"];self->setupView.status=@"Master server address saved.";
    }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Use default" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        [clientPreferences removeObjectForKey:@"OpenBF42MasterServer"];self->setupView.status=@"The default master server is used.";
    }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:alert animated:YES completion:nil];
}
// Recorded matches (0.23.0): watch one, share it or delete it. From the first screen, watching starts the game.
- (void)showMatchReplays {
    if(self.presentedViewController)return;
    const auto files=recordedMatches();const bool on=[clientPreferences boolForKey:@"OpenBF42RecordMatches"];
    UIAlertController* list=[UIAlertController alertControllerWithTitle:@"Match replays" message:files.empty()?
        (on?@"No recordings yet. The next match you play is recorded.":@"No recordings yet. Turn on Record matches on the first screen, then play a match.")
        :@"The newest are first. They are in the app's Replays folder in Files." preferredStyle:UIAlertControllerStyleAlert];
    for(size_t i=0;i<std::min<size_t>(files.size(),40);++i){
        const auto path=files[i];std::error_code problem;const auto bytes=std::filesystem::file_size(path,problem);
        NSString* name=[NSString stringWithUTF8String:path.stem().string().c_str()];if(!name)continue;
        if(name.length>9)name=[name substringToIndex:name.length-9]; // the random letters that keep names apart
        name=[name stringByReplacingOccurrencesOfString:@"_" withString:@" "];
        NSString* size=[NSByteCountFormatter stringFromByteCount:(long long)(problem?0:bytes) countStyle:NSByteCountFormatterCountStyleFile];
        [list addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"%@ (%@)",name,size] style:UIAlertActionStyleDefault
            handler:^(UIAlertAction*){[self chooseReplay:path named:name];}]];
    }
    [list addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:list animated:YES completion:nil];
}
- (void)chooseReplay:(std::filesystem::path)path named:(NSString*)name {
    UIAlertController* what=[UIAlertController alertControllerWithTitle:name message:nil preferredStyle:UIAlertControllerStyleAlert];
    [what addAction:[UIAlertAction actionWithTitle:@"Watch" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        self->replayToOpen=path;if(!self->gameView)[self play];}]];
    [what addAction:[UIAlertAction actionWithTitle:@"Share…" style:UIAlertActionStyleDefault handler:^(UIAlertAction*){
        UIActivityViewController* share=[[UIActivityViewController alloc] initWithActivityItems:@[[NSURL fileURLWithPath:[NSString stringWithUTF8String:path.string().c_str()]]] applicationActivities:nil];
        share.popoverPresentationController.sourceView=self.view;
        share.popoverPresentationController.sourceRect=CGRectMake(CGRectGetMidX(self.view.bounds),CGRectGetMidY(self.view.bounds),1,1);
        [self presentViewController:share animated:YES completion:nil];}]];
    [what addAction:[UIAlertAction actionWithTitle:@"Delete" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*){
        std::error_code problem;std::filesystem::remove(path,problem);self->replaysChecked=0;[self showMatchReplays];}]];
    [what addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:what animated:YES completion:nil];
}
// In the game: opens the chosen recording once the menu is ready, and keeps the button to the list on the
// menu's first page while there are recordings.
- (void)updateReplays {
    const bool ready=link&&!modal&&[gameView readyForReplay];
    if(!replayToOpen.empty()&&link&&!modal){
        if(!ready)[gameView skipIntroForReplay];
        else{
            const auto path=replayToOpen;replayToOpen.clear();__weak GameViewController* weakSelf=self;
            pending.push_back([weakSelf,path]{if(GameViewController* current=weakSelf)[current->gameView openReplayFile:path];});
        }
    }
    if(const CFTimeInterval now=CACurrentMediaTime();ready&&now-replaysChecked>3){replaysChecked=now;haveReplays=!recordedMatches().empty();}
    const bool show=ready&&haveReplays&&replayToOpen.empty();
    if(show&&!replaysButton){
        UIButtonConfiguration* look=[UIButtonConfiguration grayButtonConfiguration];look.title=@"Match replays…";look.baseForegroundColor=UIColor.whiteColor;
        __weak GameViewController* weakSelf=self;
        replaysButton=[UIButton buttonWithConfiguration:look primaryAction:[UIAction actionWithHandler:^(UIAction*){[weakSelf showMatchReplays];}]];
        replaysButton.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;replaysButton.translatesAutoresizingMaskIntoConstraints=NO;[self.view addSubview:replaysButton];
        UILayoutGuide* safe=self.view.safeAreaLayoutGuide;
        [NSLayoutConstraint activateConstraints:@[[replaysButton.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],[replaysButton.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-8]]];
    }
    if(replaysButton.hidden==show)replaysButton.hidden=!show;
}
- (void)showMods {
    const auto mods=bf::ios::removableMods(gameDataPath());const uint64_t hdBytes=bf::ios::hdTextureBytes(hdTexturesPath());
    UIAlertController* list=[UIAlertController alertControllerWithTitle:@"Installed mods" message:mods.empty()&&!hdBytes?
        @"No mods yet. Add one with Add game files or a mod…":@"Choose a mod to remove it from this device." preferredStyle:UIAlertControllerStyleAlert];
    for(const auto& mod:mods){
        NSString* name=[NSString stringWithUTF8String:mod.name.c_str()];if(!name)continue;
        NSString* size=[NSByteCountFormatter stringFromByteCount:(long long)mod.bytes countStyle:NSByteCountFormatterCountStyleFile];
        [list addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"%@ (%@)",name,size] style:UIAlertActionStyleDefault
            handler:^(UIAlertAction*){[self confirmRemoving:name size:size];}]];
    }
    if(hdBytes){
        NSString* size=[NSByteCountFormatter stringFromByteCount:(long long)hdBytes countStyle:NSByteCountFormatterCountStyleFile];
        [list addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"HD textures (%@)",size] style:UIAlertActionStyleDefault
            handler:^(UIAlertAction*){[self confirmRemovingHdTextures:size];}]];
    }
    [list addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:list animated:YES completion:nil];
}
- (void)confirmRemoving:(NSString*)name size:(NSString*)size {
    UIAlertController* question=[UIAlertController alertControllerWithTitle:[NSString stringWithFormat:@"Remove %@?",name]
        message:[NSString stringWithFormat:@"This deletes the app's copy and frees %@. To play it again you have to add it again.",size] preferredStyle:UIAlertControllerStyleAlert];
    [question addAction:[UIAlertAction actionWithTitle:@"Remove" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*){
        self->setupView.busy=YES;self->setupView.status=[NSString stringWithFormat:@"Removing %@…",name];
        const std::string chosen=name.UTF8String;const auto data=gameDataPath();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            std::string problem;const bool removed=bf::ios::removeMod(data,chosen,problem);
            NSString* result=removed?[NSString stringWithFormat:@"Removed %@.",name]:[NSString stringWithFormat:@"%@ could not be removed: %s",name,problem.c_str()];
            dispatch_async(dispatch_get_main_queue(),^{
                self->setupView.busy=NO;[self refreshStatus];self->setupView.status=result;std::cout<<"[mods] "<<result.UTF8String<<std::endl;
            });
        });
    }]];
    [question addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:question animated:YES completion:nil];
}
- (void)confirmRemovingHdTextures:(NSString*)size {
    UIAlertController* question=[UIAlertController alertControllerWithTitle:@"Remove the HD textures?"
        message:[NSString stringWithFormat:@"This deletes the app's copy and frees %@. The original textures stay. To use HD again you have to add it again.",size]
        preferredStyle:UIAlertControllerStyleAlert];
    [question addAction:[UIAlertAction actionWithTitle:@"Remove" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*){
        self->setupView.busy=YES;self->setupView.status=@"Removing the HD textures…";const auto folder=hdTexturesPath();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            std::string problem;const bool removed=bf::ios::removeHdTextures(folder,problem);
            NSString* result=removed?@"Removed the HD textures.":[NSString stringWithFormat:@"The HD textures could not be removed: %s",problem.c_str()];
            dispatch_async(dispatch_get_main_queue(),^{
                if(removed){[NSUserDefaults.standardUserDefaults setInteger:0 forKey:@"iosTextureSet"];openbf42ApplyTextureSet();}
                [self->setupView refreshTextureChoices];
                self->setupView.busy=NO;[self refreshStatus];self->setupView.status=result;std::cout<<"[mods] "<<result.UTF8String<<std::endl;
            });
        });
    }]];
    [question addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:question animated:YES completion:nil];
}
// The credits and licences in the app: ZaliaS's work (the weather and its sounds), the third-party
// notices, the movie decoder's (FFmpeg, LGPL) and the GPL, as bundled with it.
- (void)showCredits {
    NSMutableString* text=[NSMutableString new];
    for(NSString* name in @[@"ZaliaS-BF1943-Reborn.txt",@"weather-sounds-LICENSE.txt",@"THIRD_PARTY.md",@"NOTICE.txt",@"COPYING.LGPLv2.1",@"LICENSE"]){
        NSString* path=[NSBundle.mainBundle pathForResource:name ofType:nil];
        NSString* body=path?[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil]:nil;
        if(body.length)[text appendFormat:@"%@\n\n――――――――――――――――――――――――――――――――\n\n",body];
    }
    UIViewController* page=[UIViewController new];page.title=@"Credits and licences";
    UITextView* words=[UITextView new];words.editable=NO;words.text=text;words.font=[UIFont monospacedSystemFontOfSize:12 weight:UIFontWeightRegular];
    words.textContainerInset=UIEdgeInsetsMake(16,16,16,16);page.view=words;
    __weak UIViewController* weakPage=page;
    page.navigationItem.rightBarButtonItem=[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone
        primaryAction:[UIAction actionWithHandler:^(UIAction*){[weakPage dismissViewControllerAnimated:YES completion:nil];}]];
    UINavigationController* sheet=[[UINavigationController alloc] initWithRootViewController:page];
    sheet.modalPresentationStyle=UIModalPresentationPageSheet;sheet.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;
    [self presentViewController:sheet animated:YES completion:nil];
}
// The app's two logs and the record of server connections. None of them holds CD keys.
- (void)shareLogsFrom:(UIView*)button {
    std::cout.flush();std::fflush(stdout);
    NSURL* library=[NSFileManager.defaultManager URLsForDirectory:NSLibraryDirectory inDomains:NSUserDomainMask].firstObject;
    NSMutableArray<NSURL*>* files=[NSMutableArray new];
    for(NSURL* file in @[[documentsURL() URLByAppendingPathComponent:@"openbf42-log.txt"],[documentsURL() URLByAppendingPathComponent:@"openbf42-log-previous.txt"],
        [library URLByAppendingPathComponent:@"Logs/OpenBF42/connection-attempts.log"]])
        if([NSFileManager.defaultManager fileExistsAtPath:file.path])[files addObject:file];
    UIActivityViewController* share=[[UIActivityViewController alloc] initWithActivityItems:files applicationActivities:nil];
    share.popoverPresentationController.sourceView=button;share.popoverPresentationController.sourceRect=button.bounds;
    [self presentViewController:share animated:YES completion:nil];
}
- (void)pickFolder {
    UIDocumentPickerViewController* picker=[[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeFolder]];
    picker.delegate=self;picker.allowsMultipleSelection=NO;[self presentViewController:picker animated:YES completion:nil];
}
- (void)documentPicker:(UIDocumentPickerViewController*)picker didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    (void)picker;NSURL* folder=urls.firstObject;if(!folder||setupView.busy)return;
    setupView.busy=YES;UIApplication.sharedApplication.idleTimerDisabled=YES;
    openbf42ImportFolder(folder,gameDataPath(),hdTexturesPath(),^(NSString* line){self->setupView.status=line;},^(BOOL ok,BOOL hdAdded,NSString* message){
        if(hdAdded){[NSUserDefaults.standardUserDefaults setInteger:1 forKey:@"iosTextureSet"];openbf42ApplyTextureSet();} // just added, so shown
        [self->setupView refreshTextureChoices];
        self->setupView.busy=NO;UIApplication.sharedApplication.idleTimerDisabled=NO;[self refreshStatus];
        if(!ok||self->setupView.canPlay)self->setupView.status=message;
    });
}

#pragma mark Starting the game

// Same order as the Mac client's main().
- (void)play {
    if(!setupView.canPlay||setupView.busy||gameView)return; // a stopped game keeps its view until the app closes
#if TARGET_OS_VISION
    openbf42CloseReplays(); // the replay volume and the game never run together
#endif
    NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;const int quality=openbf42GraphicsQuality();
    [defaults setInteger:quality==3?4:quality forKey:@"OpenBF42Samples"];[defaults setInteger:2<<quality forKey:@"OpenBF42Anisotropy"];
    loadLightChoices();setupView.status=@"Starting…";setupView.busy=YES;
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
        openbf42ApplyMetalHud();
        gameView.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
        gameView.colorPixelFormat=clientColorFormat;gameView.depthStencilPixelFormat=MTLPixelFormatDepth32Float;
        gameView.clearColor=MTLClearColorMake(.55,.70,.78,1);gameView.paused=YES;gameView.enableSetNeedsDisplay=NO;gameView.autoResizeDrawable=NO;
        gameView.renderer=home;gameView.delegate=home;
        [self.view insertSubview:gameView belowSubview:stats];setupView.hidden=YES;setupView.busy=NO;
        [gameView addGestureRecognizer:[[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hover:)]];
#if TARGET_OS_VISION
        // visionOS turns controller input into look-and-pinch events unless the game claims it (0.21.1): the stick only
        // moved the menu pointer while A (a held pinch) was down, and read 0 otherwise.
        GCEventInteraction* controllerToGame=[GCEventInteraction new];controllerToGame.handledEventTypes=GCUIEventTypeGamepad;
        [gameView addInteraction:controllerToGame];
#endif
        [self sizeDrawable];
        openbf42PointerLocation=CGPointMake(gameView.bounds.size.width/2,gameView.bounds.size.height/2);
        [gameView bindDeploymentControls];[gameView showStartupMenu];
        link=[CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
        [self applyFrameRate];
        lastTick=lastPoll=windowStart=CACurrentMediaTime();
        [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        UIApplication.sharedApplication.idleTimerDisabled=YES;
        [input clearMouse];[self becomeFirstResponder];[self setNeedsUpdateOfPrefersPointerLocked];logMemory("menu ready");
    }catch(const std::exception& e){
        [gameView removeFromSuperview];gameView=nil;setupView.hidden=NO;setupView.busy=NO;[self refreshStatus];
        setupView.status=[NSString stringWithFormat:@"The game could not start: %s",e.what()];std::cerr<<"Start failed: "<<e.what()<<std::endl;
    }
}
- (void)sizeDrawable {
    if(!gameView)return;
    const CGFloat scale=openbf42DisplayScale(self.view)*steadyRate.scale(); // smaller while the GPU can't keep up (0.24.1)
#if TARGET_OS_VISION
    // A stretched headset window drew up to 5400x2720 at 50 fps (0.20.3): stop at 2560x1440's pixels.
    const auto size=bf::ios::cappedDrawable(gameView.bounds.size.width*scale*savedResolution(),gameView.bounds.size.height*scale*savedResolution(),2560.*1440.);
    gameView.drawableSize=CGSizeMake(size.width,size.height);
#else
    gameView.drawableSize=CGSizeMake(std::floor(gameView.bounds.size.width*scale*savedResolution()),std::floor(gameView.bounds.size.height*scale*savedResolution()));
#endif
}
// Steady 60 fps (0.24.1, steady_rate.hpp): once a second in a game, not in the menus.
- (void)keepSteady:(int)frames busy:(double)busy {
    auto* r=gameView.renderer;const bool playing=r&&(r->jeepWorld||r->remoteLevel);
    if(!steadyOn||!playing){if(steadyRate.scale()<1){steadyRate.reset();[self sizeDrawable];}return;}
    if(profile.on||!steadyRate.second(frames,float(busy)))return;
    std::cout<<"[graphics] drawn at "<<std::lround(steadyRate.scale()*100)<<"% of the resolution (the GPU took "<<std::lround(busy*10)/10.<<" ms a frame)"<<std::endl;
    [self sizeDrawable];
}
// openbf42.profile (0.24.1): each of the test switches off in turn, three seconds each, and what each costs in
// the log and the console. Stand still while it runs.
- (void)stepProfile:(double)busy {
    if(!profile.on)return;
    if(profile.seconds++>0){profile.sum+=busy;++profile.count;} // the first second still has the last one's
    if(profile.seconds<3)return;
    profile.ms.push_back(profile.count?profile.sum/profile.count:0);profile.seconds=profile.count=0;profile.sum=0;
    const size_t n=profile.list.size(),done=profile.ms.size(); // everything on, then each off, then everything on again
    if(done>=2&&done<=n+1)*profile.list[done-2].value=true;
    if(done<=n){*profile.list[done-1].value=false;return;}
    if(done<n+2)return;
    profile.on=false;const double whole=(profile.ms.front()+profile.ms.back())/2;
    auto say=[](const std::string& text){std::cout<<"[profile] "<<text<<std::endl;bf::theGameConsole().print(text);};
    char text[160];std::snprintf(text,sizeof text,"GPU %.1f ms a frame with everything on (%.1f at the start, %.1f at the end)",whole,profile.ms.front(),profile.ms.back());say(text);
    for(size_t i=0;i<n;++i){std::snprintf(text,sizeof text,"  %s: %.1f ms",profile.list[i].name,whole-profile.ms[i+1]);say(text);}
}
- (void)startProfile {
    profile={};for(const auto& s:bf::clientSwitches().all())if(*s.value)profile.list.push_back(s);
    profile.on=true;std::cout<<"[profile] started"<<std::endl;
}
- (BOOL)fastScreen {
#if TARGET_OS_VISION
    return NO;
#else
    UIScreen* screen=self.view.window.windowScene.screen;return (screen?screen.maximumFramesPerSecond:60)>=120;
#endif
}
- (void)applyFrameRate {
    const bool saver=savedChoice(@"iosBatterySaver",0,2)==1,lowPower=NSProcessInfo.processInfo.lowPowerModeEnabled;
    const int cap=bf::ios::frameRateCap([self fastScreen],int(savedChoice(@"iosFrameRate",0,2)),saver,lowPower,openbf42Headset());
    link.preferredFrameRateRange=cap==120?CAFrameRateRangeMake(60,120,120):cap==90?CAFrameRateRangeMake(45,90,90):cap==60?CAFrameRateRangeMake(30,60,60):CAFrameRateRangeMake(20,30,30);
    static int logged=0;if(logged!=cap){logged=cap;std::cout<<"[graphics] "<<cap<<" fps"<<(lowPower?" (Low Power Mode)":saver?" (Battery saver)":"")<<std::endl;}
}
// The screen's unsafe edge (a notch, rounded corners) as a share of its width, for the HUD's sides (0.18.0).
- (void)passSafeEdge {
    if(!gameView||gameView.bounds.size.width<=0)return;
    const UIEdgeInsets inset=self.view.safeAreaInsets;
    safeEdgeShareNow=float(std::max(inset.left,inset.right)/gameView.bounds.size.width);
}
- (std::vector<std::string>)displayModes {
    std::vector<std::string> modes;const CGFloat scale=openbf42DisplayScale(self.view);
    for(const CGFloat part:{1.,.75,.5})for(const int rate:{60,120})if(rate==60||[self fastScreen])
        modes.push_back([NSString stringWithFormat:@"%.0fx%.0f  %d Hz",std::floor(gameView.bounds.size.width*scale*part),std::floor(gameView.bounds.size.height*scale*part),openbf42Headset()?90:rate].UTF8String);
    return modes;
}
- (size_t)displayMode {
    const size_t rates=[self fastScreen]?2:1;
    return size_t(2-savedChoice(@"iosResolution",2,3))*rates+(rates==2?size_t(savedChoice(@"iosFrameRate",0,2)):0);
}
- (void)setDisplayMode:(size_t)mode {
    const size_t rates=[self fastScreen]?2:1;NSUserDefaults* defaults=NSUserDefaults.standardUserDefaults;if(mode>=3*rates)return;
    [defaults setInteger:NSInteger(2-mode/rates) forKey:@"iosResolution"];if(rates==2)[defaults setInteger:NSInteger(mode%rates) forKey:@"iosFrameRate"];
    markCustomGraphics(); // the in-game Video page
    [self sizeDrawable];[self applyFrameRate];
}
- (void)viewDidLayoutSubviews { [super viewDidLayoutSubviews];[self sizeDrawable];[self passSafeEdge]; }
- (void)powerStateChanged { dispatch_async(dispatch_get_main_queue(),^{[self applyFrameRate];}); }
- (void)viewSafeAreaInsetsDidChange { [super viewSafeAreaInsetsDidChange];[self passSafeEdge]; }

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
    if(!router.textDown(usage,[gameView wantsText])||!code)return;
    [gameView sendKey:*code down:YES text:text plain:plain modifiers:flags];repeats.press(usage,CACurrentMediaTime());
}
- (void)repeatHeldKey {
    if(![gameView wantsText]){repeats.clear();return;}
    if(const auto usage=repeats.due(CACurrentMediaTime()))
        if(const auto code=bf::ios::macKeyFromHid(*usage))[gameView sendKey:*code down:YES text:@"" plain:@"" modifiers:0];
}
- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
    BOOL unhandled=NO;
    for(UIPress* press in presses){
        UIKey* key=press.key;
        if(key&&!link&&(key.keyCode==UIKeyboardHIDUsageKeyboardReturnOrEnter||key.keyCode==UIKeyboardHIDUsageKeypadEnter)&&!self.presentedViewController){[self play];continue;}
        if(!key||!link||modal){unhandled=YES;continue;}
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
- (void)stopRepeating:(NSSet<UIPress*>*)presses {
    for(UIPress* press in presses)if(press.key&&link){
        const long usage=long(press.key.keyCode);__weak GameViewController* weakSelf=self;
        pending.push_back([weakSelf,usage]{if(GameViewController* current=weakSelf)current->repeats.release(usage);});
    }
}
- (void)pressesEnded:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event { [self stopRepeating:presses];[super pressesEnded:presses withEvent:event]; }
- (void)pressesCancelled:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event { [self stopRepeating:presses];[super pressesCancelled:presses withEvent:event]; }

#pragma mark On-screen keyboard

- (void)screenTyped:(NSString*)text {
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,text]{
        GameViewController* current=weakSelf;if(!current||![current->gameView wantsText])return;
        if(!text)[current->gameView sendKey:51 down:YES text:@"" plain:@"" modifiers:0];
        else if([text isEqualToString:@"\n"])[current->gameView sendKey:36 down:YES text:@"\r" plain:@"\r" modifiers:0];
        else [current->gameView sendKey:0 down:YES text:text plain:text modifiers:0];
    });
}
// Closing the keyboard finishes the text box, or it would come straight back.
- (void)screenKeyboardDismissed {
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf]{
        GameViewController* current=weakSelf;
        if(!current)return;
        if([current->gameView wantsText])[current->gameView sendKey:53 down:YES text:@"" plain:@"" modifiers:0];
        if(!current.presentedViewController)[current becomeFirstResponder]; // a keyboard connected later needs it
    });
}
- (void)updateScreenKeyboard {
    const BOOL wanted=[gameView wantsText]&&!input.keyboardConnected;
    if(wanted==typing.isFirstResponder)return;
    if(wanted)[typing becomeFirstResponder];else{[typing close];[self becomeFirstResponder];}
}
- (void)screenKeyboardMoved:(NSNotification*)note {
    if(!gameView)return;
    const CGRect end=[note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
#if TARGET_OS_VISION
    (void)end;const CGRect keyboard=CGRectZero; // the headset's keyboard floats apart from the window
#else
    const CGRect keyboard=[self.view convertRect:end fromCoordinateSpace:self.view.window.windowScene.screen.coordinateSpace];
#endif
    const CGFloat height=self.view.bounds.size.height,hidden=typing.isFirstResponder?bf::ios::hiddenByKeyboard(CGRectGetMinY(keyboard),CGRectGetMaxY(keyboard),height):0;
    const CGFloat lift=bf::ios::liftForKeyboard(height-openbf42PointerLocation.y,height,hidden);
    [UIView animateWithDuration:.25 animations:^{self->gameView.transform=CGAffineTransformMakeTranslation(0,-lift);}];
}

#pragma mark Mouse, controller and touch

- (void)hover:(UIHoverGestureRecognizer*)gesture {
    if([self rawPointer]||![gameView wantsPointer])return;
#if TARGET_OS_VISION
    // The headset reports hovers that are not a real pointer; with a controller they kept
    // pulling the menu pointer back from the stick (0.20.2). Counted in the status line.
    ++windowHovers;if([self controllerConnected])return;
#endif
    const CGPoint p=[gesture locationInView:gameView],point=CGPointMake(p.x,gameView.bounds.size.height-p.y);
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,point]{
        GameViewController* current=weakSelf;
        if(current&&[current->gameView wantsPointer])[current->gameView placePointer:point dragging:NO];
    });
}
// A finger, or an unlocked iPad pointer, works like the mouse in menus.
- (void)touch:(UITouch*)touch phase:(UITouchPhase)phase {
    ++windowTouches; // counted in the status line: on the headset a look and a pinch (or A) arrives here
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
- (CAMetalLayer*)gameLayer { return [gameView.layer isKindOfClass:CAMetalLayer.class]?(CAMetalLayer*)gameView.layer:nil; }
// The list of actions and their buttons; choosing one waits for the button to put it on.
- (void)showControllerButtons {
    UIAlertController* list=[UIAlertController alertControllerWithTitle:@"Controller buttons"
        message:@"Choose an action, then press the button you want for it. If that button had another action, the two swap."
        preferredStyle:UIAlertControllerStyleAlert];
    for(int a=0;a<int(bf::ios::PadAction::Count);++a){
        const auto action=bf::ios::PadAction(a);
        NSString* title=[NSString stringWithFormat:@"%s: %s",bf::ios::padActionName(action),bf::ios::padButtonName(padLayout.buttons[size_t(a)])];
        [list addAction:[UIAlertAction actionWithTitle:title style:UIAlertActionStyleDefault handler:^(UIAlertAction*){[self waitForButtonFor:action];}]];
    }
    [list addAction:[UIAlertAction actionWithTitle:@"Reset to default" style:UIAlertActionStyleDestructive handler:^(UIAlertAction*){
        [self savePadLayout:bf::ios::PadLayout::standard()];[self showControllerButtons];
    }]];
    [list addAction:[UIAlertAction actionWithTitle:@"Close" style:UIAlertActionStyleCancel handler:nil]];
    [self presentViewController:list animated:YES completion:nil];
}
- (void)savePadLayout:(const bf::ios::PadLayout&)layout {
    padLayout=layout;[NSUserDefaults.standardUserDefaults setObject:@(layout.save().c_str()) forKey:@"iosPadLayout"];
    std::cout<<"[controller] layout "<<layout.save()<<std::endl;
}
- (void)waitForButtonFor:(bf::ios::PadAction)action {
    GCExtendedGamepad* pad=GCController.current.extendedGamepad;
    if(!pad)for(GCController* controller in GCController.controllers)if((pad=controller.extendedGamepad))break;
    if(!pad){
        UIAlertController* none=[UIAlertController alertControllerWithTitle:@"No controller" message:@"Connect a controller first."
            preferredStyle:UIAlertControllerStyleAlert];
        [none addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleCancel handler:^(UIAlertAction*){[self showControllerButtons];}]];
        [self presentViewController:none animated:YES completion:nil];return;
    }
    UIAlertController* wait=[UIAlertController alertControllerWithTitle:[NSString stringWithFormat:@"%s",bf::ios::padActionName(action)]
        message:@"Press the button you want for it." preferredStyle:UIAlertControllerStyleAlert];
    __block NSTimer* timer=nil;
    // Buttons already down when the question opens (the one that chose it) don't count until let go.
    __block auto before=padButtonsDown(pad);
    timer=[NSTimer scheduledTimerWithTimeInterval:.05 repeats:YES block:^(NSTimer*){
        GCExtendedGamepad* now=GCController.current.extendedGamepad?:pad;const auto down=padButtonsDown(now);
        for(size_t b=0;b<down.size();++b)if(down[b]&&!before[b]){
            [timer invalidate];auto layout=padLayout;layout.assign(action,bf::ios::PadButton(b));[self savePadLayout:layout];
            [wait dismissViewControllerAnimated:YES completion:^{[self showControllerButtons];}];return;
        }
        before=down;
    }];
    [wait addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction*){[timer invalidate];[self showControllerButtons];}]];
    [self presentViewController:wait animated:YES completion:nil];
}
- (void)loadPadLayout {
    NSString* saved=[NSUserDefaults.standardUserDefaults stringForKey:@"iosPadLayout"];
    padLayout=bf::ios::PadLayout::load(saved.UTF8String?:"");
}
// True only on the frame a held state goes down.
- (bool)pressedNow:(const char*)name down:(bool)down {
    if(!down){padHeld.erase(name);return false;}
    return padHeld.insert(name).second;
}
// Every button of the controller, triggers counting above 0.3.
static std::array<bool,size_t(bf::ios::PadButton::Count)> padButtonsDown(GCExtendedGamepad* pad){
    using B=bf::ios::PadButton;std::array<bool,size_t(B::Count)> down{};
    auto set=[&](B b,bool value){down[size_t(b)]=value;};
    set(B::A,pad.buttonA.pressed);set(B::B,pad.buttonB.pressed);set(B::X,pad.buttonX.pressed);set(B::Y,pad.buttonY.pressed);
    set(B::LeftShoulder,pad.leftShoulder.pressed);set(B::RightShoulder,pad.rightShoulder.pressed);
    set(B::LeftTrigger,pad.leftTrigger.value>.3f);set(B::RightTrigger,pad.rightTrigger.value>.3f);
    set(B::LeftStick,pad.leftThumbstickButton.pressed);set(B::RightStick,pad.rightThumbstickButton.pressed);
    set(B::Up,pad.dpad.up.pressed);set(B::Down,pad.dpad.down.pressed);set(B::Left,pad.dpad.left.pressed);set(B::Right,pad.dpad.right.pressed);
    set(B::Menu,pad.buttonMenu.pressed);set(B::Options,pad.buttonOptions.pressed);
    return down;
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
    const auto down=padButtonsDown(pad);
    auto held=[&](bf::ios::PadAction action){return down[size_t(padLayout.buttons[size_t(action)])];};
    Renderer* world=gameView.renderer;const bool online=world&&world->remoteWorld;
    if(world)world->padMove=float2{0,0}; // set below in a local game
    if(world&&world->photo.active){ // photo mode (0.18.0): the left stick flies, the right one turns, A saves, B leaves
        [self releaseGameButtons]; // the game's buttons held when it began let go (each frame: nothing after the first)
        world->photo.stickX=pad.leftThumbstick.xAxis.value;world->photo.stickY=pad.leftThumbstick.yAxis.value;
        const auto turn=bf::ios::padLook(pad.rightThumbstick.xAxis.value,pad.rightThumbstick.yAxis.value,dt,setupView.lookSpeed,setupView.invertLook);
        [self look:CGVectorMake(turn.x,turn.y)];
        if([self pressed:"photoSave" button:pad.buttonA])[gameView photoSave];
        if(b)[gameView setPhotoMode:NO];
        return;
    }
    if([gameView watchingReplay]){ // a match replay (0.23.0): the sticks fly and turn the camera
        [self releaseGameButtons];
        const auto turn=bf::ios::padLook(pad.rightThumbstick.xAxis.value,pad.rightThumbstick.yAxis.value,dt,setupView.lookSpeed,setupView.invertLook);
        if(turn.x!=0||turn.y!=0)[gameView movePointer:CGVectorMake(turn.x,turn.y) dragging:YES];
        [gameView flyReplayX:pad.leftThumbstick.xAxis.value y:pad.leftThumbstick.yAxis.value
            down:pad.leftTrigger.value>.3f up:pad.rightTrigger.value>.3f fast:pad.leftThumbstickButton.pressed];
        if([self pressed:"replayPause" button:pad.buttonA])[gameView pauseMatchReplay:nil];
        if([self pressed:"replayCamera" button:pad.buttonX])[gameView nextReplayCamera];
        if([self pressed:"replayHide" button:pad.buttonY])[gameView toggleReplayControls:nil];
        if([self pressed:"lb" button:pad.leftShoulder])[gameView stepReplaySpeed:-1];
        if([self pressed:"rb" button:pad.rightShoulder])[gameView stepReplaySpeed:1];
        if([self pressed:"replayBack" button:pad.dpad.left])[gameView rewindReplayBy:10];
        else if(b)[gameView closeMatchReplay:nil];
        return;
    }
#if TARGET_OS_VISION
    // Both sticks clicked together open or close the surround (0.21.0).
    if([self pressedNow:"surround" down:pad.leftThumbstickButton.pressed&&pad.rightThumbstickButton.pressed])openbf42ToggleSurround();
#endif
    switch(menuButton.update(held(bf::ios::PadAction::Menu),CACurrentMediaTime())){ // tap: spawn menu, hold: main menu
        case bf::ios::TapOrHold::Result::Tap:[self tapKey:36];break;
        case bf::ios::TapOrHold::Result::Hold:[self tapKey:53];break;
        case bf::ios::TapOrHold::Result::None:break;
    }
    lastStickX=pad.leftThumbstick.xAxis.value;lastStickY=pad.leftThumbstick.yAxis.value; // for the status line
    // What opened Battle Royale's inventory closes it too; asked for each time, so that the opening press is not the closing one.
    const bool packButton=[self pressedNow:"pack" down:held(bf::ios::PadAction::Kit)||held(bf::ios::PadAction::Scoreboard)];
    if(menu){
        if(packButton&&world&&world->royalePack)[self tapKey:34];
        [self look:CGVectorMake(curve(pad.leftThumbstick.xAxis.value)*dt*900,-curve(pad.leftThumbstick.yAxis.value)*dt*900)];
        if(pad.buttonA.pressed!=padFire){padFire=pad.buttonA.pressed;[self button:0 source:1 down:padFire];}
        if(b)[self tapKey:53];
        if([self pressed:"rb" button:pad.rightShoulder])[gameView sendWheel:-1];
        if([self pressed:"lb" button:pad.leftShoulder])[gameView sendWheel:1];
    }else{
        using A=bf::ios::PadAction;
        // Online the stick still presses W, A, S and D; in a local game the renderer takes its amount.
        if(online){frame.moveX=pad.leftThumbstick.xAxis.value;frame.moveY=pad.leftThumbstick.yAxis.value;}
        else if(world){const auto share=bf::ios::stickShare(pad.leftThumbstick.xAxis.value,pad.leftThumbstick.yAxis.value);world->padMove=float2{share.x,share.y};}
        frame.crouch=held(A::Crouch);frame.use=held(A::Use);frame.jump=held(A::Jump);frame.reload=held(A::Reload);
        frame.kit=held(A::Kit);frame.map=held(A::Map);frame.parachute=held(A::Parachute);frame.prone=held(A::Prone);
        frame.camera=held(A::Camera);
        const auto turn=bf::ios::padLook(pad.rightThumbstick.xAxis.value,pad.rightThumbstick.yAxis.value,dt,setupView.lookSpeed,setupView.invertLook);
        [self look:CGVectorMake(turn.x,turn.y)];
        if([self pressedNow:"next" down:held(A::NextWeapon)])[gameView sendWheel:1];
        if([self pressedNow:"previous" down:held(A::PreviousWeapon)])[gameView sendWheel:-1];
        const bool fire=held(A::Fire),alternate=held(A::AlternateFire);
        if(fire!=padFire){padFire=fire;[self button:0 source:1 down:fire];}
        if(alternate!=padAltFire){padAltFire=alternate;[self button:1 source:1 down:alternate];}
    }
    auto wanted=bf::ios::padKeys(frame);if(!menu&&held(bf::ios::PadAction::Scoreboard))wanted.insert(48); // scoreboard
    const auto before=padDown;padDown=wanted;
    for(const auto code:before)if(!wanted.count(code))[self hold:code source:1 down:NO];
    for(const auto code:wanted)if(!before.count(code))[self hold:code source:1 down:YES];
}
// Rumble follows what the player feels in the game: silent in menus, when off, and away from the game.
- (void)pollRumble:(double)dt {
    if(!rumble)rumble=[OpenBF42Rumble new];
    Renderer* world=gameView.renderer;
    if(!world||savedChoice(@"iosRumble",1,2)==0){ // a fresh mix later: what happened meanwhile never rumbles
        rumbleMix=bf::ios::RumbleMix{};[rumble setGrips:0 trigger:0];return;
    }
    auto feedback=[world playerFeedback];
    if([gameView wantsPointer]||[gameView wantsText])feedback.playing=false; // a menu or the chat is over the game
    const auto motors=rumbleMix.update(feedback,dt);
    [rumble setGrips:motors.grips trigger:motors.trigger];
}
// Gyro aiming adds to the right stick: the controller's sensor or the device's own, by the first screen's choice.
static GCController* gyroController(){
    GCController* current=GCController.current;if(current.motion)return current;
    for(GCController* controller in GCController.controllers)if(controller.motion)return controller;
    return nil;
}
- (void)stopDeviceMotion { if(deviceMotion.deviceMotionActive)[deviceMotion stopDeviceMotionUpdates]; }
// Polling stops behind dialogs: the motors and the device's gyro stop with it.
- (void)quietDevices { rumbleMix=bf::ios::RumbleMix{};[rumble stop];[self stopDeviceMotion]; }
- (void)pollGyro:(double)dt {
    const NSInteger source=savedChoice(@"iosGyro",0,3);
    Renderer* world=gameView.renderer;
    if(source!=2||!world||[gameView wantsPointer]||[gameView wantsText])[self stopDeviceMotion]; // only while playing
    if(source==0||!world||[gameView wantsPointer]||[gameView wantsText]||dt<=0)return;
    GCExtendedGamepad* pad=GCController.current.extendedGamepad;
    if(!pad)for(GCController* controller in GCController.controllers)if((pad=controller.extendedGamepad))break;
    const bool aiming=(pad&&pad.leftTrigger.value>.3f)||mouseRight; // the same test as alternate fire
    bf::ios::GyroReading reading;
    if(source==1){
        GCMotion* motion=gyroController().motion;if(!motion)return;
        if(motion.sensorsRequireManualActivation&&!motion.sensorsActive)motion.sensorsActive=YES;
        reading.rate={motion.rotationRate.x,motion.rotationRate.y,motion.rotationRate.z};
        if(motion.hasGravityAndUserAcceleration)padGravity={motion.gravity.x,motion.gravity.y,motion.gravity.z};
        else{ // only raw acceleration: gravity is what stays when it is smoothed over a tenth of a second
            const double k=dt/(.1+dt);const double raw[3]={motion.acceleration.x,motion.acceleration.y,motion.acceleration.z};
            for(int i=0;i<3;++i)padGravity[i]+=(raw[i]-padGravity[i])*k;
        }
        reading.gravity=padGravity;reading.screenRight={1,0,0};
    }else{
#if TARGET_OS_VISION
        return; // no gyro aiming on the headset
#endif
        if(!deviceMotion)deviceMotion=[CMMotionManager new];
        if(!deviceMotion.deviceMotionAvailable)return;
        if(!deviceMotion.deviceMotionActive){deviceMotion.deviceMotionUpdateInterval=1./100;[deviceMotion startDeviceMotionUpdates];}
        CMDeviceMotion* now=deviceMotion.deviceMotion;if(!now)return;
        reading.rate={now.rotationRate.x,now.rotationRate.y,now.rotationRate.z};
        reading.gravity={now.gravity.x,now.gravity.y,now.gravity.z};
        reading.screenRight=bf::ios::deviceScreenRight(self.view.window.windowScene.interfaceOrientation==UIInterfaceOrientationLandscapeLeft);
    }
    if(!bf::ios::gyroActive(int(savedChoice(@"iosGyroWhen",0,2)),aiming))return;
    const auto degrees=bf::soldierLookDegreesPerCount(world->mouseSettings.sensitivity);
    const double speeds[]={.5,1,2};
    const auto turn=bf::ios::gyroLook(reading,dt,degrees.yaw,degrees.pitch,speeds[savedChoice(@"iosGyroSpeed",1,3)],setupView.invertLook);
    if(turn.x!=0||turn.y!=0)[self look:CGVectorMake(turn.x,turn.y)];
}
- (void)releaseController {
    if(gameView.renderer){gameView.renderer->padMove=float2{0,0};gameView.renderer->photo.stickX=gameView.renderer->photo.stickY=0;} // a controller gone: photo mode's camera stops too
    padHeld.clear();[self releaseGameButtons];
}
// The fire buttons and the game's own buttons let go (a press's edge, padHeld, kept).
- (void)releaseGameButtons {
    if(padFire){padFire=false;[self button:0 source:1 down:NO];}
    if(padAltFire){padAltFire=false;[self button:1 source:1 down:NO];}
    const auto before=padDown;padDown.clear();
    for(const auto code:before)[self hold:code source:1 down:NO];
}
- (void)releaseHeld {
    if(!gameView)return;
    for(const auto code:held.releaseAll(0))[self send:code down:NO];
    for(const auto code:held.releaseAll(2))[self send:code down:NO];
    for(const auto code:taps.due(INFINITY))[self send:code down:NO];
    mouseLeft=mouseRight=touchDown=false;modifiers=0;router.clear();repeats.clear();[input clearMouse];
}
- (void)finishTaps { for(const auto code:taps.due(CACurrentMediaTime()))[self send:code down:NO]; }
// While a prompt is up, its text fields get the keyboard and the pointer, not the game.
- (bool)updateModal {
    const bool now=self.presentedViewController!=nil;
    if(now!=modal){
        modal=now;pending.clear();[self releaseHeld];[self releaseController];[self setNeedsUpdateOfPrefersPointerLocked];
        if(!now&&!typing.isFirstResponder)[self becomeFirstResponder];
    }
    return modal;
}
- (void)pollDevices {
    if(!link||[self updateModal]){[self quietDevices];return;} // a dialog or a stopped game: nothing keeps rumbling
    const CFTimeInterval now=CACurrentMediaTime();const double dt=std::min(.1,now-lastPoll);lastPoll=now;
    __weak GameViewController* weakSelf=self;
    pending.push_back([weakSelf,dt]{[weakSelf finishTaps];[weakSelf repeatHeldKey];[weakSelf pollMouse];[weakSelf pollController:dt];[weakSelf pollRumble:dt];[weakSelf pollGyro:dt];[weakSelf updateScreenKeyboard];});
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
#if TARGET_OS_VISION
    if(!active&&openbf42SurroundKeepsRunning()){std::cout<<"[surround] the window is in the background; the game runs on"<<std::endl;return;}
#endif
    link.paused=!active;
    if(!gameView)return;
    Renderer* world=gameView.renderer->frontBackdrop?gameView.renderer->frontBackdrop:gameView.renderer;
    if(active){
        world->previous=gameView.renderer->previous=std::chrono::steady_clock::now();lastTick=lastPoll=CACurrentMediaTime();
        [gameView resumeSound];[gameView setGameFocused:YES];if([gameView isFirstPerson])[gameView requestMouseCapture];
        [self setNeedsUpdateOfPrefersPointerLocked];if(!self.presentedViewController&&!typing.isFirstResponder)[self becomeFirstResponder];
    }else{
        pending.clear();[self releaseHeld];[self releaseController];touchDown=false;
        // iOS suspends the app soon after this, so a local round pauses instead of running on a timer.
        [gameView setGameFocused:NO];[gameView stopHostedTimer];[gameView suspendSound];
    }
}
- (void)stopWith:(NSString*)message {
    [self quietDevices];[link invalidate];link=nil;stats.text=[@" Stopped: " stringByAppendingString:message];
    [self setNeedsUpdateOfPrefersPointerLocked];std::cerr<<"Stopped: "<<message.UTF8String<<std::endl;
    NSAlert* alert=[NSAlert new];alert.messageText=@"The game stopped";
    alert.informativeText=[message stringByAppendingString:@"\n\nClose the app and open it again."];[alert runModal];
}
- (void)tick:(CADisplayLink*)sender {
    (void)sender;if(inTick)return; // the loading screen lets the run loop turn inside a frame
    inTick=true;
    const CFTimeInterval now=CACurrentMediaTime();
    windowWorst=std::max(windowWorst,now-lastTick);bf::setDisplayFrame(now-lastTick);lastTick=now;
    try{
        [self pollDevices];[self updateTouchControls];[self updateHeadMotion];[self updateReplays];[self drainInput];
        if(link)[gameView draw];
    }catch(const std::exception& e){inTick=false;[self stopWith:[NSString stringWithUTF8String:e.what()]?:@"Unknown error"];return;}
    inTick=false;
    windowBusy+=CACurrentMediaTime()-now;++windowFrames;checkWeatherSounds();
    const double elapsed=now-windowStart;if(elapsed<1)return;
    const uint64_t finished=gpuFrames.exchange(0),gpuTime=gpuMicroseconds.exchange(0);
    const double wait=gameView.drawableWait;gameView.drawableWait=0;
    const double busy=windowFrames?1000*takeGpuBusy()/windowFrames:0; // what a frame really costs the GPU
    [self keepSteady:windowFrames busy:busy];[self stepProfile:busy];
    NSString* line=[NSString stringWithFormat:@"%.0f fps  game %.1f ms  gpu %.1f ms (busy %.1f)  wait %.1f ms  worst %.0f ms  memory %.0f MB  (%.0f MB left)  %.0fx%.0f",
        windowFrames/elapsed,1000*(windowBusy-wait)/windowFrames,finished?gpuTime/1000./finished:0.,busy,1000*wait/windowFrames,
        1000*windowWorst,megabytes(footprintBytes()),megabytes(os_proc_available_memory()),gameView.drawableSize.width,gameView.drawableSize.height];
    if(const uint64_t passes=cloudFrames.exchange(0),cloudTime=cloudMicroseconds.exchange(0);passes)
        line=[line stringByAppendingFormat:@"  clouds %.1f ms (%d steps)",cloudTime/1000./passes,cloudFewestSteps.exchange(1<<20)];
    if(const uint64_t passes=reflectionFrames.exchange(0),reflectTime=reflectionMicroseconds.exchange(0);passes)
        line=[line stringByAppendingFormat:@"  reflect %.1f ms",reflectTime/1000./passes];
    if(scenePictures)
        line=[line stringByAppendingFormat:@"  soldiers %.0f (bent %.0f)  trees %.0f  ground %.0fk",double(sceneSoldiers)/scenePictures,double(sceneBent)/scenePictures,
            double(sceneTrees)/scenePictures,double(sceneGround)/scenePictures/1000];
    scenePictures=sceneSoldiers=sceneBent=sceneTrees=sceneGround=0;
    NSString* devices=[NSString stringWithFormat:@"keyboard %@  mouse %@  controller %@  pointer %@  mouse %.0f moves/s  hover %.0f/s  touches %.0f/s  stick %.2f,%.2f  at %.0f,%.0f",input.keyboardConnected?@"yes":@"no",
        input.mouseConnected?@"yes":@"no",[self controllerConnected]?@"yes":@"no",[self pointerLocked]?@"locked":@"free",windowMoves/elapsed,windowHovers/elapsed,windowTouches/elapsed,lastStickX,lastStickY,openbf42PointerLocation.x,openbf42PointerLocation.y];
    const std::string problem=gameView.renderer->previewProblem;
    NSString* detail=problem.empty()?(self.view.window.subtitle?:@""):[NSString stringWithUTF8String:problem.c_str()];
    // Problems and menu status always show; the numbers only when asked for.
    NSString* message=detail.length&&(!problem.empty()||[gameView wantsPointer])?detail:@"";
    stats.text=setupView.showStats?[NSString stringWithFormat:@" %@ \n %@%@%@",line,devices,detail.length?@"\n ":@"",detail]:message;
    if(detail.length&&![detail isEqualToString:shownDetail?:@""]){shownDetail=detail;std::cout<<"[status] "<<detail.UTF8String<<std::endl;}
    const std::string off=bf::clientSwitches().offList(); // the console's test switches turned off, for comparing
    std::cout<<"[frame] "<<line.UTF8String<<(off.empty()?"":"  off: "+off)<<std::endl<<"[input] "<<devices.UTF8String<<std::endl;
    windowMoves=0;windowHovers=0;windowTouches=0;windowFrames=0;windowBusy=windowWorst=0;windowStart=now;
}
- (void)didReceiveMemoryWarning { [super didReceiveMemoryWarning];logMemory("iOS LOW-MEMORY WARNING"); }
@end

@interface SceneDelegate : UIResponder<UIWindowSceneDelegate>
@property(nonatomic,strong) UIWindow* window;
@end
void openbf42StartProfile(){[gameController startProfile];}

@implementation SceneDelegate
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)session;(void)options;
    UIWindowScene* windowScene=(UIWindowScene*)scene;
#if TARGET_OS_VISION
    const CGSize pixels=CGSizeMake(2560,1440); // a 16:9 window; the drawable follows the window's real size
    windowScene.sizeRestrictions.minimumSize=CGSizeMake(1280,720);
#else
    const CGSize pixels=windowScene.screen.nativeBounds.size;
#endif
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
#if TARGET_OS_VISION
        // The headset ignores the layer's HUD request in a window (0.20.2), so also ask Metal
        // itself before it starts. Read at launch: the switch takes effect on the next start.
        if(savedChoice(@"iosMetalHud",0,2)==1){setenv("MTL_HUD_ENABLED","1",1);std::cout<<"[graphics] Metal HUD asked for at launch"<<std::endl;}
#endif
        logMemory("launch");
        return UIApplicationMain(argc,argv,nil,NSStringFromClass(AppDelegate.class));
    }
}
