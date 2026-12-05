// SPDX-License-Identifier: GPL-3.0-or-later
// Compiles the client's shaders, which otherwise happens only when the app starts.
// The text is made of several files, so the compiler puts it together:
// sed -n '/^static const char\* shader=/,/^;/p' src/viewer.mm > build/shader_text.inc
// clang++ -std=c++17 -fobjc-arc -Isrc -Ibuild -framework Foundation -framework Metal tests/compile_shaders.mm
// Usage: compile_shaders <file for the text>. Exit code 2 means this Mac has no Metal device.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>
#include "shader_text.inc"

int main(int argc, char** argv) {
    @autoreleasepool {
        NSString* shaders = @(shader);
        if (argc > 1) [shaders writeToFile:@(argv[1]) atomically:YES encoding:NSUTF8StringEncoding error:nil];
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) device = MTLCopyAllDevices().firstObject;
        if (!device) { std::fprintf(stderr, "No Metal device here\n"); return 2; }
        NSError* error = nil;
        MTLCompileOptions* day = [MTLCompileOptions new]; // as the client compiles them for all but night maps
        day.preprocessorMacros = @{ @"OPENBF42_DAY" : @1 };
        day.languageVersion = MTLLanguageVersion2_4; // as the client: the newest iOS 15 knows (0.17.0)
        MTLCompileOptions* nightOptions = [MTLCompileOptions new];nightOptions.languageVersion = MTLLanguageVersion2_4;
        if (![device newLibraryWithSource:shaders options:day error:&error]) { std::fprintf(stderr, "day: %s\n", error.localizedDescription.UTF8String); return 1; }
        id<MTLLibrary> library = [device newLibraryWithSource:shaders options:nightOptions error:&error];
        if (!library) { std::fprintf(stderr, "%s\n", error.localizedDescription.UTF8String); return 1; }
        for (NSString* name in @[ @"lightmapFragment", @"lightmapShadowFragment", @"terrainShadowFragment", @"shadowVertex", @"treeSceneryVertex", @"goggleFragment", @"solidShadowFragment", @"enhancedWaterFragment", @"cloudScreenVertex", @"cloudMarchFragment", @"cloudResolveFragment", @"cloudCompositeFragment", @"rainVertex", @"rainFragment", @"dawnSkyFragment", @"groundFragment", @"meshParticleAdditiveFragment", @"sunRayVertex", @"sunRayMaskFragment", @"sunRayFragment", @"sunRayCompositeFragment", @"cleanSkyFragment" ])
            if (![library newFunctionWithName:name]) { std::fprintf(stderr, "Missing function %s\n", name.UTF8String); return 1; }
        std::printf("%lu shader functions compiled on %s\n", (unsigned long)library.functionNames.count, device.name.UTF8String);
    }
    return 0;
}
