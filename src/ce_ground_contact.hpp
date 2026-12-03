// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <simd/simd.h>
#include <functional>
#include <optional>

namespace bf::ce {
struct GroundSurface {float height; simd::float3 normal;};
struct GroundHit {simd::float3 point,normal;float penetration;};
using GroundRay = std::function<std::optional<GroundHit>(simd::float3,simd::float3)>;
using GroundQuery = std::function<std::optional<GroundSurface>(float,float)>;
}
