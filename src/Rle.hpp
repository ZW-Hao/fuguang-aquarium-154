// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace blue {
// FGS2. Each row is a sequence of runs, header = (kind<<6) | (count-1).
// 0: transparent black. 1: RGB565 little endian, opaque. 2: RGB565 plane,
// then one alpha byte per pixel (1..254). 3 is reserved. No row padding.
// Verify the stored CRC and pinned digest before calling. dst must provide
// align512(3*w*h) writable bytes. Discard partial output on any failure.
inline bool decodePose(const uint8_t* src, size_t n, uint16_t* dst, int w, int h) {
    if (!src || !dst || w < 5 || w > 256 || h < 5 || h > 256 || !n || (n & 511u))
        return false;
    const size_t pixels = size_t(w) * size_t(h);
    const size_t capacity = (3 * pixels + 511u) & ~size_t(511);
    if (n > ((4 * pixels + 511u) & ~size_t(511)))
        return false;
    const auto from = reinterpret_cast<uintptr_t>(src);
    const auto to = reinterpret_cast<uintptr_t>(dst);
    if (from < to ? to - from < n : from - to < capacity)
        return false;

    auto* rgb = reinterpret_cast<uint8_t*>(dst);
    auto* alpha = rgb + 2 * pixels;
    size_t pos = 0;
    for (int y = 0; y < h; ++y) {
        size_t left = size_t(w);
        while (left) {
            if (pos == n)
                return false;
            const unsigned tag = src[pos++];
            const unsigned kind = tag >> 6;
            const size_t count = 1 + (tag & 63u);
            if (count > left || kind == 3)
                return false;
            if (kind == 0) {
                std::memset(rgb, 0, 2 * count);
                std::memset(alpha, 0, count);
            } else {
                if (n - pos < (kind + 1) * count)
                    return false;
                std::memcpy(rgb, src + pos, 2 * count);
                pos += 2 * count;
                if (kind == 1) {
                    std::memset(alpha, 255, count);
                } else {
                    for (size_t k = 0; k < count; ++k) {
                        const auto a = src[pos++];
                        if (a == 0 || a == 255)
                            return false;
                        alpha[k] = a;
                    }
                }
            }
            rgb += 2 * count;
            alpha += count;
            left -= count;
        }
    }
    if (n - pos >= 512)
        return false;
    while (pos < n)
        if (src[pos++] != 0)
            return false;
    std::memset(alpha, 0, capacity - 3 * pixels);
    return true;
}
} // namespace blue
