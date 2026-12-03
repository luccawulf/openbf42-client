// SPDX-License-Identifier: GPL-3.0-or-later
// Feeds DesktopInput from a hardware keyboard and mouse. Main thread only.
#pragma once
#import <Foundation/Foundation.h>
#include "desktop_input.hpp"

@interface DesktopInputReader : NSObject
@property(nonatomic,readonly) BOOL keyboardConnected;
@property(nonatomic,readonly) BOOL mouseConnected;
// Attaches to devices already connected and to any that connect later.
- (void)start;
- (void)clear;
- (bf::ios::DesktopFrame)takeFrame;
@end
