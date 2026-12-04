// SPDX-License-Identifier: GPL-3.0-or-later
// The map's cloud picture turned into the coverage the volumetric clouds read. Written for this client.
// docs/superpowers/specs/2026-12-04-ios-volumetric-clouds-design.md
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

// Stretches the noise texture's values to fill 0 to 1, so the shapes it makes have full contrast
// (the raw billow noise only spans the middle of that range). All equal values become 0.
inline void cloudStretch(std::vector<float>& values){
    if(values.empty())return;
    const auto [low,high]=std::minmax_element(values.begin(),values.end());
    const float from=*low,span=*high-*low;
    for(float& v:values)v=span>0?(v-from)/span:0.f;
}
// The picture's alpha (size by size, tiling) blurred into one smooth hill per patch, scaled so the
// highest point is 1. Each patch's height then rises gently from its edge to its middle, so the
// heaps built on it are rounded rather than walls that follow the picture's pixels. `sigma` is the
// blur's width in pixels. `grow` first widens every patch by that many pixels on each side, so the
// clouds are bigger without being further apart.
inline std::vector<float> cloudHills(const std::vector<float>& alpha,int size,float sigma,int grow=0){
    auto wrap=[size](int i){return ((i%size)+size)%size;};
    std::vector<float> source=alpha;
    if(grow>0){ // the largest value within `grow` pixels, across then down
        std::vector<float> across(alpha.size(),0.f);
        for(int y=0;y<size;++y)for(int x=0;x<size;++x){
            float most=0;for(int i=-grow;i<=grow;++i)most=std::max(most,alpha[size_t(y)*size+wrap(x+i)]);
            across[size_t(y)*size+x]=most;
        }
        for(int y=0;y<size;++y)for(int x=0;x<size;++x){
            float most=0;for(int i=-grow;i<=grow;++i)most=std::max(most,across[size_t(wrap(y+i))*size+x]);
            source[size_t(y)*size+x]=most;
        }
    }
    const int reach=std::max(1,int(std::ceil(sigma*3.f)));
    std::vector<float> weights(2*reach+1);float total=0;
    for(int i=-reach;i<=reach;++i)total+=weights[i+reach]=std::exp(-float(i*i)/(2.f*sigma*sigma));
    for(float& w:weights)w/=total;
    std::vector<float> across(alpha.size(),0.f),hills(alpha.size(),0.f);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        float sum=0;for(int i=-reach;i<=reach;++i)sum+=source[size_t(y)*size+wrap(x+i)]*weights[i+reach];
        across[size_t(y)*size+x]=sum;
    }
    float highest=0;
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        float sum=0;for(int i=-reach;i<=reach;++i)sum+=across[size_t(wrap(y+i))*size+x]*weights[i+reach];
        hills[size_t(y)*size+x]=sum;highest=std::max(highest,sum);
    }
    if(highest>0)for(float& v:hills)v/=highest;
    return hills;
}
