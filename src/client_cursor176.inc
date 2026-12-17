// SPDX-License-Identifier: GPL-3.0-or-later
// Menu cursor ownership is separate from first-person relative mouse capture.
#if TARGET_OS_IPHONE
- (BOOL)menuCursorSurfaceActive { return self.renderer&&self.renderer->focused&&!self.window.attachedSheet; }
- (void)updateCursorPresentation {
    if(!self.renderer)return;
    const bool menu=frontMenu||self.renderer->spawnMenu.visible||self.renderer->royalePack;
    const bool loading=frontMenu&&frontPage==bf::RetailFrontPage::Loading&&![self frontBriefingReady];
    const bool inside=CGRectContainsPoint(self.bounds,openbf42PointerLocation);
    self.renderer->menuPointerVisible=[self menuCursorSurfaceActive]&&inside&&menu&&!self.renderer->mouseCaptured&&!loading;
    if(self.renderer->menuPointerVisible)self.renderer->menuMouse=[self menuPoint:openbf42PointerLocation];
}
#else
- (NSCursor*)blankMenuCursor {
    static NSCursor* blank;
    if(!blank)blank=[[NSCursor alloc] initWithImage:[[NSImage alloc] initWithSize:NSMakeSize(20,20)] hotSpot:NSZeroPoint];
    return blank;
}
- (BOOL)menuCursorSurfaceActive {
    return self.renderer&&self.renderer->focused&&self.window.isKeyWindow&&NSApp.isActive&&!self.window.attachedSheet;
}
- (void)updateCursorPresentation {
    if(!self.renderer)return;
    const bool menu=!replayReturn&&(frontMenu||self.renderer->spawnMenu.visible||self.renderer->royalePack);
    const bool loading=frontMenu&&frontPage==bf::RetailFrontPage::Loading&&![self frontBriefingReady];
    const bool active=[self menuCursorSurfaceActive];
    const NSPoint point=[self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
    const bool inside=self.window&&NSPointInRect(point,self.bounds);
    const bool blank=active&&inside&&menu&&!self.renderer->mouseCaptured;
    self.renderer->menuPointerVisible=blank&&!loading;
    if(frontAuditMuted&&std::getenv("OPENBF42_AUDIT_CURSOR176")&&frontLoadActive&&loading){
        bf::demand(!self.renderer->menuPointerVisible,"Active loading retained its software cursor");
        ++cursorAuditHiddenLoadFrames;
    }
    if(self.renderer->menuPointerVisible)self.renderer->menuMouse=[self menuPoint:point];
    // Cursor rectangles alone can leave the previous OS cursor visible until
    // another mouse event. Set it now even when the pointer has not moved.
    if(blank)[[self blankMenuCursor] set];
    else if(menuCursorBlank&&!self.renderer->mouseCaptured)[NSCursor.arrowCursor set];
    menuCursorBlank=blank;
    [self.window invalidateCursorRectsForView:self];
}
- (void)resetCursorRects {
    [super resetCursorRects];
    if(!replayReturn&&[self menuCursorSurfaceActive]&&(frontMenu||self.renderer->spawnMenu.visible||self.renderer->royalePack))
        [self addCursorRect:self.bounds cursor:[self blankMenuCursor]];
}
- (void)updateTrackingAreas {
    if(menuCursorTracking)[self removeTrackingArea:menuCursorTracking];
    menuCursorTracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited|NSTrackingActiveAlways|NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:menuCursorTracking];[super updateTrackingAreas];
}
- (void)mouseEntered:(NSEvent*)event {(void)event;[self updateCursorPresentation];}
- (void)mouseExited:(NSEvent*)event {(void)event;[self updateCursorPresentation];}
#endif
