// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <stdexcept>

namespace bf {
// Native installation adapter, not a change to the original mod search order.
// Keep assets beside the app, outside its signed and redistributable bundle.
inline std::filesystem::path clientDataDirectory(const std::filesystem::path& executable,
                                                const std::filesystem::path& configured={},
                                                const std::filesystem::path& managed={}) {
    namespace fs=std::filesystem;
    fs::path data;
    if(!configured.empty())data=fs::absolute(configured).lexically_normal();
    else {
        const auto binary=fs::absolute(executable).lexically_normal();
        const auto bundle=binary.parent_path().parent_path().parent_path();
        if(bundle.extension()==".app"&&binary.parent_path().filename()=="MacOS"&&
           binary.parent_path().parent_path().filename()=="Contents")
            data=bundle.parent_path()/"Data";
        else if(binary.parent_path().filename()=="build") {
            const auto checkout=binary.parent_path().parent_path();
            data=checkout.parent_path()/"Data";
            if(!fs::exists(data))data=checkout/"Data";
        }else data=binary.parent_path()/"Data";
    }
    if(configured.empty()&&!managed.empty()&&fs::is_directory(managed/"Mods")&&
       !fs::is_directory(data/"Mods"))data=managed;
    if(!fs::is_directory(data/"Mods"))
        throw std::runtime_error("Game data not found at "+data.string()+
            ". Place your Battlefield 1942 Data folder beside OpenBF42 Client.app "
            "(Data/Mods/BF1942), or set OPENBF42_DATA_DIR. Game assets are not bundled with OpenBF42.");
    return data;
}
}
