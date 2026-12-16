// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "binary.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <simd/simd.h>
#include <string>
#include <vector>

namespace bf {
struct FiniteWaterSurface {
    struct Corner {simd::float3 position; simd::float2 uv; int phase; uint32_t color;};
    struct Part {std::string texture; std::vector<Corner> corners;};
    float amplitude=0;
    std::vector<Part> parts;

    static std::shared_ptr<const FiniteWaterSurface> decode(const Bytes&,float worldSize);
    void setWaveTime(double seconds) const;
    unsigned waveTick() const {return unsigned(std::max(0,tick.load(std::memory_order_relaxed)));}
    std::optional<float> height(float x,float z) const;
    struct Contact {float fraction;simd::float3 normal;};
    std::optional<Contact> intersect(simd::float3 from,simd::float3 to) const;
    std::optional<float> entryFraction(simd::float3 from,simd::float3 to) const;
private:
    struct Triangle {uint32_t part,first;};
    static constexpr int side=64;
    float cellSize=0;
    std::array<float,256> displacement{};
    mutable std::atomic<int> tick{-1};
    float offset(const Corner& v,int current) const {
        return v.phase<0||current<0?0.f:displacement[(v.phase+current)&255];
    }
    std::array<std::vector<Triangle>,side*side> cells;
};
}
