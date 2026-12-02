// SPDX-License-Identifier: GPL-3.0-or-later
// The helper has its own event loop so slow copies and HTTPS checks do not block a running match.
static NSURL* setupHelperURL() {
    NSURL* bin=NSBundle.mainBundle.executableURL;
    return bin ? [[bin URLByDeletingLastPathComponent] URLByAppendingPathComponent:@"OpenBF42Setup"] : nil;
}
static bool hasSetupHelper() {
    return [NSBundle.mainBundle.bundleURL.pathExtension isEqualToString:@"app"] &&
        [[NSFileManager defaultManager] isExecutableFileAtPath:setupHelperURL().path];
}
static NSURL* managedGameData() {
    NSURL* support=[[NSFileManager defaultManager] URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    return [support URLByAppendingPathComponent:@"OpenBF42/Data" isDirectory:YES];
}
#if !TARGET_OS_IPHONE
static NSTask* startSetupTask(NSArray<NSString*>* arguments) {
    NSTask* task=[NSTask new]; task.executableURL=setupHelperURL(); task.arguments=arguments;
    NSError* error=nil;
    if(![task launchAndReturnError:&error]) {
        NSAlert* alert=[NSAlert alertWithError:error];[alert runModal];return nil;
    }
    return task;
}
#endif
