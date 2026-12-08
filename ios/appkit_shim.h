// SPDX-License-Identifier: GPL-3.0-or-later
// Small iOS stand-ins for the AppKit names the shared Mac view uses, so that
// TerrainView and its menu, join and chat code compile unchanged. Only what
// that code touches is here. Event locations keep AppKit's y-up convention.
#pragma once
#import <UIKit/UIKit.h>

#define NSPoint CGPoint
#define NSSize CGSize
#define NSRect CGRect
#define NSMakePoint CGPointMake
#define NSMakeSize CGSizeMake
#define NSMakeRect CGRectMake
#define NSZeroPoint CGPointZero
#define NSZeroRect CGRectZero
#define NSMidX CGRectGetMidX
#define NSMidY CGRectGetMidY
#define NSMaxY CGRectGetMaxY
#define NSIsEmptyRect CGRectIsEmpty
#define NSPointInRect(point,rect) CGRectContainsPoint(rect,point)
#define NSWindow UIWindow
#define NSView UIView

#define NSEventTypeLeftMouseDown 1
#define NSEventTypeLeftMouseUp 2
#define NSEventTypeMouseMoved 5
#define NSEventTypeKeyDown 10
#define NSEventTypeKeyUp 11
#define NSEventTypeFlagsChanged 12
#define NSEventMaskAny NSUIntegerMax
#define NSEventModifierFlagCapsLock (NSUInteger(1)<<16)
#define NSEventModifierFlagShift (NSUInteger(1)<<17)
#define NSEventModifierFlagControl (NSUInteger(1)<<18)
#define NSEventModifierFlagOption (NSUInteger(1)<<19)
#define NSEventModifierFlagCommand (NSUInteger(1)<<20)

#define NSEvent OpenBF42Event
@interface OpenBF42Event : NSObject
@property(nonatomic) NSUInteger type;
@property(nonatomic) unsigned short keyCode;             // Mac virtual key code
@property(nonatomic,copy) NSString* characters;
@property(nonatomic,copy) NSString* charactersIgnoringModifiers;
@property(nonatomic) NSUInteger modifierFlags;
@property(nonatomic) BOOL isARepeat;
@property(nonatomic) BOOL keyIsDown;                     // for modifier keys
@property(nonatomic) NSInteger buttonNumber;
@property(nonatomic) NSInteger clickCount;
@property(nonatomic) CGFloat deltaX,deltaY,scrollingDeltaY;
@property(nonatomic) BOOL isDirectionInvertedFromDevice;
@property(nonatomic) CGPoint locationInWindow;
@end

// NSApp: the app is always running; the loading screen's event pump gives iOS a
// moment to deliver input and then lets the app drain its own queue.
#define NSApp (OpenBF42App.shared)
@interface OpenBF42App : NSObject
@property(class,readonly) OpenBF42App* shared;
@property(nonatomic,readonly) BOOL running;
@property(nonatomic,readonly) BOOL isActive;
@property(nonatomic,strong) OpenBF42Event* currentEvent;
@property(nonatomic,copy) void (^pump)(void);
// The game's Quit (0.22.9): the app's own menu takes over, on the next turn of the main queue (terminate: is called
// from inside a frame). Without it terminate: only sends the app to the background, as before.
@property(nonatomic,copy) void (^quit)(void);
- (OpenBF42Event*)nextEventMatchingMask:(NSUInteger)mask untilDate:(NSDate*)date inMode:(NSRunLoopMode)mode dequeue:(BOOL)dequeue;
- (void)sendEvent:(OpenBF42Event*)event;
- (void)terminate:(id)sender;
@end

#define NSPasteboardTypeString @"public.utf8-plain-text"
#define NSPasteboard OpenBF42Pasteboard
@interface OpenBF42Pasteboard : NSObject
@property(class,readonly) OpenBF42Pasteboard* generalPasteboard;
- (NSString*)stringForType:(NSString*)type;
@end

#define NSSecureTextField OpenBF42SecureField
@interface OpenBF42SecureField : UIView
@property(nonatomic,copy) NSString* placeholderString;
@property(nonatomic,copy) NSString* stringValue;
@end

#define NSModalResponse NSInteger
#define NSAlertFirstButtonReturn NSInteger(1000)
#define NSAlert OpenBF42Alert
// Shown as a UIAlertController. Never blocks: runModal returns at once, so it is
// only for messages whose answer does not matter.
@interface OpenBF42Alert : NSObject
@property(nonatomic,copy) NSString* messageText;
@property(nonatomic,copy) NSString* informativeText;
@property(nonatomic,strong) UIView* accessoryView;       // secure fields become text fields
@property(nonatomic,readonly) UIWindow* window;
- (void)addButtonWithTitle:(NSString*)title;
- (void)beginSheetModalForWindow:(UIWindow*)window completionHandler:(void (^)(NSModalResponse))handler;
- (NSModalResponse)runModal;
@end

// Declared only so the shared class interface parses; menus and trackers are Mac-only.
#define NSMenuItemValidation NSObject
@class OpenBF42Menu,OpenBF42MenuItem,OpenBF42TrackingArea,OpenBF42Cursor;
#define NSMenu OpenBF42Menu
#define NSMenuItem OpenBF42MenuItem
#define NSTrackingArea OpenBF42TrackingArea
#define NSCursor OpenBF42Cursor

// The last known pointer position in the window, y up, and whether the game wants the pointer locked.
extern CGPoint openbf42PointerLocation;
extern BOOL openbf42PointerCaptured;
extern void (^openbf42PointerCaptureChanged)(void);

@interface UIWindow (OpenBF42)
@property(nonatomic,copy) NSString* title;
@property(nonatomic,copy) NSString* subtitle;
@property(nonatomic) BOOL acceptsMouseMovedEvents;
@property(nonatomic,readonly) CGPoint mouseLocationOutsideOfEventStream;
@property(nonatomic,readonly) id attachedSheet;
- (BOOL)makeFirstResponder:(id)responder;
- (void)displayIfNeeded;
- (void)invalidateCursorRectsForView:(UIView*)view;
@end
