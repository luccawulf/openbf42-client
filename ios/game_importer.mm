// SPDX-License-Identifier: GPL-3.0-or-later
#import "game_importer.h"
#include "game_import.hpp"
#include "rfa.hpp"
#include <algorithm>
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
// Reads the headers of the archive's three largest textures; the HD Remaster's go up to 4096 px.
// An archive that can't be read stops the import: guessing "original" would copy an HD archive
// over the player's original one.
bool openbf42LooksLikeHdArchive(const fs::path& file){
    __block bool hd=false,read=false;__block std::string problem;NSError* error=nil;
    NSURL* source=[NSURL fileURLWithFileSystemRepresentation:file.c_str() isDirectory:NO relativeToURL:nil];
    [[[NSFileCoordinator alloc] initWithFilePresenter:nil] coordinateReadingItemAtURL:source options:NSFileCoordinatorReadingWithoutChanges error:&error byAccessor:^(NSURL* ready){
        try{
            bf::Archive archive(fs::path(ready.fileSystemRepresentation));std::vector<const bf::Entry*> textures;
            for(const auto& entry:archive.entries()){
                const auto name=bf::canonical(entry.name);
                if(name.size()>4&&name.compare(name.size()-4,4,".dds")==0)textures.push_back(&entry);
            }
            const size_t count=std::min<size_t>(3,textures.size());
            std::partial_sort(textures.begin(),textures.begin()+count,textures.end(),[](auto a,auto b){return a->size>b->size;});
            for(size_t i=0;i<count&&!hd;++i){
                const auto bytes=archive.read(*textures[i]);if(bytes.size()<20)continue;
                auto u32=[&](size_t at){return uint32_t(bytes[at])|uint32_t(bytes[at+1])<<8|uint32_t(bytes[at+2])<<16|uint32_t(bytes[at+3])<<24;};
                hd=std::max(u32(12),u32(16))>1024;
            }
            read=true;
        }catch(const std::exception& failure){problem=failure.what();}
    }];
    if(!read)throw std::runtime_error("Could not look inside "+file.filename().string()+" to see whether it holds HD textures: "+
        (problem.empty()&&error?std::string(error.localizedDescription.UTF8String):problem));
    std::cout<<"[import] "<<file.filename().string()<<(hd?" holds HD textures":" holds original-size textures")<<std::endl;
    return hd;
}
void openbf42ImportFolder(NSURL* picked,const fs::path& data,const fs::path& hdTextures,void (^progress)(NSString*),void (^done)(BOOL,BOOL,NSString*)){
    const fs::path target=data,hdTarget=hdTextures;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        __block BOOL hdAdded=NO;
        auto finish=^(BOOL ok,NSString* message){
            std::cout<<"[import] "<<message.UTF8String<<std::endl;
            dispatch_async(dispatch_get_main_queue(),^{done(ok,hdAdded,message);});
        };
        const BOOL scoped=[picked startAccessingSecurityScopedResource];
        auto stage=target.parent_path()/(stagePrefix+std::string(NSUUID.UUID.UUIDString.UTF8String));
        try{
            dispatch_async(dispatch_get_main_queue(),^{progress(@"Looking through the folder…");});
            const auto plan=bf::ios::planImport(picked.fileSystemRepresentation,target,hdTarget,[](const fs::path& file){return openbf42LooksLikeHdArchive(file);},bf::currentGame);
            if(plan.kind==bf::ios::ImportKind::Unknown)throw std::runtime_error(plan.problem);
            std::cout<<"[import] "<<plan.files.size()<<" files for Data, "<<plan.hdFiles.size()<<" for HD Textures, "<<plan.unchanged<<" already on the device"<<std::endl;
            if(plan.files.empty()&&plan.hdFiles.empty()){
                if(scoped)[picked stopAccessingSecurityScopedResource];
                finish(YES,@"Nothing new to copy: everything is already on this device.");return;
            }
            NSDictionary* values=[[NSURL fileURLWithFileSystemRepresentation:target.parent_path().c_str() isDirectory:YES relativeToURL:nil]
                resourceValuesForKeys:@[NSURLVolumeAvailableCapacityForImportantUsageKey] error:nil];
            const uint64_t available=[values[NSURLVolumeAvailableCapacityForImportantUsageKey] unsignedLongLongValue];
            const uint64_t needed=plan.bytes+200ull*1024*1024; // leave the device some room
            if(available&&available<needed)throw std::runtime_error("Not enough free space: this needs "+std::to_string(needed>>20)+
                " MB and the device has "+std::to_string(available>>20)+" MB.");
            NSFileCoordinator* coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
            uint64_t copied=0;size_t index=0;CFAbsoluteTime shown=0;const size_t total=plan.files.size()+plan.hdFiles.size();
            // HD textures are staged under "hd", so the two sets can't meet in the stage folder.
            auto copyAll=[&](const auto& files,const fs::path& into){
                for(const auto& [from,relative]:files){
                    @autoreleasepool {
                        const auto to=into/relative;fs::create_directories(to.parent_path());
                        std::string problem;
                        if(!copyCoordinated(coordinator,from,to,problem))throw std::runtime_error("Could not copy "+from.filename().string()+": "+problem);
                        std::error_code ignored;copied+=fs::file_size(to,ignored);++index;
                        if(CFAbsoluteTimeGetCurrent()-shown>.25){
                            shown=CFAbsoluteTimeGetCurrent();
                            NSString* line=[NSString stringWithFormat:@"Copying… %llu of %llu MB (%zu of %zu files)",copied>>20,plan.bytes>>20,index,total];
                            dispatch_async(dispatch_get_main_queue(),^{progress(line);});
                        }
                    }
                }
            };
            copyAll(plan.files,stage);copyAll(plan.hdFiles,stage/"hd");
            // Same disk, so these are quick renames. A newer copy replaces an older file.
            for(const auto& [from,relative]:plan.files){
                const auto to=bf::ios::resolveTarget(target,relative);fs::create_directories(to.parent_path());fs::rename(stage/relative,to);
            }
            for(const auto& [from,relative]:plan.hdFiles){
                const auto to=bf::ios::resolveTarget(hdTarget,relative);fs::create_directories(to.parent_path());fs::rename(stage/"hd"/relative,to);
            }
            fs::remove_all(stage);hdAdded=!plan.hdFiles.empty();
            NSString* message=plan.kind==bf::ios::ImportKind::Mod?
                [NSString stringWithFormat:@"Added the mod %@. Choose it under Custom Game.",text(plan.modName)]:
                plan.kind==bf::ios::ImportKind::HdTextures?@"Added HD textures. Choose them under Textures.":
#ifdef OPENBF42_BFV
                @"Battlefield Vietnam is added. Its levels are listed on this screen.";
#else
                hdAdded?@"Battlefield 1942 is ready to play. HD textures added.":@"Battlefield 1942 is ready to play.";
#endif
            finish(YES,message);
        }catch(const std::exception& error){
            std::error_code ignored;fs::remove_all(stage,ignored);finish(NO,text(error.what()));
        }
        if(scoped)[picked stopAccessingSecurityScopedResource];
    });
}
