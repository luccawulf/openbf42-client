// SPDX-License-Identifier: GPL-3.0-or-later
// Reads a hardware keyboard and mouse. Main thread only.
#pragma once
#import <Foundation/Foundation.h>
#include "desktop_input.hpp"

@interface DesktopInputReader : NSObject
@property(nonatomic,readonly) BOOL keyboardConnected;
@property(nonatomic,readonly) BOOL mouseConnected;
@property(nonatomic,copy) void (^keyChanged)(long usage,BOOL down); // USB HID usage
@property(nonatomic,copy) void (^keyboardLeft)(void);
@property(nonatomic,copy) void (^mouseArrived)(void);
// Attaches to devices already connected and to any that connect later.
- (void)start;
- (void)clearMouse;
- (bf::ios::DesktopFrame)takeMouseFrame;
@end
