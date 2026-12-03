// SPDX-License-Identifier: GPL-3.0-or-later
// Copies a picked Battlefield 1942 or mod folder into the app's Data folder.
#pragma once
#import <Foundation/Foundation.h>
#include <filesystem>

// progress and done are called on the main queue. The copy goes to a temporary
// folder first, so a failure never leaves a half-copied game in Data.
void openbf42ImportFolder(NSURL* picked,const std::filesystem::path& data,
    void (^progress)(NSString* text),void (^done)(BOOL ok,NSString* message));
// Removes temporary folders left by an import the app was closed during.
void openbf42CleanImports(const std::filesystem::path& data);
