// SPDX-License-Identifier: MIT
#pragma once
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

// Simulate a different FGS2 bank size without modifying assets on disk.
// Test both an incompatible file length and a mismatched embedded header.
inline void makeIncompatible(std::vector<uint8_t>& bytes, std::size_t base) {
    assert(bytes.size() >= base + 16);
    bytes.resize(bytes.size() + 512, 0);
    const auto size = uint32_t(bytes.size() - base);
    for (unsigned i = 0; i < 4; ++i)
        bytes[base + 8 + i] = uint8_t(size >> (8 * i));
}
