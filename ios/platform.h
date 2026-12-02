// SPDX-License-Identifier: GPL-3.0-or-later
// Stand-ins for the few AppKit names the shared renderer uses.
#pragma once
#import <UIKit/UIKit.h>
#include <array>
#include <cstdint>

// Landscape pixel size of the screen, filled in on the main thread at launch.
extern std::array<uint32_t,2> openbf42DisplayPixels;

// Called on a Metal thread with the GPU time of each finished frame, in seconds.
void openbf42GpuFrame(double seconds);

// The Mac window subtitle carries round status. The test app shows it as text.
@interface UIWindow (OpenBF42)
@property(nonatomic,copy) NSString* subtitle;
@end

// Vehicle radio playback, backed by AVAudioPlayer.
@interface OpenBF42Sound : NSObject
- (instancetype)initWithContentsOfURL:(NSURL*)url byReference:(BOOL)byReference;
- (BOOL)play;
- (void)stop;
@property(nonatomic) float volume;
@property(nonatomic,readonly) BOOL playing;
@property(nonatomic,readonly) NSTimeInterval currentTime;
@end
#define NSSound OpenBF42Sound
