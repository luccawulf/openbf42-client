// SPDX-License-Identifier: GPL-3.0-or-later
#import "game_importer.h"
#include "game_import.hpp"
#include <iostream>

namespace fs=std::filesystem;
static NSString* text(const std::string& value){return [NSString stringWithUTF8String:value.c_str()]?:@"";}
static constexpr const char* stagePrefix=".importing-";

void openbf42CleanImports(const fs::path& data){
    std::error_code error;
    for(fs::directory_iterator it(data.parent_path(),error),end;!error&&it!=end;it.increment(error))
        if(it->path().filename().string().rfind(stagePrefix,0)==0){std::error_code ignored;fs::remove_all(it->path(),ignored);}
}
// Files in iCloud Drive may not be on the device yet; coordination downloads them.
static bool copyCoordinated(NSFileCoordinator* coordinator,const fs::path& from,const fs::path& to,std::string& problem){
    __block bool copied=false;__block std::string reason;NSError* error=nil;
    NSURL* source=[NSURL fileURLWithFileSystemRepresentation:from.c_str() isDirectory:NO relativeToURL:nil];
    [coordinator coordinateReadingItemAtURL:source options:NSFileCoordinatorReadingWithoutChanges error:&error byAccessor:^(NSURL* ready){
        std::error_code failure;copied=fs::copy_file(ready.fileSystemRepresentation,to,fs::copy_options::overwrite_existing,failure);
        if(!copied)reason=failure.message();
    }];
    if(!copied)problem=error?error.localizedDescription.UTF8String:reason;
    return copied;
}
void openbf42ImportFolder(NSURL* picked,const fs::path& data,void (^progress)(NSString*),void (^done)(BOOL,NSString*)){
    const fs::path target=data;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        auto finish=^(BOOL ok,NSString* message){
            std::cout<<"[import] "<<message.UTF8String<<std::endl;
            dispatch_async(dispatch_get_main_queue(),^{done(ok,message);});
        };
        const BOOL scoped=[picked startAccessingSecurityScopedResource];
        auto stage=target.parent_path()/(stagePrefix+std::string(NSUUID.UUID.UUIDString.UTF8String));
        try{
            dispatch_async(dispatch_get_main_queue(),^{progress(@"Looking through the folder…");});
            const auto plan=bf::ios::planImport(picked.fileSystemRepresentation);
            if(plan.kind==bf::ios::ImportKind::Unknown)throw std::runtime_error(plan.problem);
            NSDictionary* values=[[NSURL fileURLWithFileSystemRepresentation:target.parent_path().c_str() isDirectory:YES relativeToURL:nil]
                resourceValuesForKeys:@[NSURLVolumeAvailableCapacityForImportantUsageKey] error:nil];
            const uint64_t available=[values[NSURLVolumeAvailableCapacityForImportantUsageKey] unsignedLongLongValue];
            const uint64_t needed=plan.bytes+200ull*1024*1024; // leave the device some room
            if(available&&available<needed)throw std::runtime_error("Not enough free space: this needs "+std::to_string(needed>>20)+
                " MB and the device has "+std::to_string(available>>20)+" MB.");
            NSFileCoordinator* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
            uint64_t copied=0;size_t index=0;CFAbsoluteTime shown=0;
            for(const auto& [from,relative]:plan.files){
                @autoreleasepool {
                    const auto to=stage/relative;fs::create_directories(to.parent_path());
                    std::string problem;
                    if(!copyCoordinated(coordinator,from,to,problem))throw std::runtime_error("Could not copy "+from.filename().string()+": "+problem);
                    std::error_code ignored;copied+=fs::file_size(to,ignored);++index;
                    if(CFAbsoluteTimeGetCurrent()-shown>.25){
                        shown=CFAbsoluteTimeGetCurrent();
                        NSString* line=[NSString stringWithFormat:@"Copying… %llu of %llu MB (%zu of %zu files)",copied>>20,plan.bytes>>20,index,plan.files.size()];
                        dispatch_async(dispatch_get_main_queue(),^{progress(line);});
                    }
                }
            }
            // Same disk, so these are quick renames. A newer copy replaces an older file.
            for(const auto& [from,relative]:plan.files){
                const auto to=bf::ios::resolveTarget(target,relative);fs::create_directories(to.parent_path());fs::rename(stage/relative,to);
            }
            fs::remove_all(stage);
            finish(YES,plan.kind==bf::ios::ImportKind::Mod?
                [NSString stringWithFormat:@"Added the mod %@. Choose it under Custom Game.",text(plan.modName)]:@"Battlefield 1942 is ready to play.");
        }catch(const std::exception& error){
            std::error_code ignored;fs::remove_all(stage,ignored);finish(NO,text(error.what()));
        }
        if(scoped)[picked stopAccessingSecurityScopedResource];
    });
}
