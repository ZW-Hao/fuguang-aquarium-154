// SPDX-License-Identifier: MIT
#include "Blue.hpp"
#include "Rle.hpp"

#include <cmath>
#include <cstring>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#include "psa/crypto.h"
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace blue {
namespace {
constexpr float pi = 3.14159265f;
constexpr int hz = 60;
float ease(float t) { return t < 0 ? 0 : t > 1 ? 1 : t * t * (3 - 2 * t); }
float bound(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
float mix(float a, float b, float t) { return a + (b - a) * t; }
uint32_t checksum(const void* data, uint32_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0, p, size);
#else
    uint32_t c = ~0u;
    while (size--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ ((c & 1u) ? 0xedb88320u : 0u);
    }
    return ~c;
#endif
}
// Index digest first, followed by one digest per pose.
#include "Hashes33866.inc"

// A damaged or mismatched pose is never sent to the panel.
// Verify the compressed payload before decoding it.
bool pinnedPose(const void* data, size_t n, int key) {
    uint8_t digest[32];
#ifdef ESP_PLATFORM
    size_t written = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, static_cast<const uint8_t*>(data), n, digest, sizeof(digest),
                         &written) != PSA_SUCCESS ||
        written != sizeof(digest))
        return false;
#elif defined(__APPLE__)
    if (!CC_SHA256(data, static_cast<CC_LONG>(n), digest))
        return false;
#else
    if (!SHA256(static_cast<const unsigned char*>(data), n, digest))
        return false;
#endif
    return std::memcmp(digest, streamDigest[key], sizeof(digest)) == 0;
}
} // namespace

#include "Motion.inc"
#include "Render.inc"

float Blue::dice() {
    random_ ^= random_ << 13;
    random_ ^= random_ >> 17;
    random_ ^= random_ << 5;
    return float(random_ >> 8) * (1.f / 16777216.f);
}

bool Blue::fail(const char* message) {
    fault_ = message;
    reader_ = nullptr;
    context_ = nullptr;
    return false;
}

bool Blue::open(ReadAt read, const void* context, uint32_t length, uint32_t now, uint32_t seed) {
    if (!read || !context || length != streamLength) return fail("incorrect bank source or length");
    reader_ = read;
    context_ = context;
    if (!loadIndex()) return false;
    random_ = seed ? seed : 0xf1390a8du;
    swim_ = {};
    x_ = 124; y_ = 118; roll_ = 0;
    lastMs_ = now;
    ticks_ = 0;
    frame_ = 0;
    cached_ = -1;
    fault_ = "";
    chooseStroke();
    return true;
}

bool Blue::readAt(uint32_t offset, void* dst, std::size_t n) {
    return offset <= streamLength && n <= streamLength - offset && reader_(context_,offset,dst,n);
}

uint32_t Blue::storedBytes(int i) const {
    const auto end = i+1<count ? index_[i+1].offset : streamLength;
    return end > index_[i].offset ? end - index_[i].offset : 0;
}

bool Blue::loadIndex() {
#ifdef ESP_PLATFORM
    if (psa_crypto_init() != PSA_SUCCESS) return fail("integrity check unavailable");
#endif
    struct Header { char magic[4]; uint32_t entries,bytes,crc; } h{};
    static_assert(sizeof(Header)==16);
    if (!readAt(0,&h,sizeof(h)) || std::memcmp(h.magic,"FGS2",4) ||
        h.entries!=count || h.bytes!=streamLength) return fail("bank header");
    if (!readAt(sizeof(h),index_,sizeof(index_)) || checksum(index_,sizeof(index_))!=h.crc ||
        !pinnedPose(index_,sizeof(index_),0)) return fail("bank index");
    uint32_t next = (sizeof(h)+sizeof(index_)+511u)&~511u;
    for (int i=0; i<count; ++i) {
        const auto& f = index_[i];
        if (f.w<5 || f.h<5 || f.w>cropLimit || f.h>cropLimit || f.reserved ||
            f.ax<0 || f.ay<0 || f.ax>=64*f.w || f.ay>=64*f.h) return fail("pose geometry");
        const uint32_t bytes = storedBytes(i);
        if (!bytes || (bytes&511u) || f.offset!=next || next>streamLength || bytes>streamLength-next ||
            bytes>((4u*f.w*f.h+511u)&~511u) || f.bytes()>sizeof(decoded_) ||
            bytes>sizeof(decoded_)-f.bytes()) return fail("pose bounds");
        next += bytes;
    }
    return next == streamLength || fail("bank size");
}

bool Blue::sample() {
    if (unsigned(frame_)>=count || !std::isfinite(x_) || !std::isfinite(y_) ||
        !std::isfinite(roll_)) return fail("invalid motion");
    if (cached_==frame_) return true;
    const auto& f = index_[frame_];
    const uint32_t n = storedBytes(frame_);
    auto* input = reinterpret_cast<uint8_t*>(decoded_)+f.bytes();
    if (!readAt(f.offset,input,n) || checksum(input,n)!=f.crc ||
        !pinnedPose(input,n,frame_+1)) return fail("pose read or checksum");
    if (!decodePose(input,n,decoded_,f.w,f.h)) return fail("pose encoding");
    const auto* mask=reinterpret_cast<const uint8_t*>(decoded_+f.w*f.h);
    for (int y=0;y<f.h;++y,mask+=f.w) {
        int a=0,b=f.w-1;
        while (a<=b && !mask[a]) ++a;
        while (b>=a && !mask[b]) --b;
        silhouette_[y]=a>b ? Span{1,0} : Span{uint8_t(a),uint8_t(b)};
    }
    cached_ = frame_;
    return true;
}

bool Blue::draw(uint16_t* pixels, uint32_t now) {
    if (!reader_) return false;
    if (!pixels) return fail("empty framebuffer");
    const uint32_t delta = now-lastMs_;
    lastMs_ = now;
    ticks_ += (delta>100 ? 100 : delta)*hz;
    while (ticks_>=1000) { ticks_-=1000; roam(); }
    if (!sample()) return false;
    std::memset(pixels,0,side*side*sizeof(*pixels));
    render(pixels);
    return true;
}
} // namespace blue
