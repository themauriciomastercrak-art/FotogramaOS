#pragma once
#include "media/image.h"
#include <array>
#include <vector>
namespace fg {
struct ScopeData {
    static constexpr int W = 384, H = 256;
    std::vector<std::uint32_t> luma, parade[3], vector;    // densidades W×H (vector: H×H)
    std::array<std::array<std::uint32_t, 256>, 4> hist{};  // R,G,B,Y
};
ScopeData computeScopes(const Image&);
}  // namespace fg
