// SPDX-License-Identifier: GPL-3.0-or-later
#import "desktop_input_reader.h"
#import <GameController/GameController.h>

@implementation DesktopInputReader { bf::ios::DesktopInput mouseInput; }
- (BOOL)keyboardConnected { return GCKeyboard.coalescedKeyboard!=nil; }
- (BOOL)mouseConnected { return [GCMouse mice].count>0; }
- (void)start {
    NSNotificationCenter* center=NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(keyboardCame:) name:GCKeyboardDidConnectNotification object:nil];
    [center addObserver:self selector:@selector(mouseCame:) name:GCMouseDidConnectNotification object:nil];
    [center addObserver:self selector:@selector(keyboardWent:) name:GCKeyboardDidDisconnectNotification object:nil];
    [center addObserver:self selector:@selector(mouseWent:) name:GCMouseDidDisconnectNotification object:nil];
    [self attachKeyboard:GCKeyboard.coalescedKeyboard];
    for(GCMouse* mouse in [GCMouse mice])[self attachMouse:mouse];
}
- (void)dealloc { [NSNotificationCenter.defaultCenter removeObserver:self]; }
- (void)keyboardCame:(NSNotification*)note {
    [self attachKeyboard:[note.object isKindOfClass:GCKeyboard.class]?note.object:GCKeyboard.coalescedKeyboard];
}
- (void)mouseCame:(NSNotification*)note {
    if([note.object isKindOfClass:GCMouse.class])[self attachMouse:note.object];
    if(self.mouseArrived)self.mouseArrived();
}
// A key or button that was down when its device left never reports going up.
- (void)keyboardWent:(NSNotification*)note { (void)note;if(self.keyboardLeft)self.keyboardLeft(); }
- (void)mouseWent:(NSNotification*)note { (void)note;[self clearMouse]; }
- (void)clearMouse { mouseInput.clear(); }
- (bf::ios::DesktopFrame)takeMouseFrame { return mouseInput.take(); }

// Both device types call their handlers on the main queue by default.
- (void)attachKeyboard:(GCKeyboard*)keyboard {
    __weak DesktopInputReader* weakSelf=self;
    keyboard.keyboardInput.keyChangedHandler=^(GCKeyboardInput*,GCControllerButtonInput*,GCKeyCode code,BOOL down){
        DesktopInputReader* reader=weakSelf;if(reader.keyChanged)reader.keyChanged(long(code),down);
    };
}
- (void)attachMouse:(GCMouse*)mouse {
    __weak DesktopInputReader* weakSelf=self;
    GCMouseInput* buttons=mouse.mouseInput;
    buttons.mouseMovedHandler=^(GCMouseInput*,float dx,float dy){
        if(DesktopInputReader* reader=weakSelf)reader->mouseInput.mouseMoved(dx,dy);
    };
    buttons.leftButton.pressedChangedHandler=^(GCControllerButtonInput*,float,BOOL down){
        if(DesktopInputReader* reader=weakSelf)reader->mouseInput.mouseButton(0,down);
    };
    buttons.rightButton.pressedChangedHandler=^(GCControllerButtonInput*,float,BOOL down){
        if(DesktopInputReader* reader=weakSelf)reader->mouseInput.mouseButton(1,down);
    };
    buttons.scroll.valueChangedHandler=^(GCControllerDirectionPad*,float x,float y){
        if(DesktopInputReader* reader=weakSelf)reader->mouseInput.scrollAxes(x,y);
    };
}
@end
