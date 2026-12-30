#include "engine/scopes.h"
#include <algorithm>
namespace fg {
ScopeData computeScopes(const Image& im) {
    ScopeData s;
    constexpr int W = ScopeData::W, H = ScopeData::H;
    s.luma.assign(W * H, 0);
    for (auto& p : s.parade) p.assign(W * H, 0);
    s.vector.assign(H * H, 0);
    const int sx = std::max(1, im.w / 960), sy = std::max(1, im.h / 540);
    for (int y = 0; y < im.h; y += sy) {
        const auto* r = im.row(y);
        for (int x = 0; x < im.w; x += sx) {
            const float R = r[x * 4] / 65535.f, G = r[x * 4 + 1] / 65535.f, B = r[x * 4 + 2] / 65535.f,
                        Y = .2126f * R + .7152f * G + .0722f * B;
            const float v[4] = {R, G, B, Y};
            int l[4];
            for (int c = 0; c < 4; ++c) {
                l[c] = std::clamp(int(v[c] * 255.f + .5f), 0, 255);
                s.hist[size_t(c)][size_t(l[c])]++;
            }
            const int col = int(std::int64_t(x) * W / im.w);
            s.luma[size_t((255 - l[3]) * W + col)]++;
            for (int c = 0; c < 3; ++c) s.parade[c][size_t((255 - l[c]) * W + col)]++;
            const float cb = (B - Y) / 1.8556f, cr = (R - Y) / 1.5748f;  // Rec.709, ±0.5
            const int vx = std::clamp(int((cb + .5f) * H), 0, H - 1),
                      vy = std::clamp(int((.5f - cr) * H), 0, H - 1);
            s.vector[size_t(vy * H + vx)]++;
        }
    }
    return s;
}
}  // namespace fg
