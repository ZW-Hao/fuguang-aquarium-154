// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstddef>

#if !defined(BLUE_SKU) || BLUE_SKU != 33866
#error "This project requires BLUE_SKU=33866"
#endif

namespace blue {
// One clock and one fish per instance. Keep this object on the heap.
class Blue final {
  public:
    static constexpr int side = 240;
    // 30 mm prism with a 26.2 mm opening.
    static constexpr int window = 216;
    static_assert(window < side && (side - window) % 2 == 0);
    // One decoded pose and its compressed block must coexist. Bank digest pinned at build time.
    // Measured maximum 39424 bytes. loadIndex checks every pose before playback.
    static constexpr std::size_t scratchBytes = 40 * 1024;
    static constexpr int inset = (side - window) / 2;
    static constexpr int count = 216;
    using ReadAt = bool (*)(const void*, uint32_t offset, void* dst, std::size_t length);

    Blue() = default;
    Blue(const Blue&) = delete;
    Blue& operator=(const Blue&) = delete;
    // Source stays with the caller. It must remain valid until the next open.
    bool open(ReadAt read, const void* context, uint32_t length, uint32_t now, uint32_t seed);
    // Monotonic milliseconds, wrapping at UINT32_MAX. Native RGB565, side*side pixels.
    bool draw(uint16_t* pixels, uint32_t now);
    const char* error() const { return fault_; }

  private:
    struct Frame {
        uint32_t offset, crc;
        uint16_t w, h;
        int16_t ax, ay;
        uint32_t reserved;
        uint32_t bytes() const { return (w * h * 3u + 511u) & ~511u; }
    };
    static_assert(sizeof(Frame)==20);
    enum Clip { Glide, Hover, Turn };
    struct Swim {
        Clip clip = Glide;
        int side = -1, age = 0, duration = 96;
        float speed = 46, goal = 0, tilt = 0;
        float stopRoom = 0, depth = 0, retreat = 0;
        float vx = -43, vy = 0;
    } swim_;
    static constexpr int cropLimit = 128;
    static constexpr float scale = float(window)/side;
    // Motion uses a 240-pixel grid, scaled to the optical window.
    static constexpr float worldScale = float(window)/240.f;
    float x_ = 124, y_ = 118, roll_ = 0;
    uint32_t random_ = 1, ticks_ = 0, lastMs_ = 0;
    int frame_ = 0, cached_ = -1;
    ReadAt reader_ = nullptr;
    const void* context_ = nullptr;
    const char* fault_ = "not open";
    Frame index_[count];
    // Endpoints (inclusive) of non-transparent texels in each decoded pose row.
    struct Span { uint8_t first, last; };
    static_assert(cropLimit <= 256);
    Span silhouette_[cropLimit];
    alignas(16) uint16_t decoded_[scratchBytes / sizeof(uint16_t)];
    bool fail(const char* message);
    bool readAt(uint32_t offset, void* dst, std::size_t bytes);
    bool loadIndex();
    uint32_t storedBytes(int i) const;
    bool sample();
    void render(uint16_t* pixels) const;
    float dice();
    void chooseStroke();
    void roam();
#ifdef BLUE_TEST
    friend struct Probe;
#endif
};
} // namespace blue
