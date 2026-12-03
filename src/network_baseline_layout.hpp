// SPDX-License-Identifier: GPL-3.0-or-later
// Where each property group of a controlled object keeps its control baseline.
// getBaseLine saves only the first member of each group, at the halfwords of all
// groups before it, vehicle parts included. A delta correction must read the
// same places, or a vehicle with parts before a later body (a helicopter's rotor
// and engine) asks for a baseline that was never saved there.
#pragma once
#include <cstddef>
#include <vector>

namespace bf::net {
inline std::vector<size_t> controlBaselineOffsets(const std::vector<size_t>& firstMemberHalfwords){
    std::vector<size_t> offsets;offsets.reserve(firstMemberHalfwords.size());
    size_t at=0;
    for(const auto halfwords:firstMemberHalfwords){offsets.push_back(at);at+=halfwords;}
    return offsets;
}
}
