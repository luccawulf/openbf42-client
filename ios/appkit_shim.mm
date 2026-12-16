// SPDX-License-Identifier: GPL-3.0-or-later
#import "appkit_shim.h"
#import <objc/runtime.h>
#include <iostream>

CGPoint openbf42PointerLocation={-1,-1};
BOOL openbf42PointerCaptured=NO;
void (^openbf42PointerCaptureChanged)(void)=nil;

@implementation OpenBF42Event
+ (NSUInteger)modifierFlags { return 0; }
@end

@implementation OpenBF42App
+ (OpenBF42App*)shared { static OpenBF42App* app=[OpenBF42App new];return app; }
- (BOOL)running { return YES; }
- (BOOL)isActive { return UIApplication.sharedApplication.applicationState!=UIApplicationStateBackground; }
- (UIWindow*)keyWindow {
    for(UIScene* scene in UIApplication.sharedApplication.connectedScenes)if([scene isKindOfClass:UIWindowScene.class])
        for(UIWindow* window in ((UIWindowScene*)scene).windows)if(window.isKeyWindow)return window;
    return nil;
}
- (OpenBF42Event*)nextEventMatchingMask:(NSUInteger)mask untilDate:(NSDate*)date inMode:(NSRunLoopMode)mode dequeue:(BOOL)dequeue {
    (void)mask;(void)date;(void)dequeue;
    [NSRunLoop.currentRunLoop runMode:mode beforeDate:NSDate.distantPast];
    if(self.pump)self.pump();
    return nil; // the pump already delivered everything
}
- (void)sendEvent:(OpenBF42Event*)event { (void)event; }
// iOS apps are not meant to quit themselves; leaving the game goes to the Home Screen.
- (void)terminate:(id)sender {
    (void)sender;
    [UIApplication.sharedApplication performSelector:NSSelectorFromString(@"suspend")];
}
@end

@implementation OpenBF42Pasteboard
+ (OpenBF42Pasteboard*)generalPasteboard { static OpenBF42Pasteboard* board=[OpenBF42Pasteboard new];return board; }
- (NSString*)stringForType:(NSString*)type { (void)type;return UIPasteboard.generalPasteboard.string; }
@end

@implementation OpenBF42SecureField
- (instancetype)initWithFrame:(CGRect)frame { self=[super initWithFrame:frame];if(self)self.stringValue=@"";return self; }
@end

@implementation OpenBF42Alert { NSMutableArray<NSString*>* buttons; }
- (UIWindow*)window { return nil; }
- (void)addButtonWithTitle:(NSString*)title { if(!buttons)buttons=[NSMutableArray new];[buttons addObject:title]; }
- (UIViewController*)presenterFor:(UIWindow*)window {
    if(!window)for(UIScene* scene in UIApplication.sharedApplication.connectedScenes)
        if([scene isKindOfClass:UIWindowScene.class])for(UIWindow* candidate in ((UIWindowScene*)scene).windows)if(candidate.isKeyWindow)window=candidate;
    UIViewController* top=window.rootViewController;
    while(top.presentedViewController)top=top.presentedViewController;
    return top;
}
- (void)beginSheetModalForWindow:(UIWindow*)window completionHandler:(void (^)(NSModalResponse))handler {
    UIViewController* presenter=[self presenterFor:window];
    std::cout<<"[message] "<<(self.messageText?:@"").UTF8String<<": "<<(self.informativeText?:@"").UTF8String<<std::endl;
    if(!presenter){if(handler)handler(NSAlertFirstButtonReturn+1);return;}
    auto alert=[UIAlertController alertControllerWithTitle:self.messageText message:self.informativeText preferredStyle:UIAlertControllerStyleAlert];
    NSMutableArray<OpenBF42SecureField*>* fields=[NSMutableArray new];
    for(UIView* view in self.accessoryView.subviews)if([view isKindOfClass:OpenBF42SecureField.class]){
        OpenBF42SecureField* field=(OpenBF42SecureField*)view;[fields addObject:field];
        [alert addTextFieldWithConfigurationHandler:^(UITextField* text){
            text.placeholder=field.placeholderString;text.secureTextEntry=YES;
            text.autocorrectionType=UITextAutocorrectionTypeNo;text.autocapitalizationType=UITextAutocapitalizationTypeAllCharacters;
        }];
    }
    NSArray<NSString*>* titles=buttons.count?buttons:@[@"OK"];
    __weak UIAlertController* weakAlert=alert;
    for(NSUInteger i=0;i<titles.count;++i){
        const bool cancel=i>0&&[titles[i] caseInsensitiveCompare:@"Cancel"]==NSOrderedSame;
        [alert addAction:[UIAlertAction actionWithTitle:titles[i] style:cancel?UIAlertActionStyleCancel:UIAlertActionStyleDefault handler:^(UIAlertAction*){
            NSArray<UITextField*>* typed=weakAlert.textFields;
            for(NSUInteger n=0;n<fields.count&&n<typed.count;++n){fields[n].stringValue=typed[n].text?:@"";typed[n].text=@"";}
            if(handler)handler(NSAlertFirstButtonReturn+NSInteger(i));
        }]];
    }
    [presenter presentViewController:alert animated:YES completion:nil];
}
- (NSModalResponse)runModal {
    [self beginSheetModalForWindow:nil completionHandler:nil];
    return NSAlertFirstButtonReturn;
}
@end

@implementation UIWindow (OpenBF42)
- (NSString*)title { return objc_getAssociatedObject(self,@selector(title)); }
- (void)setTitle:(NSString*)text { objc_setAssociatedObject(self,@selector(title),text,OBJC_ASSOCIATION_COPY_NONATOMIC); }
- (NSString*)subtitle { return objc_getAssociatedObject(self,@selector(subtitle)); }
- (void)setSubtitle:(NSString*)text { objc_setAssociatedObject(self,@selector(subtitle),text,OBJC_ASSOCIATION_COPY_NONATOMIC); }
- (BOOL)acceptsMouseMovedEvents { return YES; }
- (void)setAcceptsMouseMovedEvents:(BOOL)accepts { (void)accepts; }
- (CGPoint)mouseLocationOutsideOfEventStream { return openbf42PointerLocation; }
- (id)attachedSheet { return self.rootViewController.presentedViewController; }
- (BOOL)makeFirstResponder:(id)responder { (void)responder;return YES; }
- (void)displayIfNeeded { [self layoutIfNeeded]; }
- (void)invalidateCursorRectsForView:(UIView*)view { (void)view; }
@end
