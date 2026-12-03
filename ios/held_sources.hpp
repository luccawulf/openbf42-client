// SPDX-License-Identifier: GPL-3.0-or-later
// Keyboard, controller and mouse can hold the same key. A key goes down with the
// first source and up with the last, so none of them cancels another.
#pragma once
#include <map>
#include <set>
#include <vector>

namespace bf::ios {
class HeldSources {
    std::map<unsigned short,std::set<int>> holders_;
public:
    // True only when no source held the key before.
    bool press(int source,unsigned short code){
        auto& sources=holders_[code];const bool first=sources.empty();
        sources.insert(source);return first;
    }
    // True only when the last source let go.
    bool release(int source,unsigned short code){
        const auto found=holders_.find(code);
        if(found==holders_.end()||!found->second.erase(source)||!found->second.empty())return false;
        holders_.erase(found);return true;
    }
    // Returns the keys that actually went up.
    std::vector<unsigned short> releaseAll(int source){
        std::vector<unsigned short> codes;for(const auto& entry:holders_)if(entry.second.count(source))codes.push_back(entry.first);
        std::vector<unsigned short> up;for(const auto code:codes)if(release(source,code))up.push_back(code);
        return up;
    }
};
}
