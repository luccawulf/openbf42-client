// SPDX-License-Identifier: GPL-3.0-or-later
// Information handles, searchable by handle and by object. The bots ask for an
// object's handle thousands of times a second, too often to walk the whole list.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <utility>

namespace bf {
template<class Info> class RealHandles {
    std::map<uint32_t,const Info*> byHandle_;
    std::set<std::pair<uintptr_t,uint32_t>> byObject_;
    static uintptr_t key(const void* value){return reinterpret_cast<uintptr_t>(value);}
public:
    void emplace(uint32_t handle,const Info* info){if(byHandle_.emplace(handle,info).second)byObject_.emplace(key(info),handle);}
    void erase(uint32_t handle){
        const auto i=byHandle_.find(handle);if(i==byHandle_.end())return;
        byObject_.erase({key(i->second),handle});byHandle_.erase(i);
    }
    const Info* find(uint32_t handle)const{const auto i=byHandle_.find(handle);return i==byHandle_.end()?nullptr:i->second;}
    // The lowest handle of an object, compared by address only: it may be gone already.
    bool handleOf(const void* value,uint32_t& handle)const{
        const auto i=byObject_.lower_bound({key(value),0});
        if(!value||i==byObject_.end()||i->first!=key(value))return false;
        handle=i->second;return true;
    }
};
}
