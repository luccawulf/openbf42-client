// SPDX-License-Identifier: GPL-3.0-or-later
// Compiles the client's shaders, which otherwise happens only when the app starts.
// clang++ -std=c++17 -fobjc-arc -framework Foundation -framework Metal tests/compile_shaders.mm
// Usage: compile_shaders src/viewer.mm. Exit code 2 means this Mac has no Metal device.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>

int main(int argc, char** argv) {
    @autoreleasepool {
        NSString* source = argc > 1 ? [NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] : nil;
        const NSRange begin = source ? [source rangeOfString:@"R\"METAL("] : NSMakeRange(NSNotFound, 0);
        const NSRange end = source ? [source rangeOfString:@")METAL\""] : NSMakeRange(NSNotFound, 0);
        if (begin.location == NSNotFound || end.location == NSNotFound) { std::fprintf(stderr, "No shader text found\n"); return 1; }
        const NSUInteger from = NSMaxRange(begin);
        NSString* shaders = [source substringWithRange:NSMakeRange(from, end.location - from)];
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) device = MTLCopyAllDevices().firstObject;
        if (!device) { std::fprintf(stderr, "No Metal device here\n"); return 2; }
        NSError* error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:shaders options:nil error:&error];
        if (!library) { std::fprintf(stderr, "%s\n", error.localizedDescription.UTF8String); return 1; }
        for (NSString* name in @[ @"lightmapFragment", @"lightmapShadowFragment", @"terrainShadowFragment", @"shadowVertex" ])
            if (![library newFunctionWithName:name]) { std::fprintf(stderr, "Missing function %s\n", name.UTF8String); return 1; }
        std::printf("%lu shader functions compiled on %s\n", (unsigned long)library.functionNames.count, device.name.UTF8String);
    }
    return 0;
}
