#include "engine/compositor.h"
#include "engine/parallel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <utility>

namespace fg {
ImagePtr ReaderPool::frame(const std::string& path, Tick t, int w, int h) {
    Entry e;
    e.path = path;
    {
        std::lock_guard l(m_);
        int best = -1, same = 0;
        Tick cost = 0;
        std::uint64_t oldest = ~0ull;
        int old = -1;
        for (size_t i = 0; i < idle_.size(); ++i)
            if (idle_[i].path == path) {
                ++same;
                if (idle_[i].used < oldest) {
                    oldest = idle_[i].used;
                    old = int(i);
                }
                const Tick d = t - idle_[i].pos;
                if (d >= 0 && d <= kTicksPerSecond && (best < 0 || d < cost)) {
                    best = int(i);
                    cost = d;
                }
            }
        if (best < 0 && same >= 3) best = old;  // máximo de lectores ociosos por archivo
        if (best >= 0) {
            e = std::move(idle_[size_t(best)]);
            idle_.erase(idle_.begin() + best);
        }
    }
    if (!e.r) e.r = std::make_unique<VideoReader>(path, hw_);
    auto img = e.r->frameAt(t, w, h);
    e.pos = t;
    std::lock_guard l(m_);
    e.used = ++tick_;
    names_[path] = e.r->decoderName();
    idle_.push_back(std::move(e));
    if (idle_.size() > maxIdle_)
        idle_.erase(
            std::min_element(idle_.begin(), idle_.end(), [](auto& a, auto& b) { return a.used < b.used; }));
    return img;
}
std::string ReaderPool::decoderFor(const std::string& p) const {
    std::lock_guard l(m_);
    auto it = names_.find(p);
    return it == names_.end() ? "" : it->second;
}

static Clip animated(const Clip& c, Tick local) {
    Clip a = c;
    if (!c.keys.empty()) a.xf = c.xfAt(local);
    return a;
}
void Compositor::report(const std::string& e) {
    std::lock_guard l(em_);
    if (seen_.insert(e).second) errors_.push_back(e);
}
std::vector<std::string> Compositor::takeErrors() {
    std::lock_guard l(em_);
    return std::exchange(errors_, {});
}
std::shared_ptr<const GradeKernel> Compositor::kernel(const Grade& g) {
    if (g.isIdentity()) return {};
    for (auto& k : kernels_)
        if (k->grade() == g) return k;
    if (kernels_.size() > 64) kernels_.erase(kernels_.begin());
    kernels_.push_back(std::make_shared<GradeKernel>(g));
    if (!kernels_.back()->error().empty()) report(kernels_.back()->error());
    return kernels_.back();
}

Compositor::Placed Compositor::source(const Project& p, const Clip& c, Tick local, const RenderOptions& o,
                                      int depth, bool compose) {
    Placed r{nullptr, o.width * (.5 + c.xf.x), o.height * (.5 + c.xf.y), double(o.width) * c.xf.scale,
             double(o.height) * c.xf.scale};
    if (c.source == SourceKind::Title) {
        if (!titles_) {
            report("Los títulos necesitan la aplicación: este motor no tiene rasterizador de texto");
            return r;
        }
        TitleSpec spec = c.title;
        if (spec.anim == "typewriter") spec.visible = typewriterLetters(spec.text, toSeconds(local));
        if (!spec.wordMode.empty() && !spec.words.empty()) {
            const double at = toSeconds(local + c.curveOffset) + 1e-6;
            int k = -1;
            while (size_t(k + 1) < spec.words.size() && spec.words[size_t(k + 1)] <= at) ++k;
            spec.active = std::max(0, k);
        }
        const std::pair key{spec, std::pair{o.width, o.height}};
        for (auto& [k, img] : titleCache_)
            if (k == key) {
                r.img = img;
                return r;
            }
        if (titleCache_.size() > 32) titleCache_.erase(titleCache_.begin());
        r.img = titles_(spec, o.width, o.height);
        titleCache_.emplace_back(key, r.img);
        return r;
    }
    if (c.source == SourceKind::Sequence) {
        if (depth < 8) r.img = renderDepth(p, c.sourceId, c.sourceAt(local), o, depth + 1);
        return r;
    }
    auto* m = p.findMedia(c.sourceId);
    if (!m || m->width <= 0 || m->height <= 0) {
        report((m ? m->name : c.name) + ": no se puede leer la imagen");
        return r;
    }
    if (!m->hasVideo) return r;
    const double fx = double(o.width) / m->width, fy = double(o.height) / m->height,
                 fit = o.fill ? std::max(fx, fy) : std::min(fx, fy);
    r.w = m->width * fit * c.xf.scale;
    r.h = m->height * fit * c.xf.scale;
    // Se decodifica ya al tamaño de destino (nunca por encima del nativo): menos memoria y menos muestreo.
    // Con zoom animado se decodifica una vez al mayor tamaño: el tamaño no cambia en cada fotograma.
    double grow = 1;
    for (auto& k : c.keys) grow = std::max(grow, k.scale / std::max(1e-6, c.xf.scale));
    const double lim =
        std::min(grow, std::min(double(m->width) / r.w, double(m->height) / r.h));
    const int dw = std::max(2, int(std::lround(r.w * lim))), dh = std::max(2, int(std::lround(r.h * lim)));
    const Tick st = c.sourceAt(local);
    const bool px = o.proxies && !m->proxyPath.empty();
    for (const std::string& path :
         px ? std::vector<std::string>{m->proxyPath, m->path} : std::vector<std::string>{m->path}) {
        const FrameCache::Key key{path, m->isImage ? 0 : st, dw, dh};
        if (cache_)
            if ((r.img = cache_->get(key))) break;
        try {
            r.img = pool_->frame(path, key.t, dw, dh);
            if (r.img) {
                if (cache_) cache_->put(key, r.img);
                break;
            }
        } catch (const std::exception& e) {
            report(m->name + ": " + e.what());
        }
    }
    if (!r.img || !compose || (!c.chroma.on && c.cutout == Cutout::None)) return r;
    ImagePtr matte;
    if (c.cutout != Cutout::None && !m->mattePath.empty()) {
        const FrameCache::Key key{m->mattePath, m->isImage ? 0 : std::max<Tick>(0, st - m->matteFrom), dw, dh};
        if (cache_) matte = cache_->get(key);
        if (!matte) try {
                matte = pool_->frame(key.path, key.t, dw, dh);
                if (matte && cache_) cache_->put(key, matte);
            } catch (const std::exception& e) {
                report(m->name + ": falta la silueta para quitar el fondo (" + e.what() + ")");
            }
    }
    r.img = isolate(r.img, matte, c.cutout, c.chroma);
    return r;
}

const FilterKernel* Compositor::filterKernel(const std::string& id, double mix) {
    if (id.empty() || mix <= 0) return nullptr;
    for (auto& f : filters_)
        if (f->id() == id && f->mix() == mix) return f.get();
    auto* def = findFilter(id);
    if (!def) return nullptr;
    if (filters_.size() > 256) filters_.clear();
    filters_.push_back(std::make_unique<FilterKernel>(*def, mix));
    return filters_.back().get();
}
Compositor::Placed Compositor::layer(const Project& p, const Clip& c, Tick local, const RenderOptions& o,
                                     int depth) {
    Placed s = source(p, c, local, o, depth);
    s.rot = c.xf.rotation;
    const double sec = toSeconds(local), dur = toSeconds(c.duration);
    s.seed = std::uint32_t(std::llround(sec * 24));  // grano y glitch cambian 24 veces por segundo
    if (!s.img) return s;
    s.filter = filterKernel(c.look.filter, c.look.filterMix);
    auto pose = [&](const Pose& q) {
        s.w *= q.scale;
        s.h *= q.scale;
        s.cx += q.dx * o.width;
        s.cy += q.dy * o.height;
        s.rot += q.rotation;
        s.op *= q.opacity;
    };
    if (!c.look.effect.empty()) {
        s.img = stylize(s.img, c.look.effect, c.look.effectMix, sec);
        pose(effectPose(c.look.effect, c.look.effectMix, sec, dur));
    }
    if (c.source == SourceKind::Title) pose(titlePose(c.title.anim, sec, dur));
    return s;
}

void Compositor::draw(Image& dst, const Placed& s, const Clip& c, double opacity) {
    opacity = std::clamp(opacity * c.xf.opacity * s.op, 0.0, 1.0);
    if (!s.img || opacity <= 0 || s.w < 1 || s.h < 1) return;
    const Image& src = *s.img;
    const auto k = kernel(c.grade);
    const BlendMode mode = c.xf.blend;
    const float op = float(opacity);
    const double rad = s.rot * std::numbers::pi / 180, cs = std::cos(rad), sn = std::sin(rad);
    const double bw = (std::abs(s.w * cs) + std::abs(s.h * sn)) / 2,
                 bh = (std::abs(s.w * sn) + std::abs(s.h * cs)) / 2;
    const bool direct =
        s.rot == 0 && int(std::lround(s.w)) == src.w && int(std::lround(s.h)) == src.h;  // sin remuestreo
    const int ox = int(std::lround(s.cx - s.w / 2)), oy = int(std::lround(s.cy - s.h / 2));
    const int x0 = std::max(0, direct ? ox : int(std::floor(s.cx - bw))),
              x1 = std::min(dst.w, direct ? ox + src.w : int(std::ceil(s.cx + bw)));
    const int y0 = std::max(0, direct ? oy : int(std::floor(s.cy - bh))),
              y1 = std::min(dst.h, direct ? oy + src.h : int(std::ceil(s.cy + bh)));
    if (x0 >= x1 || y0 >= y1) return;
    const bool copy = direct && src.opaque && !k && !s.filter && op == 1.f && mode == BlendMode::Normal;
    parallelFor(y1 - y0, 16, [&](int a, int b) {
        for (int y = y0 + a; y < y0 + b; ++y) {
            std::uint16_t* d = dst.row(y) + x0 * 4;
            if (copy) {
                std::memcpy(d, src.row(y - oy) + (x0 - ox) * 4, size_t(x1 - x0) * 8);
                continue;
            }
            for (int x = x0; x < x1; ++x, d += 4) {
                float f[4], nx, ny;
                if (direct) {
                    nx = float(x - ox) / float(src.w);
                    ny = float(y - oy) / float(src.h);
                    const auto* q = src.row(y - oy) + (x - ox) * 4;
                    for (int i = 0; i < 4; ++i) f[i] = float(q[i]) * (1.f / 65535.f);
                } else {
                    const double dx = x + .5 - s.cx, dy = y + .5 - s.cy;
                    const double u = ((dx * cs + dy * sn) / s.w + .5) * src.w - .5,
                                 v = ((-dx * sn + dy * cs) / s.h + .5) * src.h - .5;
                    if (u < -.5 || v < -.5 || u > src.w - .5 || v > src.h - .5) continue;
                    nx = float(u) / float(src.w);
                    ny = float(v) / float(src.h);
                    const int iu = int(std::floor(u)), iv = int(std::floor(v));
                    const float fu = float(u - iu), fv = float(v - iv);
                    const int u0 = std::max(iu, 0), u1 = std::min(iu + 1, src.w - 1), v0 = std::max(iv, 0),
                              v1 = std::min(iv + 1, src.h - 1);
                    const auto *p = src.row(v0) + u0 * 4, *q = src.row(v0) + u1 * 4,
                               *r = src.row(v1) + u0 * 4, *w = src.row(v1) + u1 * 4;
                    for (int i = 0; i < 4; ++i)
                        f[i] = ((float(p[i]) * (1 - fu) + float(q[i]) * fu) * (1 - fv) +
                                (float(r[i]) * (1 - fu) + float(w[i]) * fu) * fv) *
                               (1.f / 65535.f);
                }
                float as = src.opaque ? 1.f : f[3];
                if (as <= 0) continue;
                if (src.premultiplied && as < 1.f)
                    for (int i = 0; i < 3; ++i) f[i] = std::min(1.f, f[i] / as);
                if (k) k->apply(f);
                if (s.filter) s.filter->apply(f, nx, ny, std::uint32_t(x), std::uint32_t(y), s.seed);
                as *= op;
                const float ab = float(d[3]) * (1.f / 65535.f);
                for (int i = 0; i < 3; ++i) {
                    const float s1 = std::clamp(f[i], 0.f, 1.f), b1 = float(d[i]) * (1.f / 65535.f);
                    float o;  // b1 premultiplicado
                    switch (mode) {
                        case BlendMode::Add:
                            o = b1 + s1 * as;
                            break;
                        case BlendMode::Multiply:
                            o = s1 * as * (1 - ab) + b1 * (1 - as) + as * s1 * b1;
                            break;
                        case BlendMode::Screen:
                            o = s1 * as + b1 - as * s1 * b1;
                            break;
                        default:
                            o = s1 * as + b1 * (1 - as);
                    }
                    d[i] = std::uint16_t(std::min(o, 1.f) * 65535.f + .5f);
                }
                d[3] = std::uint16_t(std::min(1.f, as + ab * (1 - as)) * 65535.f + .5f);
            }
        }
    });
}

std::shared_ptr<Image> Compositor::render(const Project& p, Id seq, Tick t, const RenderOptions& o) {
    return renderDepth(p, seq, t, o, 0);
}
std::shared_ptr<Image> Compositor::renderDepth(const Project& p, Id seq, Tick t, const RenderOptions& o,
                                               int depth) {
    auto img = std::make_shared<Image>(o.width, o.height);
    img->premultiplied = true;
    img->opaque = false;
    std::memset(img->px.get(), 0, img->bytes());
    auto* s = p.findSequence(seq);
    if (!s) return img;
    auto show = [&](Image& dst, const Clip& c, Tick local, double op) {
        if (c.keys.empty())
            draw(dst, layer(p, c, local, o, depth), c, op);
        else {
            const Clip a = animated(c, local);
            draw(dst, layer(p, a, local, o, depth), a, op);
        }
    };
    for (auto& tr : s->tracks) {
        if (tr->kind != TrackKind::Video || !tr->enabled) continue;
        const Clip* c = tr->clipAt(t);
        if (!c || !c->enabled) continue;
        const Tick local = t - c->start;
        double op = 1;
        if (c->transitionIn > 0 && local < c->transitionIn && !c->transition.empty() &&
            c->transition != "dissolve") {
            // Transición con forma: se dibujan los dos lados por separado y se combinan en un solo paso.
            const double pr = (double(local) + double(frameDuration(s->fps)) / 2) / double(c->transitionIn);
            auto blank = [&] {
                auto l = std::make_shared<Image>(o.width, o.height);
                l->premultiplied = true;
                l->opaque = false;
                std::memset(l->px.get(), 0, l->bytes());
                return l;
            };
            auto a = blank(), b = blank();
            if (c != tr->clips.data() && (c - 1)->end() == c->start && (c - 1)->enabled)
                show(*a, *(c - 1), t - (c - 1)->start, 1);
            show(*b, *c, local, 1);
            const auto mixed = mixTransition(a, b, c->transition, pr, std::uint32_t(tickToFrame(t, s->fps)));
            Clip plain;
            draw(*img, {mixed, o.width / 2., o.height / 2., double(o.width), double(o.height)}, plain, 1);
            continue;
        }
        if (c->transitionIn > 0 && local < c->transitionIn) {
            op = (double(local) + double(frameDuration(s->fps)) / 2) / double(c->transitionIn);
            if (c != tr->clips.data() && (c - 1)->end() == c->start && (c - 1)->enabled)
                show(*img, *(c - 1), t - (c - 1)->start, 1);
        }
        if (c->fadeIn > 0) op *= std::min(1.0, double(local) / double(c->fadeIn));
        if (c->fadeOut > 0) op *= std::min(1.0, double(c->duration - local) / double(c->fadeOut));
        if (op > 0) show(*img, *c, local, op);
    }
    return img;
}
void Compositor::prefetch(const Project& p, Id seq, Tick t, const RenderOptions& o) {
    auto* s = p.findSequence(seq);
    if (!s) return;
    for (auto& tr : s->tracks)
        if (tr->kind == TrackKind::Video && tr->enabled)
            if (const Clip* c = tr->clipAt(t); c && c->enabled && c->source == SourceKind::Media)
                source(p, animated(*c, t - c->start), t - c->start, o, 0, false);
}
}  // namespace fg
