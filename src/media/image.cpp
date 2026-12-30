#include "media/image.h"
#include <mutex>
#include <new>
#include <vector>
namespace fg {
namespace {
struct Pool {
    std::mutex m;
    std::vector<std::pair<size_t, std::uint16_t*>> free;
};
Pool& pool() {
    static auto* p = new Pool;
    return *p;
}  // vive hasta el final del proceso a propósito
constexpr std::align_val_t kAlign{64};
}  // namespace
std::unique_ptr<std::uint16_t[], PixelFree> allocPixels(size_t n) {
    {
        auto& p = pool();
        std::lock_guard l(p.m);
        for (size_t i = p.free.size(); i-- > 0;)
            if (p.free[i].first == n) {
                auto* b = p.free[i].second;
                p.free.erase(p.free.begin() + std::ptrdiff_t(i));
                return {b, PixelFree{n}};
            }
    }
    return {static_cast<std::uint16_t*>(::operator new[](n * 2 + 64, kAlign)), PixelFree{n}};
}
void PixelFree::operator()(std::uint16_t* b) const {
    std::uint16_t* victim = nullptr;
    {
        auto& p = pool();
        std::lock_guard l(p.m);
        p.free.emplace_back(count, b);
        if (p.free.size() > 12) {
            victim = p.free.front().second;
            p.free.erase(p.free.begin());
        }
    }
    if (victim) ::operator delete[](victim, kAlign);
}
}  // namespace fg
