// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rfa.hpp"
#include <simd/simd.h>
#include <vector>
#include <optional>

namespace bf {
// Optional finite, textured triangle landscape in map world coordinates.
struct MeshLandscape {
    struct Corner {uint32_t point;simd::float2 uv;simd::uchar4 color;};
    struct Part {std::string texture,detailTexture;float detailRepeat=0;std::vector<Corner> corners;};
    std::vector<simd::float3> points;
    std::vector<Part> parts;
    struct Sample {float height;simd::float3 normal;};
    struct Hit {simd::float3 point,normal;float penetration;};
    static MeshLandscape decode(const Bytes&,float worldSize);
    std::optional<Sample> at(float x,float z) const;
    std::optional<Hit> intersect(simd::float3 start,simd::float3 displacement) const;
    float lowerBound=0;
private:
    struct Facet {simd::float3 a,b,c,normal;double det;};
    static constexpr int bins=128;
    float size=0;
    std::vector<Facet> facets;
    std::vector<std::vector<uint32_t>> cells;
    int cell(float value) const;
};
}
