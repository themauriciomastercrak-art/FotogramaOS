#include "engine/looks.h"
#include "engine/parallel.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <numbers>
namespace fg {
namespace {
constexpr double kPi = std::numbers::pi;
std::uint32_t hash(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    std::uint32_t h = a * 374761393u + b * 668265263u + c * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float rnd(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    return float(hash(a, b, c) & 0xffff) / 65535.f;
}
double smooth(double x) {
    x = std::clamp(x, 0., 1.);
    return x * x * (3 - 2 * x);
}
double outBack(double x) {
    x = std::clamp(x, 0., 1.) - 1;
    return 1 + 2.7 * x * x * x + 1.7 * x * x;
}
FilterDef filter(const char* id, const char* name, const char* cat, double exposure, double contrast,
                 double sat, double temp, double tint, std::array<float, 3> sh = {0, 0, 0},
                 std::array<float, 3> hi = {0, 0, 0}, float vig = 0, float grain = 0, double fade = 0) {
    FilterDef f;
    f.id = id;
    f.name = name;
    f.category = cat;
    f.grade.exposure = exposure;
    f.grade.contrast = contrast;
    f.grade.saturation = sat;
    f.grade.temperature = temp;
    f.grade.tint = tint;
    f.grade.lift = {fade, fade, fade};
    std::copy(sh.begin(), sh.end(), f.shadow);
    std::copy(hi.begin(), hi.end(), f.light);
    f.vignette = vig;
    f.grain = grain;
    return f;
}
std::shared_ptr<Image> like(const Image& s) {
    auto o = std::make_shared<Image>(s.w, s.h);
    o->premultiplied = s.premultiplied;
    o->opaque = s.opaque;
    return o;
}
std::uint16_t u16(float v) { return std::uint16_t(std::clamp(v, 0.f, 65535.f) + .5f); }
// Muestra bilineal en píxeles; fuera de la imagen: transparente, o el borde si edge.
void sample(const Image& s, float x, float y, bool edge, float* o) {
    if (edge) {
        x = std::clamp(x, 0.f, float(s.w - 1));
        y = std::clamp(y, 0.f, float(s.h - 1));
    } else if (!(x > -1 && y > -1 && x < float(s.w) && y < float(s.h))) {
        o[0] = o[1] = o[2] = o[3] = 0;
        return;
    }
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const float fx = x - float(x0), fy = y - float(y0);
    auto at = [&](int i, int j, int c) -> float {
        if (i < 0 || j < 0 || i >= s.w || j >= s.h) {
            if (!edge) return 0;
            i = std::clamp(i, 0, s.w - 1);
            j = std::clamp(j, 0, s.h - 1);
        }
        return float(s.row(j)[i * 4 + c]);
    };
    for (int c = 0; c < 4; ++c)
        o[c] = (at(x0, y0, c) * (1 - fx) + at(x0 + 1, y0, c) * fx) * (1 - fy) +
               (at(x0, y0 + 1, c) * (1 - fx) + at(x0 + 1, y0 + 1, c) * fx) * fy;
}
}  // namespace

const std::vector<FilterDef>& filterCatalog() {
    static const std::vector<FilterDef> v = {
        filter("vivido", "Vívido", "Vida", .05, 1.12, 1.35, .02, 0),
        filter("verano", "Verano", "Vida", .18, 1.05, 1.18, .28, .02, {0, .01f, .02f}, {.03f, .02f, 0}),
        filter("comida", "Sabor", "Vida", .15, 1.06, 1.28, .16, .06, {}, {.03f, .01f, 0}),
        filter("paisaje", "Paisaje", "Vida", 0, 1.14, 1.3, -.06, -.08, {0, .01f, .02f}, {.01f, .01f, 0},
               .15f),
        filter("ciudad", "Asfalto", "Vida", 0, 1.15, .82, -.14, 0, {0, .01f, .03f}, {.02f, .01f, 0}, .2f),
        filter("durazno", "Durazno", "Retrato", .2, .94, 1.05, .16, .1, {.03f, .01f, .01f}, {.03f, .01f, 0},
               0, 0, .02),
        filter("porcelana", "Porcelana", "Retrato", .3, .92, .88, -.04, .04, {.01f, .01f, .02f}, {}, 0, 0,
               .02),
        filter("dorado", "Hora dorada", "Retrato", .1, 1.04, 1.12, .4, .04, {.02f, 0, 0}, {.05f, .02f, -.02f},
               .18f),
        filter("niebla", "Niebla", "Retrato", .12, .82, .8, -.05, 0, {.02f, .03f, .04f}, {}, 0, 0, .06),
        filter("cine", "Cine", "Cine", -.05, 1.12, 1.05, .04, 0, {-.02f, .02f, .05f}, {.05f, .02f, -.04f},
               .25f),
        filter("noche", "Noche azul", "Cine", -.35, 1.1, .75, -.4, 0, {-.01f, .01f, .07f}, {-.02f, 0, .03f},
               .35f),
        filter("drama", "Drama", "Cine", -.1, 1.32, .72, .02, 0, {}, {.02f, .01f, -.01f}, .4f),
        filter("neon", "Neón", "Cine", 0, 1.2, 1.4, -.12, .22, {.05f, -.02f, .09f}, {.03f, -.01f, .04f},
               .25f),
        filter("bosque", "Bosque", "Cine", -.08, 1.08, .9, .04, -.22, {0, .03f, .02f}, {.02f, .02f, -.03f},
               .25f),
        filter("carrete", "Carrete 70", "Retro", .08, .95, .92, .22, .03, {.04f, .02f, .01f},
               {.03f, .02f, -.04f}, .22f, .05f, .04),
        filter("sepia", "Sepia", "Retro", .05, 1, 0, 0, 0, {.05f, .02f, -.02f}, {.07f, .02f, -.08f}, .3f,
               .04f, .03),
        filter("cinta", "Cinta 90", "Retro", .05, .9, .85, -.08, .08, {.03f, .01f, .06f}, {.02f, .01f, 0},
               .15f, .09f, .05),
        filter("instantanea", "Instantánea", "Retro", .22, .9, .95, .1, -.05, {.02f, .04f, .05f},
               {.04f, .03f, -.03f}, .12f, .03f, .06),
        filter("bn", "Blanco y negro", "B/N", 0, 1.08, 0, 0, 0),
        filter("bn_duro", "Tinta", "B/N", -.05, 1.55, 0, 0, 0, {}, {}, .3f, .03f),
        filter("bn_suave", "Plata", "B/N", .15, .85, 0, 0, 0, {.01f, .01f, .02f}, {}, 0, .03f, .05),
    };
    return v;
}
const std::vector<LookDef>& effectCatalog() {
    static const std::vector<LookDef> v = {
        {"zoom_in", "Acercar", "Movimiento"}, {"zoom_out", "Alejar", "Movimiento"},
        {"pan", "Paneo", "Movimiento"},       {"pulse", "Latido", "Movimiento"},
        {"shake", "Temblor", "Movimiento"},   {"sway", "Vaivén", "Movimiento"},
        {"focus_in", "Enfocar", "Imagen"},    {"blur", "Desenfoque", "Imagen"},
        {"glow", "Resplandor", "Imagen"},     {"mirror", "Espejo", "Imagen"},
        {"pixel", "Píxeles", "Imagen"},       {"edges", "Contorno neón", "Imagen"},
        {"glitch", "Glitch", "Digital"},      {"rgb", "Separación RGB", "Digital"},
        {"vhs", "Cinta VHS", "Digital"},      {"grain", "Grano", "Digital"},
    };
    return v;
}
const std::vector<LookDef>& transitionCatalog() {
    static const std::vector<LookDef> v = {
        {"dissolve", "Disolvencia", "Básicas"},
        {"black", "Fundido a negro", "Básicas"},
        {"flash", "Destello", "Básicas"},
        {"blur", "Desenfoque", "Básicas"},
        {"push_left", "Empujar izq.", "Movimiento"},
        {"push_right", "Empujar der.", "Movimiento"},
        {"push_up", "Empujar arriba", "Movimiento"},
        {"push_down", "Empujar abajo", "Movimiento"},
        {"zoom", "Zoom", "Movimiento"},
        {"spin", "Giro", "Movimiento"},
        {"whip", "Barrido rápido", "Movimiento"},
        {"wipe", "Cortina", "Formas"},
        {"circle", "Círculo", "Formas"},
        {"diamond", "Rombo", "Formas"},
        {"clock", "Reloj", "Formas"},
        {"blinds", "Persianas", "Formas"},
        {"glitch", "Glitch", "Digital"},
        {"pixel", "Píxeles", "Digital"},
        {"tiles", "Mosaico", "Digital"},
    };
    return v;
}
const FilterDef* findFilter(const std::string& id) {
    for (auto& f : filterCatalog())
        if (f.id == id) return &f;
    return nullptr;
}

FilterKernel::FilterKernel(const FilterDef& d, double mix)
    : d_(d), k_(d.grade), mix_(std::clamp(mix, 0., 1.)) {}
void FilterKernel::apply(float* c, float u, float v, std::uint32_t x, std::uint32_t y,
                         std::uint32_t seed) const {
    float q[3] = {c[0], c[1], c[2]};
    k_.apply(q);
    const float l = std::clamp(.2126f * q[0] + .7152f * q[1] + .0722f * q[2], 0.f, 1.f),
                a = (1 - l) * (1 - l), b = l * l;
    for (int i = 0; i < 3; ++i) q[i] += d_.shadow[i] * a * 2 + d_.light[i] * b * 2;
    if (d_.vignette > 0) {
        const float dx = u - .5f, dy = v - .5f,
                    r = (dx * dx + dy * dy) * 2;  // 0 en el centro, 1 en la esquina
        const float g = 1 - d_.vignette * r * r * 1.6f;
        for (int i = 0; i < 3; ++i) q[i] *= std::max(0.f, g);
    }
    if (d_.grain > 0) {
        const float n = (rnd(x, y, seed) + rnd(y, x, seed + 7) - 1) * d_.grain;
        for (int i = 0; i < 3; ++i) q[i] += n;
    }
    for (int i = 0; i < 3; ++i) c[i] += (q[i] - c[i]) * float(mix_);
}

Pose effectPose(const std::string& id, double m, double t, double dur) {
    Pose p;
    const double k = std::clamp(t / std::max(.001, dur), 0., 1.), w = 2 * kPi * t;
    if (id == "zoom_in")
        p.scale = 1 + .3 * m * k;
    else if (id == "zoom_out")
        p.scale = 1 + .3 * m * (1 - k);
    else if (id == "pan") {
        p.scale = 1 + .24 * m;
        p.dx = .1 * m * (1 - 2 * k);
    } else if (id == "pulse")
        p.scale = 1 + .1 * m * std::pow(std::max(0., 1 - std::fmod(t, .5) * 3), 2);
    else if (id == "shake") {  // suma de senos inconmensurables: irregular pero continua
        p.scale = 1 + .08 * m;
        p.dx = .017 * m * (std::sin(w * 5.3) + std::sin(w * 8.1 + 1)) / 1.2;
        p.dy = .015 * m * (std::sin(w * 6.1 + 2) + std::sin(w * 9.7)) / 1.2;
        p.rotation = .8 * m * std::sin(w * 4.7);
    } else if (id == "sway") {
        p.scale = 1 + .16 * m;
        p.rotation = 4 * m * std::sin(w * .5);
    }
    return p;
}
Pose titlePose(const std::string& a, double t, double dur) {
    Pose p;
    const double left = dur - t, out = std::clamp(left / .2, 0., 1.);
    if (a.empty()) return p;
    p.opacity = out;
    if (a == "pop") {
        p.scale = std::max(.01, outBack(t / .35));
        p.opacity *= std::clamp(t / .12, 0., 1.);
    } else if (a == "slide_up") {
        p.dy = .08 * (1 - smooth(t / .4));
        p.opacity *= smooth(t / .3);
    } else if (a == "bounce") {
        p.dy = -.03 * std::abs(std::sin(t * 2 * kPi)) * std::exp(-t * 1.6) * 2;
        p.opacity *= std::clamp(t / .1, 0., 1.);
    } else if (a == "fade")
        p.opacity = smooth(t / .4) * smooth(left / .4);
    return p;
}
int typewriterLetters(const std::string& s, double t) {
    int n = 0;
    for (unsigned char c : s) n += (c & 0xc0) != 0x80;
    return std::min(n, int(t * 18) + 1);
}

ImagePtr blurred(const ImagePtr& src, double radius) {
    const int r = int(std::lround(radius));
    if (r < 1) return src;
    ImagePtr cur = src;
    for (int pass = 0; pass < 2; ++pass) {  // dos cajas por eje: triangular, sin aspecto de bloque
        auto h = like(*cur), v = like(*cur);
        const Image& s = *cur;
        const float inv = 1.f / float(2 * r + 1);
        parallelFor(s.h, 16, [&](int a, int b) {
            for (int y = a; y < b; ++y) {
                const auto* in = s.row(y);
                auto* out = h->row(y);
                std::uint32_t acc[4] = {};
                for (int i = -r; i <= r; ++i)
                    for (int c = 0; c < 4; ++c) acc[c] += in[std::clamp(i, 0, s.w - 1) * 4 + c];
                for (int x = 0; x < s.w; ++x) {
                    const auto *add = in + std::min(x + r + 1, s.w - 1) * 4,
                               *rem = in + std::max(x - r, 0) * 4;
                    for (int c = 0; c < 4; ++c) {
                        out[x * 4 + c] = std::uint16_t(float(acc[c]) * inv);
                        acc[c] += add[c];
                        acc[c] -= rem[c];
                    }
                }
            }
        });
        parallelFor(s.w, 32, [&](int a, int b) {  // columnas por bandas: recorre memoria por filas
            std::vector<std::uint32_t> acc(size_t(b - a) * 4, 0);
            for (int i = -r; i <= r; ++i) {
                const auto* in = h->row(std::clamp(i, 0, s.h - 1)) + a * 4;
                for (size_t k = 0; k < acc.size(); ++k) acc[k] += in[k];
            }
            for (int y = 0; y < s.h; ++y) {
                auto* out = v->row(y) + a * 4;
                const auto *add = h->row(std::min(y + r + 1, s.h - 1)) + a * 4,
                           *rem = h->row(std::max(y - r, 0)) + a * 4;
                for (size_t k = 0; k < acc.size(); ++k) {
                    out[k] = std::uint16_t(float(acc[k]) * inv);
                    acc[k] += add[k];
                    acc[k] -= rem[k];
                }
            }
        });
        cur = v;
    }
    return cur;
}

ImagePtr stylize(ImagePtr s, const std::string& id, double m, double t) {
    m = std::clamp(m, 0., 1.);
    if (!s || m <= 0) return s;
    const int w = s->w, h = s->h;
    const auto seed = std::uint32_t(std::max(0., t * 24));
    if (id == "blur") return blurred(s, h * .02 * m);
    if (id == "focus_in") return t >= .8 ? s : blurred(s, h * .04 * m * (1 - smooth(t / .8)));
    auto run = [&](auto fn) {
        auto o = like(*s);
        parallelFor(h, 16, [&](int a, int b) {
            for (int y = a; y < b; ++y) fn(y, s->row(y), o->row(y));
        });
        return ImagePtr(o);
    };
    if (id == "glow") {
        const auto g = blurred(s, h * .025);
        return run([&](int y, const std::uint16_t* in, std::uint16_t* out) {
            const auto* b = g->row(y);
            for (int i = 0; i < w * 4; ++i) {
                if (i % 4 == 3) {
                    out[i] = in[i];
                    continue;
                }
                const float x = in[i] / 65535.f, q = b[i] / 65535.f, sc = 1 - (1 - x) * (1 - q * q * .9f);
                out[i] = u16((x + (sc - x) * float(m)) * 65535.f);
            }
        });
    }
    if (id == "mirror")
        return run([&](int, const std::uint16_t* in, std::uint16_t* out) {
            for (int x = 0; x < w; ++x) std::memcpy(out + x * 4, in + (x < w / 2 ? x : w - 1 - x) * 4, 8);
        });
    if (id == "pixel") {
        const int b = std::max(1, int(h * .035 * m));
        return run([&](int y, const std::uint16_t*, std::uint16_t* out) {
            const auto* in = s->row(std::min(h - 1, y / b * b + b / 2));
            for (int x = 0; x < w; ++x)
                std::memcpy(out + x * 4, in + std::min(w - 1, x / b * b + b / 2) * 4, 8);
        });
    }
    if (id == "edges")
        return run([&](int y, const std::uint16_t* in, std::uint16_t* out) {
            const int d = std::max(1, h / 540);
            const auto *up = s->row(std::max(0, y - d)), *dn = s->row(std::min(h - 1, y + d));
            for (int x = 0; x < w; ++x) {
                const int l = std::max(0, x - d) * 4, r = std::min(w - 1, x + d) * 4;
                float e = 0;
                for (int c = 0; c < 3; ++c)
                    e += std::abs(float(in[r + c]) - in[l + c]) +
                         std::abs(float(dn[x * 4 + c]) - up[x * 4 + c]);
                e = std::min(1.f, e / 65535.f * 1.6f);
                const float hue = float(x) / float(w) * 2 + float(t) * .4f;
                for (int c = 0; c < 3; ++c) {
                    const float neon =
                        e * (.55f + .45f * std::sin(float(2 * kPi) * hue + float(c) * 2.1f)) * 65535.f;
                    out[x * 4 + c] = u16(in[x * 4 + c] * (1 - .85f * float(m)) + neon * float(m) * 1.3f);
                }
                out[x * 4 + 3] = in[x * 4 + 3];
            }
        });
    if (id == "rgb" || id == "vhs" || id == "glitch") {
        const bool burst = id == "glitch" && std::fmod(t, 1.1) < .38;
        if (id == "glitch" && !burst) return s;
        const int base = int(w *
                             (id == "rgb"   ? .012 + .006 * std::sin(t * 5)
                              : id == "vhs" ? .004
                                            : .014) *
                             m);
        return run([&](int y, const std::uint16_t* in, std::uint16_t* out) {
            int off = 0;
            if (id == "glitch") {
                const auto band = std::uint32_t(y * 22 / h);
                if (rnd(band, seed, 3) > .62f)
                    off = int((rnd(band, seed, 9) - .5f) * float(w) * .16f * float(m));
            } else if (id == "vhs") {
                off = int(std::sin(y * 40. / h + t * 6) * w * .0015 * m);
                const double bar = std::fmod(t * .35, 1.2) * h;
                if (std::abs(y - bar) < h * .02)
                    off += int((rnd(std::uint32_t(y), seed, 1) - .2f) * float(w) * .05f * float(m));
            }
            const float line = id == "vhs" && (y / std::max(1, h / 270)) % 2 ? 1 - .14f * float(m) : 1;
            for (int x = 0; x < w; ++x) {
                const int xs = x + off, a = std::clamp(xs - base, 0, w - 1) * 4,
                          g = std::clamp(xs, 0, w - 1) * 4, b = std::clamp(xs + base, 0, w - 1) * 4;
                float q[3] = {float(in[a]), float(in[g + 1]), float(in[b + 2])};
                if (id == "vhs") {
                    const float n =
                        (rnd(std::uint32_t(x / 2), std::uint32_t(y), seed) - .5f) * 5200 * float(m);
                    for (auto& c : q) c = c * line + n;
                }
                for (int c = 0; c < 3; ++c) out[x * 4 + c] = u16(q[c]);
                out[x * 4 + 3] = std::max({in[a + 3], in[g + 3], in[b + 3]});
            }
        });
    }
    if (id == "grain")
        return run([&](int y, const std::uint16_t* in, std::uint16_t* out) {
            for (int x = 0; x < w; ++x) {
                const float n = (rnd(std::uint32_t(x), std::uint32_t(y), seed) +
                                 rnd(std::uint32_t(y), std::uint32_t(x), seed + 5) - 1) *
                                11000 * float(m);
                for (int c = 0; c < 3; ++c) out[x * 4 + c] = u16(in[x * 4 + c] + n);
                out[x * 4 + 3] = in[x * 4 + 3];
            }
        });
    return s;
}

ImagePtr mixTransition(const ImagePtr& a0, const ImagePtr& b0, const std::string& id, double p,
                       std::uint32_t seed) {
    p = std::clamp(p, 0., 1.);
    ImagePtr a = a0, b = b0;
    const int w = a->w, h = a->h;
    const float W = float(w), H = float(h), e = float(smooth(p)), P = float(p);
    if (id == "blur") {
        const double r = h * .05 * std::sin(kPi * p);
        if (p < .8) a = blurred(a, r);
        if (p > .2) b = blurred(b, r);
    }
    auto o = std::make_shared<Image>(w, h);
    o->premultiplied = true;
    o->opaque = false;
    // Cada caso devuelve cuánto pesa b (0..1) y deja en qa/qb las muestras de cada lado.
    auto run = [&](auto fn) {
        parallelFor(h, 8, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                auto* d = o->row(y);
                for (int x = 0; x < w; ++x) {
                    float qa[4], qb[4], add = 0, gain = 1;
                    const float k = fn(float(x), float(y), qa, qb, add, gain);
                    for (int c = 0; c < 4; ++c) {
                        float v = (qa[c] + (qb[c] - qa[c]) * k);
                        if (c < 3)
                            v = v * gain + add * 65535.f;
                        else if (add > 0)
                            v = std::max(v, add * 65535.f);
                        d[x * 4 + c] = u16(v);
                    }
                }
            }
        });
        return ImagePtr(o);
    };
    auto px = [](const Image& s, float x, float y, float* q) {
        const auto* r = s.row(int(y)) + int(x) * 4;
        for (int c = 0; c < 4; ++c) q[c] = float(r[c]);
    };
    auto shape = [&](auto edge) {  // edge(x,y) < 0: ya se ve b. Borde suave de ~1,5 % del alto.
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            px(*a, x, y, qa);
            px(*b, x, y, qb);
            return std::clamp(.5f - edge(x, y) / (H * .015f), 0.f, 1.f);
        });
    };
    if (id == "black")
        return run([&](float x, float y, float* qa, float* qb, float&, float& g) {
            px(*a, x, y, qa);
            px(*b, x, y, qb);
            g = std::abs(1 - 2 * P);
            return P < .5f ? 0.f : 1.f;
        });
    if (id == "flash")
        return run([&](float x, float y, float* qa, float* qb, float& add, float&) {
            px(*a, x, y, qa);
            px(*b, x, y, qb);
            const float q = P < .35f ? P / .35f : 1 - (P - .35f) / .65f;
            add = q * q;
            return P < .35f ? 0.f : 1.f;
        });
    if (id.rfind("push_", 0) == 0 || id == "whip") {
        const float dx = id == "push_left" || id == "whip" ? -W
                         : id == "push_right"              ? W
                                                           : 0,
                    dy = id == "push_up"     ? -H
                         : id == "push_down" ? H
                                             : 0;
        const int taps = id == "whip" ? 12 : 1;
        const float len = id == "whip" ? W * .22f * float(std::sin(kPi * p)) : 0;
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            float s[4] = {};
            for (int i = 0; i < taps; ++i) {
                const float o1 = taps > 1 ? (float(i) / float(taps - 1) - .5f) * len : 0, X = x - dx * e + o1,
                            Y = y - dy * e;
                const bool inA = X >= 0 && X < W && Y >= 0 && Y < H;
                float q[4];
                if (inA)
                    sample(*a, X, Y, true, q);
                else
                    sample(*b, X + dx, Y + dy, true, q);
                for (int c = 0; c < 4; ++c) s[c] += q[c] / float(taps);
            }
            std::copy(s, s + 4, qa);
            std::copy(s, s + 4, qb);
            return 0.f;
        });
    }
    if (id == "zoom" || id == "spin") {
        const bool spin = id == "spin";
        const float sa = 1 + 1.6f * e, sb = spin ? .5f + .5f * e : .55f + .45f * e;
        const float ra = spin ? e * 1.6f : 0, rb = spin ? (e - 1) * 1.6f : 0;
        const float ca = std::cos(ra), na = std::sin(ra), cb = std::cos(rb), nb = std::sin(rb);
        const float k = std::clamp((P - .25f) / .5f, 0.f, 1.f);
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            const float X = x - W / 2, Y = y - H / 2;
            sample(*a, (X * ca + Y * na) / sa + W / 2, (-X * na + Y * ca) / sa + H / 2, true, qa);
            sample(*b, (X * cb + Y * nb) / sb + W / 2, (-X * nb + Y * cb) / sb + H / 2, true, qb);
            return k;
        });
    }
    if (id == "wipe") return shape([&](float x, float) { return x - (W + H * .03f) * e + H * .015f; });
    const float diag = std::sqrt(W * W + H * H) / 2 * 1.03f;
    if (id == "circle")
        return shape([&](float x, float y) { return std::hypot(x - W / 2, y - H / 2) - diag * e; });
    if (id == "diamond")
        return shape([&](float x, float y) {
            return std::abs(x - W / 2) + std::abs(y - H / 2) - (W + H) / 2 * 1.03f * e;
        });
    if (id == "clock")
        return shape([&](float x, float y) {
            const float dx = x - W / 2, dy = y - H / 2;
            float an = std::atan2(dx, -dy) / float(2 * kPi);
            if (an < 0) an += 1;
            return (an * 1.02f - P * 1.04f + .01f) * float(2 * kPi) * std::max(H * .05f, std::hypot(dx, dy));
        });
    if (id == "blinds") {
        const float n = H / 9;
        return shape([&](float, float y) { return std::fmod(y, n) - (n + H * .02f) * e + H * .01f; });
    }
    if (id == "pixel") {
        const int q = std::max(1, int(H * .09f * float(std::sin(kPi * p))));
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            const float X = std::min(W - 1, float(int(x) / q * q + q / 2)),
                        Y = std::min(H - 1, float(int(y) / q * q + q / 2));
            px(*a, X, Y, qa);
            px(*b, X, Y, qb);
            return std::clamp((P - .35f) / .3f, 0.f, 1.f);
        });
    }
    if (id == "tiles") {
        const float q = H / 6;
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            px(*a, x, y, qa);
            px(*b, x, y, qb);
            return std::clamp((P * 1.5f - rnd(std::uint32_t(x / q), std::uint32_t(y / q), 11)) * 2, 0.f, 1.f);
        });
    }
    if (id == "glitch") {
        const float m = float(std::sin(kPi * p));
        return run([&](float x, float y, float* qa, float* qb, float&, float&) {
            const auto band = std::uint32_t(y * 18 / H);
            const float off = (rnd(band, seed / 2, 5) - .5f) * W * .3f * m *
                              (rnd(band, seed / 2, 8) > .45f ? 1.f : .1f),
                        sp = W * .015f * m;
            float q[4];
            for (auto [im, out] : {std::pair{a.get(), qa}, std::pair{b.get(), qb}}) {
                for (int c = 0; c < 3; ++c) {
                    px(*im, std::clamp(x + off + float(c - 1) * sp, 0.f, W - 1), y, q);
                    out[c] = q[c];
                    out[3] = q[3];
                }
            }
            return P + (rnd(band, seed / 2, 21) - .5f) * m > .5f ? 1.f : 0.f;
        });
    }
    return run([&](float x, float y, float* qa, float* qb, float&,
                   float&) {  // disolvencia, desenfoque, id desconocido
        px(*a, x, y, qa);
        px(*b, x, y, qb);
        return id == "blur" ? e : P;
    });
}
ImagePtr isolate(const ImagePtr& src, const ImagePtr& matte, Cutout cut, const ChromaKey& key) {
    const bool sil = cut != Cutout::None && matte && matte->w == src->w && matte->h == src->h;
    if (!sil && !key.on) return src;
    float kb = 0, kr = 0, len = 1;
    const float tol = float(key.tolerance) * .5f, soft = std::max(.01f, float(key.softness) * .5f),
                spill = float(key.spill);
    if (key.on) {
        unsigned v = 0x00d000;
        if (key.color.size() == 7) v = unsigned(std::strtoul(key.color.c_str() + 1, nullptr, 16));
        const float r = float(v >> 16 & 255) / 255, g = float(v >> 8 & 255) / 255, b = float(v & 255) / 255,
                    y = .2126f * r + .7152f * g + .0722f * b;
        kb = (b - y) / 1.8556f;
        kr = (r - y) / 1.5748f;
        len = std::max(.02f, std::sqrt(kb * kb + kr * kr));
    }
    const ImagePtr back = sil && cut == Cutout::Blur ? blurred(src, std::max(src->w, src->h) / 42.) : nullptr;
    auto o = std::make_shared<Image>(src->w, src->h);
    o->premultiplied = true;
    o->opaque = src->opaque && !key.on && back != nullptr;
    parallelFor(src->h, 16, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const auto* s = src->row(y);
            const auto* m = sil ? matte->row(y) : nullptr;
            const auto* bg = back ? back->row(y) : nullptr;
            auto* d = o->row(y);
            for (int x = 0; x < src->w; ++x, s += 4, d += 4) {
                const float sa = src->opaque ? 1.f : float(s[3]) / 65535.f;
                float c[3], a = 1;
                for (int i = 0; i < 3; ++i) {
                    c[i] = float(s[i]) / 65535.f;
                    if (src->premultiplied && sa > 0) c[i] /= sa;
                }
                if (key.on) {
                    const float l = .2126f * c[0] + .7152f * c[1] + .0722f * c[2], cb = (c[2] - l) / 1.8556f,
                                cr = (c[0] - l) / 1.5748f, dist = std::hypot(cb - kb, cr - kr),
                                t = std::clamp((dist - tol) / soft, 0.f, 1.f);
                    a = t * t * (3 - 2 * t);
                    // Quita el reflejo del color de la pantalla sin tocar los demás tonos.
                    const float along = (cb * kb + cr * kr) / len;
                    if (along > 0 && spill > 0) {
                        const float q = along * spill / len, nb = cb - kb * q, nr = cr - kr * q;
                        c[0] = l + 1.5748f * nr;
                        c[2] = l + 1.8556f * nb;
                        c[1] = (l - .2126f * c[0] - .0722f * c[2]) / .7152f;
                    }
                }
                if (m) {
                    const float p = std::clamp((float(m[x * 4 + 1]) / 65535.f - .06f) / .88f, 0.f, 1.f);
                    if (bg)
                        for (int i = 0; i < 3; ++i) c[i] = c[i] * p + float(bg[x * 4 + i]) / 65535.f * (1 - p);
                    else
                        a *= p;
                }
                a *= sa;
                for (int i = 0; i < 3; ++i)
                    d[i] = std::uint16_t(std::clamp(c[i], 0.f, 1.f) * a * 65535.f + .5f);
                d[3] = std::uint16_t(a * 65535.f + .5f);
            }
        }
    });
    return o;
}
}  // namespace fg
