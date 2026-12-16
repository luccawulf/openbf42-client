// SPDX-License-Identifier: GPL-3.0-or-later
// The first screen: play, add game files, and the settings the original menus do not have.
#pragma once
#import <UIKit/UIKit.h>

typedef NS_ENUM(NSInteger,SetupAction) {SetupActionPlay,SetupActionAdd,SetupActionMods,SetupActionKeys,SetupActionMaster,SetupActionLogs,SetupActionControllerButtons,SetupActionCredits,SetupActionReplays,SetupActionMatchReplays};

@interface SetupView : UIView
@property(nonatomic,copy) void (^chosen)(SetupAction action,UIView* button);
@property(nonatomic,copy) NSString* status;
@property(nonatomic,copy) NSString* devices;             // the connected keyboard, mouse and controller
@property(nonatomic) BOOL canPlay;                       // the game files are complete
@property(nonatomic) BOOL busy;                          // copying, removing or starting
@property(nonatomic,strong) UIImage* picture;            // shown darkened behind everything
@property(nonatomic,readonly) BOOL showStats,invertLook;
@property(nonatomic,readonly) float lookSpeed;
- (void)refreshTextureChoices; // after HD textures are added or removed
- (void)refreshGyroChoices;    // when a controller connects or disconnects
@end
