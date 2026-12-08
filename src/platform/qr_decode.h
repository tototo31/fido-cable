#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace platform::qr {

// Fast path: ZBar QR-only, moderate density (no contrast/invert/quirc).
std::string decode_gray_fast(const uint8_t* gray, int width, int height, int stride);

// Full path: ZBar + quirc with contrast/invert passes.
std::string decode_gray(const uint8_t* gray, int width, int height, int stride);

// Phone-screen path: downscale if needed, contrast + invert, denser ZBar.
std::string decode_gray_phone(const uint8_t* gray, int width, int height, int stride);

// Decode QR text from an RGB565 frame.
std::string decode_rgb565(const uint16_t* pixels, int width, int height, int stride_pixels);

} // namespace platform::qr
