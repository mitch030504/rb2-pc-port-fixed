// Pictures in forms that the Xbox 360 does not have, made into DXT1 or DXT5.
#pragma once
#include <cstdint>
#include <span>

#include "packed_file.h"

namespace rb2::modloader {

// `data` is a picture in BC7, 4 by 4 pixels in 16 bytes. Red, green, blue and alpha, row by row.
Bytes unpack_bc7(std::span<const uint8_t> data, uint32_t width, uint32_t height);

// The same for DXT1 (8 bytes) and DXT5 (`alpha`).
Bytes unpack_dxt(std::span<const uint8_t> data, uint32_t width, uint32_t height, bool alpha);

// The other way: 8 bytes for 4 by 4 pixels, or 16 with `alpha`.
Bytes pack_dxt(std::span<const uint8_t> pixels, uint32_t width, uint32_t height, bool alpha);

}  // namespace rb2::modloader
