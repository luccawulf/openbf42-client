// SPDX-License-Identifier: GPL-3.0-or-later
// A double-click counts only when both clicks land on the same row of the same list.
#pragma once
#include <cstddef>
#include <string>
#include <utility>

namespace bf {
class FrontListClick {
    std::pair<std::string,size_t> last_,current_;
public:
    void begin(){last_=std::exchange(current_,{});} // every click, wherever it lands
    bool second(const std::string& list,size_t row,bool quick){
        if(quick&&last_==std::make_pair(list,row))return true;
        current_={list,row};return false;
    }
};
}
