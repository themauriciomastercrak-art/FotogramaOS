#include "engine/grade.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
namespace fg {
std::shared_ptr<const Lut3D> Lut3D::parse(const std::string& text) {
    auto l = std::make_shared<Lut3D>();
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string k;
        if (!(ls >> k) || k[0] == '#') continue;
        if (k == "TITLE") continue;
        if (k == "LUT_1D_SIZE") throw std::runtime_error("LUT 1D no soportada: usa un .cube 3D");
        if (k == "LUT_3D_SIZE") {
            ls >> l->n;
            if (l->n < 2 || l->n > 129) throw std::runtime_error("Tamaño de LUT no válido");
            l->rgb.reserve(size_t(l->n) * l->n * l->n * 3);
            continue;
        }
        if (k == "DOMAIN_MIN") {
            ls >> l->lo[0] >> l->lo[1] >> l->lo[2];
            continue;
        }
        if (k == "DOMAIN_MAX") {
            ls >> l->hi[0] >> l->hi[1] >> l->hi[2];
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(k[0]))) continue;
        std::istringstream v(line);
        float r, g, b;
        if (!(v >> r >> g >> b)) throw std::runtime_error("LUT dañada");
        l->rgb.insert(l->rgb.end(), {r, g, b});
    }
    if (!l->n || l->rgb.size() != size_t(l->n) * size_t(l->n) * size_t(l->n) * 3)
        throw std::runtime_error("La LUT no tiene el número de entradas declarado");
    for (int i = 0; i < 3; ++i)
        if (l->hi[i] <= l->lo[i]) throw std::runtime_error("Dominio de LUT no válido");
    return l;
}
std::shared_ptr<const Lut3D> Lut3D::load(const std::string& path) {
    static std::mutex m;
    static std::map<std::string, std::shared_ptr<const Lut3D>> cache;
    std::lock_guard g(m);
    if (auto it = cache.find(path); it != cache.end()) return it->second;
    std::ifstream f(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
    if (!f) throw std::runtime_error("No se pudo abrir la LUT " + path);
    std::stringstream s;
    s << f.rdbuf();
    return cache[path] = parse(s.str());
}
void Lut3D::apply(float* c) const {
    float f[3];
    int i[3];
    for (int k = 0; k < 3; ++k) {
        const float v = std::clamp((c[k] - lo[k]) / (hi[k] - lo[k]), 0.f, 1.f) * float(n - 1);
        i[k] = std::min(int(v), n - 2);
        f[k] = v - float(i[k]);
    }
    const int dr = 3, dg = 3 * n, db = 3 * n * n;
    const float* p = rgb.data() + i[0] * dr + i[1] * dg + i[2] * db;
    // Camino por los ejes ordenados de mayor a menor fracción: 4 vértices en vez de 8 y sin teñir la diagonal
    // neutra.
    int d[3] = {dr, dg, db}, o[3] = {0, 1, 2};
    auto order = [&](int a, int b) {
        if (f[o[a]] < f[o[b]]) std::swap(o[a], o[b]);
    };
    order(0, 1);
    order(1, 2);
    order(0, 1);
    const float *a = p, *b = a + d[o[0]], *e = b + d[o[1]], *h = e + d[o[2]];
    const float x = f[o[0]], y = f[o[1]], z = f[o[2]];
    for (int k = 0; k < 3; ++k) c[k] = a[k] * (1 - x) + b[k] * (x - y) + e[k] * (y - z) + h[k] * z;
}
namespace {
constexpr int kN = 4096;
}
GradeKernel::GradeKernel(const Grade& g)
    : g_(g), sat_(float(g.saturation)), mix_(float(std::clamp(g.lutMix, 0.0, 1.0))) {
    const double temp[3] = {1 + g.temperature * .25, 1 - g.tint * .25, 1 - g.temperature * .25};
    const double ev = std::pow(2.0, g.exposure / 2.4),
                 pivot = 0.435;  // exposición en luz lineal con gamma 2.4
    for (int c = 0; c < 3; ++c) {
        t_[c].resize(kN + 2);
        const auto k = size_t(c);
        for (int i = 0; i <= kN + 1; ++i) {
            double x = double(i) / kN * temp[c] * ev;
            x = (x - pivot) * g.contrast + pivot;
            x = x + g.lift[k] * (1 - x);
            x *= g.gain[k];
            x = std::pow(std::max(0.0, x), 1.0 / std::max(0.05, g.gamma[k]));
            t_[c][size_t(i)] = float(x);
        }
    }
    if (!g.lutPath.empty()) try {
            lut_ = Lut3D::load(g.lutPath);
        } catch (const std::exception& e) {
            err_ = e.what();
        }
}
void GradeKernel::apply(float* c) const {
    for (int k = 0; k < 3; ++k) {
        const float v = std::clamp(c[k], 0.f, 1.f) * kN;
        const int i = int(v);
        const float* t = t_[k].data() + i;
        c[k] = t[0] + (t[1] - t[0]) * (v - float(i));
    }
    if (sat_ != 1.f) {
        const float y = .2126f * c[0] + .7152f * c[1] + .0722f * c[2];
        for (int k = 0; k < 3; ++k) c[k] = y + (c[k] - y) * sat_;
    }
    if (lut_) {
        float q[3] = {c[0], c[1], c[2]};
        lut_->apply(q);
        for (int k = 0; k < 3; ++k) c[k] += (q[k] - c[k]) * mix_;
    }
}
}  // namespace fg
