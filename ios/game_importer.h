// SPDX-License-Identifier: GPL-3.0-or-later
// Copies a picked Battlefield 1942 or mod folder into the app's Data folder.
#pragma once
#import <Foundation/Foundation.h>
#include <filesystem>

// progress and done are called on the main queue. The copy goes to a temporary
// folder first, so a failure never leaves a half-copied game in Data. HD Remaster
// texture archives go to hdTextures instead of Data, and files the device already
// has are skipped; hdAdded says whether HD textures were copied.
void openbf42ImportFolder(NSURL* picked,const std::filesystem::path& data,const std::filesystem::path& hdTextures,
    void (^progress)(NSString* text),void (^done)(BOOL ok,BOOL hdAdded,NSString* message));
// True when the archive's largest textures are over 1024 px on a side: the HD Remaster's.
// Throws when the archive can't be read, which stops the import with that message.
bool openbf42LooksLikeHdArchive(const std::filesystem::path& archive);
// Removes temporary folders left by an import the app was closed during.
void openbf42CleanImports(const std::filesystem::path& data);
