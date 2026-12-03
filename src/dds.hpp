// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rfa.hpp"
namespace bf {
struct Image {uint32_t width=0,height=0;Bytes rgba;};
Image decodeDDS(const Bytes& bytes);
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes);
// Within a size limit: the longer side is at most largestSide (0 means no limit). Decoding starts
// at the first mip level within it; a file without one is decoded whole and halved until it fits.
Image decodeDDS(const Bytes& bytes,uint32_t largestSide);
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes,uint32_t largestSide);
}
