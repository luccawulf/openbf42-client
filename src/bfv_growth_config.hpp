// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "bfv_growth.hpp"
#include <map>

namespace bf {
struct BfvGrowthConfig {
    BfvGrowthMaterials materials;
    std::map<std::string,std::string> properties;
    float number(const std::string& key,float fallback) const;
    std::string materialMapPath(const std::string& level,const std::string& defaultStem) const;
};
BfvGrowthConfig readBfvGrowthConfig(const Bytes& bytes,const std::string& layer);
}
