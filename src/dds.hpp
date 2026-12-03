// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "rfa.hpp"
#include <optional>
namespace bf {
struct Image {uint32_t width=0,height=0;Bytes rgba;};
Image decodeDDS(const Bytes& bytes);
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes);
// Within a size limit: the longer side is at most largestSide (0 means no limit). Decoding starts
// at the first mip level within it; a file without one is decoded whole and halved until it fits.
Image decodeDDS(const Bytes& bytes,uint32_t largestSide);
std::vector<Image> decodeDDSMipmaps(const Bytes& bytes,uint32_t largestSide);
// DXT1, DXT3 and DXT5 blocks for GPUs that sample them directly (BC1, BC2, BC3), largest level first,
// starting at the same level as above. Empty when the file must be decoded instead: uncompressed,
// without mipmaps, cut short, or with a first level whose sides aren't multiples of 4.
enum class BlockFormat {BC1,BC2,BC3};
struct CompressedImage {BlockFormat format=BlockFormat::BC1;uint32_t width=0,height=0;std::vector<Bytes> levels;};
std::optional<CompressedImage> compressedDDS(const Bytes& bytes,uint32_t largestSide);
}
