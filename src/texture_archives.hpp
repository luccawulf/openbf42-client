// SPDX-License-Identifier: GPL-3.0-or-later
// The Original/HD texture switch on iOS. HD texture archives are kept in their own folder, laid out
// like Data; when the player chose HD, each texture archive that has an HD copy is mounted from
// there instead. The Mac never sets a choice, so it mounts what it always did.
// docs/superpowers/specs/2026-12-03-ios-hd-textures-design.md
#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <mutex>
#include <string>

namespace bf {
// texture.rfa and texture_001.rfa, in any letter case: the archives the HD Remaster replaces.
inline bool isTextureArchive(std::string name){
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
    return name=="texture.rfa"||name=="texture_001.rfa";
}
// Either path may be empty when that copy isn't installed. HD wins when chosen and present; a
// missing original falls back to HD, so a device that only has HD textures still has textures.
inline std::filesystem::path chosenTextureArchive(const std::filesystem::path& original,const std::filesystem::path& hd,bool useHd){
    if(useHd&&!hd.empty())return hd;
    return original.empty()?hd:original;
}
struct TextureArchiveChoice {std::filesystem::path hdRoot;bool useHd=false;};
namespace detail {
inline std::mutex& textureArchiveLock(){static std::mutex lock;return lock;}
inline TextureArchiveChoice& storedTextureArchiveChoice(){static TextureArchiveChoice choice;return choice;}
}
// Read whenever a mod's archives are mounted, so a change applies from the next map.
inline void setTextureArchiveChoice(TextureArchiveChoice choice){
    std::lock_guard<std::mutex> hold(detail::textureArchiveLock());detail::storedTextureArchiveChoice()=std::move(choice);
}
inline TextureArchiveChoice textureArchiveChoice(){
    std::lock_guard<std::mutex> hold(detail::textureArchiveLock());return detail::storedTextureArchiveChoice();
}
}
