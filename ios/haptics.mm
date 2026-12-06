// SPDX-License-Identifier: GPL-3.0-or-later
#import "haptics.h"
#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#import <UIKit/UIKit.h>
#include "rumble_mix.hpp"
#include <cmath>
#include <iostream>

// One motor: a long continuous event, looped, whose strength follows a dynamic intensity.
@interface OpenBF42Motor : NSObject
- (instancetype)initWithEngine:(CHHapticEngine*)engine;
- (void)set:(float)strength;
@end
@implementation OpenBF42Motor {
    CHHapticEngine* engine;id<CHHapticAdvancedPatternPlayer> player;float now;
}
- (instancetype)initWithEngine:(CHHapticEngine*)haptics {
    if(!(self=[super init]))return nil;
    engine=haptics;NSError* error=nil;
    CHHapticEvent* event=[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:@[
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:1],
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:.3f]] relativeTime:0 duration:30];
    CHHapticPattern* pattern=[[CHHapticPattern alloc] initWithEvents:@[event] parameters:@[] error:&error];
    if(pattern)player=[engine createAdvancedPlayerWithPattern:pattern error:&error];
    if(!player){std::cout<<"[rumble] no player: "<<(error?error.localizedDescription.UTF8String:"unknown")<<std::endl;return nil;}
    player.loopEnabled=YES;
    return self;
}
- (void)set:(float)strength {
    strength=std::fmin(1.f,std::fmax(0.f,strength));
    if(strength==now||(strength>0&&now>0&&std::fabs(strength-now)<.02f))return; // only real changes reach the hardware
    if(strength<=0){[player stopAtTime:CHHapticTimeImmediate error:nil];now=0;return;}
    if(now<=0)[player startAtTime:CHHapticTimeImmediate error:nil];
    [player sendParameters:@[[[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl
        value:strength relativeTime:0]] atTime:CHHapticTimeImmediate error:nil];
    now=strength;
}
@end

@implementation OpenBF42Rumble {
    NSMutableArray<CHHapticEngine*>* engines;
    OpenBF42Motor* grips;OpenBF42Motor* trigger;
    __weak GCController* source;BOOL builtForPhone,needsBuild,active;
    BOOL lastHadMotors;CFTimeInterval lastBuild; // a failed build waits (rumble_mix.hpp's rumbleRebuild, 0.18.1)
}
- (instancetype)init {
    if(!(self=[super init]))return nil;
    engines=[NSMutableArray new];needsBuild=YES;lastHadMotors=YES;active=UIApplication.sharedApplication.applicationState==UIApplicationStateActive;
    __weak OpenBF42Rumble* weakSelf=self;
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationWillResignActiveNotification object:nil queue:NSOperationQueue.mainQueue
        usingBlock:^(NSNotification*){OpenBF42Rumble* me=weakSelf;if(me){[me stop];me->active=NO;}}];
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:NSOperationQueue.mainQueue
        usingBlock:^(NSNotification*){OpenBF42Rumble* me=weakSelf;if(me){me->active=YES;me->needsBuild=YES;}}];
    return self;
}
static GCController* rumblingController(){
    GCController* current=GCController.current;if(current.haptics)return current;
    for(GCController* controller in GCController.controllers)if(controller.haptics)return controller;
    return nil;
}
- (CHHapticEngine*)started:(CHHapticEngine*)engine {
    if(!engine)return nil;
    __weak OpenBF42Rumble* weakSelf=self;
    engine.playsHapticsOnly=YES;
    engine.resetHandler=^{dispatch_async(dispatch_get_main_queue(),^{OpenBF42Rumble* me=weakSelf;if(me)me->needsBuild=YES;});};
    engine.stoppedHandler=^(CHHapticEngineStoppedReason){dispatch_async(dispatch_get_main_queue(),^{OpenBF42Rumble* me=weakSelf;if(me)me->needsBuild=YES;});};
    NSError* error=nil;
    if(![engine startAndReturnError:&error]){std::cout<<"[rumble] engine did not start: "<<(error?error.localizedDescription.UTF8String:"unknown")<<std::endl;return nil;}
    [engines addObject:engine];return engine;
}
- (void)teardown {
    grips=nil;trigger=nil;
    for(CHHapticEngine* engine in engines){engine.resetHandler=^{};engine.stoppedHandler=^(CHHapticEngineStoppedReason){};[engine stopWithCompletionHandler:nil];}
    [engines removeAllObjects];
}
- (void)build {
    [self teardown];needsBuild=NO;lastBuild=CACurrentMediaTime();
    GCController* controller=rumblingController();source=controller;builtForPhone=controller==nil;
    if(controller){
        GCDeviceHaptics* haptics=controller.haptics;
        CHHapticEngine* handles=[self started:[haptics createEngineWithLocality:GCHapticsLocalityHandles]];
        if(!handles)handles=[self started:[haptics createEngineWithLocality:GCHapticsLocalityDefault]];
        if(handles)grips=[[OpenBF42Motor alloc] initWithEngine:handles];
        if([haptics.supportedLocalities containsObject:GCHapticsLocalityRightTrigger]) // Xbox impulse triggers
            if(CHHapticEngine* right=[self started:[haptics createEngineWithLocality:GCHapticsLocalityRightTrigger]])trigger=[[OpenBF42Motor alloc] initWithEngine:right];
    }
#if !TARGET_OS_VISION // the headset has no motor of its own
    else if(CHHapticEngine.capabilitiesForHardware.supportsHaptics){ // the iPhone itself
        if(CHHapticEngine* phone=[self started:[[CHHapticEngine alloc] initAndReturnError:nil]])grips=[[OpenBF42Motor alloc] initWithEngine:phone];
    }
#endif
    lastHadMotors=grips||trigger;
    std::cout<<"[rumble] "<<(controller?controller.vendorName.UTF8String?:"controller":"phone")<<(grips?"":" (no motors)")<<(trigger?", with trigger":"")
        <<(lastHadMotors?"":"; trying again in 30 s")<<std::endl;
}
- (void)setGrips:(float)gripsStrength trigger:(float)triggerStrength {
    if(!active)return;
    const bool off=gripsStrength<=0&&triggerStrength<=0;
    if(off&&!grips&&!trigger)return; // nothing to stop, and no need to build anything yet
    GCController* controller=rumblingController();
    const bool changed=controller!=source||(controller==nil)!=builtForPhone;
    if(bf::ios::rumbleRebuild(changed,needsBuild,lastHadMotors,CACurrentMediaTime()-lastBuild))[self build];
    [grips set:gripsStrength];[trigger set:triggerStrength];
}
- (void)stop { [grips set:0];[trigger set:0]; }
@end
