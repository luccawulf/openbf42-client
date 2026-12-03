// SPDX-License-Identifier: GPL-3.0-or-later
#import "desktop_input_reader.h"
#import <GameController/GameController.h>

@implementation DesktopInputReader { bf::ios::DesktopInput input; }
- (BOOL)keyboardConnected { return GCKeyboard.coalescedKeyboard!=nil; }
- (BOOL)mouseConnected { return [GCMouse mice].count>0; }
- (void)start {
    NSNotificationCenter* center=NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(keyboardArrived:) name:GCKeyboardDidConnectNotification object:nil];
    [center addObserver:self selector:@selector(mouseArrived:) name:GCMouseDidConnectNotification object:nil];
    [center addObserver:self selector:@selector(deviceLeft:) name:GCKeyboardDidDisconnectNotification object:nil];
    [center addObserver:self selector:@selector(deviceLeft:) name:GCMouseDidDisconnectNotification object:nil];
    [self attachKeyboard:GCKeyboard.coalescedKeyboard];
    for(GCMouse* mouse in [GCMouse mice])[self attachMouse:mouse];
}
- (void)dealloc { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)keyboardArrived:(NSNotification*)note { (void)note;[self attachKeyboard:GCKeyboard.coalescedKeyboard]; }
- (void)mouseArrived:(NSNotification*)note { [self attachMouse:note.object]; }
// A key or button that was down when its device left would never report going up.
- (void)deviceLeft:(NSNotification*)note { (void)note;[self clear]; }
- (void)clear { input.clear(); }
- (bf::ios::DesktopFrame)takeFrame { return input.take(); }

// Both device types call their handlers on the main queue by default.
- (void)attachKeyboard:(GCKeyboard*)keyboard {
    __weak DesktopInputReader* weakSelf=self;
    keyboard.keyboardInput.keyChangedHandler=^(GCKeyboardInput*,GCControllerButtonInput*,GCKeyCode code,BOOL down){
        if(DesktopInputReader* reader=weakSelf)reader->input.key(long(code),down);
    };
}
- (void)attachMouse:(GCMouse*)mouse {
    __weak DesktopInputReader* weakSelf=self;
    GCMouseInput* buttons=mouse.mouseInput;
    buttons.mouseMovedHandler=^(GCMouseInput*,float dx,float dy){
        if(DesktopInputReader* reader=weakSelf)reader->input.mouseMoved(dx,dy);
    };
    buttons.leftButton.pressedChangedHandler=^(GCControllerButtonInput*,float,BOOL down){
        if(DesktopInputReader* reader=weakSelf)reader->input.mouseButton(0,down);
    };
    buttons.rightButton.pressedChangedHandler=^(GCControllerButtonInput*,float,BOOL down){
        if(DesktopInputReader* reader=weakSelf)reader->input.mouseButton(1,down);
    };
    buttons.scroll.valueChangedHandler=^(GCControllerDirectionPad*,float x,float y){
        if(DesktopInputReader* reader=weakSelf)reader->input.scrollAxes(x,y);
    };
}
@end
