// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the same captured Cocoa mouse event and active profile as normal play.
{
    const bool wasCaptured=active->mouseCaptured,wasFocused=active->focused,wasHardware=active->hardwareInputs;
    const BOOL wasIgnoring=ignoreAcquireMotion;
    active->mouseCaptured=true;active->focused=true;ignoreAcquireMotion=NO;
    auto event=CGEventCreateMouseEvent(nullptr,kCGEventMouseMoved,CGPointZero,kCGMouseButtonLeft);
    bf::demand(event,"Could not construct gunner mouse motion");
    CGEventSetIntegerValueField(event,kCGMouseEventDeltaX,12);
    CGEventSetIntegerValueField(event,kCGMouseEventDeltaY,active->vehicleViewSettings.invert?-12:12);
    [self mouseMoved:[NSEvent eventWithCGEvent:event]];CFRelease(event);
    bf::demand(active->hardwareInputs&&active->pendingControls.mouseX!=0,"Gunner did not receive captured mouse motion");
    active->previous=std::chrono::steady_clock::now()-std::chrono::milliseconds(36);
    [active updateMovement];
    bf::demand(active->previewProblem.empty()&&active->pendingControls.mouseX==0,"Gunner motion was not consumed by the client");
    active->mouseCaptured=wasCaptured;active->focused=wasFocused;active->hardwareInputs=wasHardware;
    ignoreAcquireMotion=wasIgnoring;
}
