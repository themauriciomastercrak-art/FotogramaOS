#pragma once
#include <cstdint>
#include <memory>
namespace fg {
// RGBA de 16 bits por canal, filas contiguas. `premultiplied` solo en resultados del compositor.
// La memoria sale de un pool: pedir y soltar 16-66 MB al sistema por fotograma cuesta varios ms en fallos de
// página.
struct PixelFree {
    size_t count = 0;
    void operator()(std::uint16_t*) const;
};
std::unique_ptr<std::uint16_t[], PixelFree> allocPixels(size_t count);
struct Image {
    int w = 0, h = 0;
    bool premultiplied = false, opaque = true;
    std::unique_ptr<std::uint16_t[], PixelFree> px;
    Image(int W, int H) : w(W), h(H), px(allocPixels(size_t(W) * size_t(H) * 4)) {}
    std::uint16_t* row(int y) { return px.get() + size_t(y) * size_t(w) * 4; }
    const std::uint16_t* row(int y) const { return px.get() + size_t(y) * size_t(w) * 4; }
    size_t bytes() const { return size_t(w) * size_t(h) * 8; }
};
using ImagePtr = std::shared_ptr<const Image>;
}  // namespace fg
