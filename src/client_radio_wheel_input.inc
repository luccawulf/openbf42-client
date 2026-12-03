// SPDX-License-Identifier: GPL-3.0-or-later
- (unsigned short)radioWheelKeyCode {
    NSNumber* saved=[clientPreferences objectForKey:@"OpenBF42RadioWheelKey"];
    return saved?saved.unsignedShortValue:12;
}
- (void)toggleRadioWheel:(id)sender {
    (void)sender;
    const bool enabled=![clientPreferences boolForKey:@"OpenBF42RadioWheel"];
    [clientPreferences setBool:enabled forKey:@"OpenBF42RadioWheel"];
    if(self.renderer->frontBackdrop)self.renderer->frontBackdrop->radioWheel.enabled=enabled;
    self.renderer->radioWheel.enabled=enabled;
    self.renderer->radioWheel.open=false;radioActivationKey=0;
    self.renderer->radioControls.timeOutCommandInterface();
}
#if TARGET_OS_IPHONE
- (void)setRadioWheelKey:(id)sender { (void)sender; } // needs a blocking key prompt
#else
- (void)setRadioWheelKey:(id)sender {
    (void)sender;
    auto alert=[NSAlert new];alert.messageText=@"Set Radio Wheel Key";
    auto current=bf::frontControlKeyLabel(bf::frontMacKey([self radioWheelKeyCode]),nullptr);
    alert.informativeText=[NSString stringWithFormat:@"Press the key to hold for the radio wheel. Current key: %s",current.c_str()];
    [alert addButtonWithTitle:@"Cancel"];
    __block NSNumber* chosen=nil;
    id monitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* e){
        if(e.keyCode==53)return e;
        if(e.isARepeat||e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagControl))return e;
        if(bf::frontMacKey(e.keyCode).empty())return e;
        chosen=@(e.keyCode);[NSApp stopModal];return nil;
    }];
    @try{[alert runModal];}@finally{[NSEvent removeMonitor:monitor];}
    if(chosen)[clientPreferences setObject:chosen forKey:@"OpenBF42RadioWheelKey"];
}
#endif
- (void)releaseRadioMouseInputs {
    auto* r=self.renderer;
    for(unsigned i=0;i<8;++i){
        auto token="IDButton_"+std::to_string(i);
        heldBindings.erase(token);r->deviceHeld.erase(token);r->devicePresses.erase(token);
    }
    r->primaryMouseHeld=r->alternateMouseHeld=false;
    r->pendingControls.mouseX=r->pendingControls.mouseY=0;r->remoteMouseDelta={};
}
- (void)clickRadioWheel {
    auto* r=self.renderer;auto& wheel=r->radioWheel;
    const auto context=[r radioContext];if(!context.alive){wheel.open=false;return;}
    const int sector=wheel.sector();
    std::optional<bf::RadioCommand> selection;
    if(sector<0){
        wheel.spot=[r spottedRadioCall];
        if(wheel.spot)selection=r->radioControls.resolve(3,wheel.spot-14,context);
    }else{
        const auto choices=wheel.choices(r->radioControls,context);
        const auto& entry=choices[sector];
        if(entry.nextPage>=0){wheel.page=unsigned(entry.nextPage);wheel.cursor={};return;}
        if(entry.label.empty())return;
        selection=r->radioControls.resolve(entry.group,entry.key,context);
    }
    wheel.open=false;
    if(auto command=r->radioControls.select(selection))[r dispatchRadio:*command context:context];
}
