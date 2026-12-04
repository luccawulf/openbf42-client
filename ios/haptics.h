// SPDX-License-Identifier: GPL-3.0-or-later
// Rumble output: the current controller's motors (grips, and the right trigger where it has one),
// or the iPhone's own vibration when no controller can rumble. An iPad has none.
// docs/superpowers/specs/2026-12-04-ios-rumble-gyro-design.md
#pragma once
#import <Foundation/Foundation.h>

@interface OpenBF42Rumble : NSObject
// Strengths from 0 to 1. Call every frame; 0 and 0 stop the motors.
- (void)setGrips:(float)grips trigger:(float)trigger;
- (void)stop;
@end
