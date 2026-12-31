// SPDX-License-Identifier: MIT
// Included by Blue.cpp. Render onto an already cleared black frame.
void Blue::render(uint16_t* dst) const {
    const auto& f = index_[cached_];
    const int w = f.w, h = f.h;
    const auto* alpha = reinterpret_cast<const uint8_t*>(decoded_ + w * h);
    const float ax = f.ax / 64.f, ay = f.ay / 64.f;
    float cx = inset + worldScale*x_, cy = inset + worldScale*y_;
    const float c = std::cos(roll_), s = std::sin(roll_);
    const float dx = .5f * w - ax, dy = .5f * h - ay;
    float mx = cx + scale*(c*dx - s*dy), my = cy + scale*(s*dx + c*dy);
    const float rx = .5f * scale * (std::fabs(c) * w + std::fabs(s) * h) + 1;
    const float ry = .5f * scale * (std::fabs(s) * w + std::fabs(c) * h) + 1;
    if (mx-rx<inset+1 || my-ry<inset+1 || mx+rx>side-inset-1 || my+ry>side-inset-1) {
        // Tight axis-aligned extrema of a rotated alpha mask occur at a row
        // endpoint. Include both adjacent bilinear taps and a rounding guard.
        float xlo=0, xhi=0, ylo=0, yhi=0;
        for (int y=0;y<h;++y) {
            const auto r=silhouette_[y];
            if (r.first>r.last) continue;
            const float v=y+.5f-ay;
            for (int k=0;k<2;++k) {
                const float u=(k?r.last:r.first)+.5f-ax;
                const float px=scale*(c*u-s*v), py=scale*(s*u+c*v);
                if (px<xlo) xlo=px;
                if (px>xhi) xhi=px;
                if (py<ylo) ylo=py;
                if (py>yhi) yhi=py;
            }
        }
        const float pad=inset+scale*(std::fabs(c)+std::fabs(s))+1.f;
        const float nx=bound(cx,pad-xlo,side-pad-xhi), ny=bound(cy,pad-ylo,side-pad-yhi);
        mx+=nx-cx; my+=ny-cy;
        cx=nx; cy=ny;
    }
    const int x0 = int(bound(mx - rx, inset, side-inset)), x1 = int(bound(mx + rx + 1, inset, side-inset));
    const int y0 = int(bound(my - ry, inset, side-inset)), y1 = int(bound(my + ry + 1, inset, side-inset));

    // Inverse rotation from destination pixel centres to source texels.
    // Keep 14 fractional bits between steps, rounding to 5 for filtering.
    constexpr int one = 1 << 14;
    // Compose scale with inverse rotation in a single texture sample.
    const float step = one / scale;
    const int dc = int(c * step + (c < 0 ? -.5f : .5f)), ds = int(s * step + (s < 0 ? -.5f : .5f));
    int u0 = int((ax - .5f) * one + (x0 + .5f - cx) * dc + (y0 + .5f - cy) * ds) + one / 64;
    int v0 = int((ay - .5f) * one - (x0 + .5f - cx) * ds + (y0 + .5f - cy) * dc) + one / 64;
    const unsigned limitU = (w - 1) * one, limitV = (h - 1) * one;
    // Weighted R and B occupy separate 16-bit lanes, so neither spills
    // into the other. Delay rounding until all four texels have contributed.
    auto rb = [](unsigned p) { return ((p & 0xf800u) << 5) | (p & 31u); };
    auto coverage = [](unsigned weight, unsigned a) { return (weight * (a + (a >> 7)) + 128u) >> 8; };
    for (int y = y0; y < y1; ++y, u0 += ds, v0 += dc) {
        auto* out = dst + side * y;
        int u = u0, v = v0;
        for (int x = x0; x < x1; ++x, u += dc, v -= ds) {
            if (unsigned(u) >= limitU || unsigned(v) >= limitV)
                continue;
            const int k = (v >> 14) * w + (u >> 14);
            const auto* a = alpha + k;
            const unsigned a0 = a[0], a1 = a[1], a2 = a[w], a3 = a[w + 1];
            if (!(a0 | a1 | a2 | a3))
                continue;
            const unsigned fx = (u >> 9) & 31, fy = (v >> 9) & 31;
            unsigned t0 = (32 - fx) * (32 - fy), t1 = fx * (32 - fy), t2 = (32 - fx) * fy, t3 = fx * fy;
            unsigned redBlue = 0x02000200u, green = 0x4000u;
            if ((a0 & a1 & a2 & a3) != 255) {
                // Premultiply the weights before interpolation so transparent
                // black cannot leave a fringe on translucent fin margins.
                t0 = coverage(t0, a0);
                t1 = coverage(t1, a1);
                t2 = coverage(t2, a2);
                t3 = coverage(t3, a3);
            }
            const auto* p = decoded_ + k;
            redBlue += rb(p[0]) * t0 + rb(p[1]) * t1 + rb(p[w]) * t2 + rb(p[w + 1]) * t3;
            green += (p[0] & 0x07e0u) * t0 + (p[1] & 0x07e0u) * t1 + (p[w] & 0x07e0u) * t2 +
                     (p[w + 1] & 0x07e0u) * t3;
            out[x] = uint16_t(((redBlue >> 15) & 0xf800u) | ((green >> 10) & 0x07e0u) |
                              ((redBlue >> 10) & 31u));
        }
    }
}
