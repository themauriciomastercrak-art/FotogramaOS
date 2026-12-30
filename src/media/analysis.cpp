#include "media/analysis.h"
#include "media/encoder.h"
#include "media/reader.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>

namespace fg {
PeaksPtr computePeaks(const std::string& path, Tick dur, const std::atomic<bool>& cancel) {
    AudioReader r(path, Peaks::kRate);
    auto p = std::make_shared<Peaks>();
    std::vector<float> b(Peaks::kStep * 100 * 2);
    const std::int64_t total = tickToSample(dur, Peaks::kRate);
    p->mm.reserve(size_t(total / Peaks::kStep * 2 + 2));
    for (std::int64_t s = 0; s < total && !cancel; s += Peaks::kStep * 100) {
        r.read(s, Peaks::kStep * 100, b.data());
        for (int k = 0; k < 100; ++k) {
            float lo = 0, hi = 0;
            for (int i = 0; i < Peaks::kStep; ++i) {
                const float v =
                    (b[size_t(k * Peaks::kStep + i) * 2] + b[size_t(k * Peaks::kStep + i) * 2 + 1]) * .5f;
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            p->mm.push_back(std::int8_t(std::max(-127.f, lo * 127)));
            p->mm.push_back(std::int8_t(std::min(127.f, hi * 127)));
        }
    }
    return p;
}
namespace {
using Cx = std::complex<double>;
void fft(std::vector<Cx>& a, bool inv) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * std::numbers::pi / double(len) * (inv ? 1 : -1);
        std::vector<Cx> w(len / 2);
        for (size_t k = 0; k < len / 2; ++k) w[k] = std::polar(1.0, ang * double(k));
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k) {
                const Cx u = a[i + k], v = a[i + k + len / 2] * w[k];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    }
    if (inv)
        for (auto& x : a) x /= double(n);
}
// Envolvente log-energía sin componente lenta: insensible a la ganancia de cada micrófono.
std::vector<double> envelope(const std::string& path, std::int64_t from, std::int64_t n, int step) {
    AudioReader r(path, 48000);
    std::vector<double> e;
    std::vector<float> b(size_t(48000) * 2);
    for (std::int64_t s = from; s < from + n; s += 48000) {
        r.read(s, 48000, b.data());
        for (int i = 0; i + step <= 48000; i += step) {
            double q = 0;
            for (int k = 0; k < step * 2; ++k)
                q += double(b[size_t(i) * 2 + size_t(k)]) * b[size_t(i) * 2 + size_t(k)];
            e.push_back(std::log(1e-7 + q / step));
        }
    }
    std::vector<double> out(e.size());
    double slow = e.empty() ? 0 : e[0];
    for (size_t i = 0; i < e.size(); ++i) {
        slow += (e[i] - slow) * 0.02;
        out[i] = e[i] - slow;
    }
    return out;
}
// Devuelve lag (en pasos) tal que a[i+lag] ~ b[i].
std::pair<long, double> correlate(const std::vector<double>& a, const std::vector<double>& b) {
    size_t n = 1;
    while (n < a.size() + b.size()) n <<= 1;
    std::vector<Cx> A(n), B(n);
    double ea = 0, eb = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        A[i] = a[i];
        ea += a[i] * a[i];
    }
    for (size_t i = 0; i < b.size(); ++i) {
        B[i] = b[i];
        eb += b[i] * b[i];
    }
    fft(A, false);
    fft(B, false);
    for (size_t i = 0; i < n; ++i) A[i] *= std::conj(B[i]);
    fft(A, true);
    size_t best = 0;
    for (size_t i = 0; i < n; ++i)
        if (A[i].real() > A[best].real()) best = i;
    const long lag = best > n / 2 ? long(best) - long(n) : long(best);
    return {lag, A[best].real() / (std::sqrt(ea * eb) + 1e-12)};
}
}  // namespace
SyncResult findSyncOffset(const std::string& a, Tick da, const std::string& b, Tick db) {
    const std::int64_t na = tickToSample(da, 48000), nb = tickToSample(db, 48000);
    auto [lag, conf] = correlate(envelope(a, 0, na, 480), envelope(b, 0, nb, 480));
    const std::int64_t coarse = std::int64_t(lag) * 480;
    // Refinado: 10 s de zona común a 1 ms.
    const std::int64_t s0 = std::max<std::int64_t>(0, coarse), overlap = std::min(na, coarse + nb) - s0,
                       len = std::min<std::int64_t>(overlap, 480000);
    std::int64_t fine = 0;
    if (len > 48000) {
        const std::int64_t mid = s0 + (overlap - len) / 2;
        auto [l2, c2] = correlate(envelope(a, mid, len, 48), envelope(b, mid - coarse, len, 48));
        if (std::abs(l2) <= 20 && c2 > .2) fine = l2 * 48;
    }
    return {sampleToTick(coarse + fine, 48000), conf};
}

static std::filesystem::path u8p(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
Beats findBeats(const std::string& path, Tick dur, const std::atomic<bool>& cancel) {
    constexpr int kHop = 480, kWin = 1024, kHz = 100;  // 100 valores por segundo
    const std::int64_t total = tickToSample(dur, 48000);
    AudioReader r(path, 48000);
    std::vector<float> b(48000 * 2), mono(kWin, 0.f);
    std::vector<double> flux[2], prev(kWin / 2, 0.0);  // graves (bombo) y resto
    std::vector<Cx> f(kWin);
    std::vector<double> han(kWin);
    for (int i = 0; i < kWin; ++i) han[size_t(i)] = .5 - .5 * std::cos(2 * std::numbers::pi * i / kWin);
    for (std::int64_t s = 0; s < total && !cancel; s += 48000) {
        r.read(s, 48000, b.data());
        for (int h = 0; h < 48000 / kHop; ++h) {
            std::copy(mono.begin() + kHop, mono.end(), mono.begin());
            for (int i = 0; i < kHop; ++i)
                mono[size_t(kWin - kHop + i)] =
                    (b[size_t(h * kHop + i) * 2] + b[size_t(h * kHop + i) * 2 + 1]) * .5f;
            for (int i = 0; i < kWin; ++i) f[size_t(i)] = mono[size_t(i)] * han[size_t(i)];
            fft(f, false);
            double e[2] = {};
            for (size_t k = 1; k < kWin / 2; ++k) {  // energía que aparece, en escala logarítmica
                const double m = std::log1p(10 * std::abs(f[k]));
                e[k > 4] += std::max(0.0, m - prev[k]);
                prev[k] = m;
            }
            flux[0].push_back(e[0]);
            flux[1].push_back(e[1]);
        }
    }
    Beats out;
    const int n = int(flux[0].size());
    if (cancel || n < 3 * kHz) return out;
    // Cada banda se compara con su entorno y se normaliza: un platillo a contratiempo no tapa al bombo.
    std::vector<double> o(size_t(n), 0.0);
    bool any = false;
    for (int band = 0; band < 2; ++band) {
        const auto& x = flux[band];
        std::vector<double> sum(size_t(n) + 1, 0.0), d(size_t(n), 0.0);
        for (int i = 0; i < n; ++i) sum[size_t(i) + 1] = sum[size_t(i)] + x[size_t(i)];
        double energy = 0;
        for (int i = 0; i < n; ++i) {
            const int a = std::max(0, i - 40), z = std::min(n, i + 41);
            d[size_t(i)] = std::max(0.0, x[size_t(i)] - (sum[size_t(z)] - sum[size_t(a)]) / (z - a) * 1.1);
            energy += d[size_t(i)] * d[size_t(i)];
        }
        if (energy < 1e-6) continue;
        any = true;
        const double g = (band ? .5 : .87) / std::sqrt(energy / n);
        for (int i = 0; i < n; ++i) o[size_t(i)] += d[size_t(i)] * g;
    }
    if (!any) return out;
    // Tempo: autocorrelación con preferencia suave por 120 ppm; suma el doble periodo para no caer en la mitad.
    auto ac = [&](double lag) {
        const int l = int(lag);
        const double u = lag - l;
        double s = 0;
        for (int i = l + 1; i < n; ++i)
            s += o[size_t(i)] * (o[size_t(i - l)] * (1 - u) + o[size_t(i - l - 1)] * u);
        return s / n;
    };
    double best = 0, period = 50;
    for (double bpm = 60; bpm <= 190; bpm += .5) {
        const double lag = 60.0 * kHz / bpm, pref = std::log2(bpm / 120) / .9,
                     v = (ac(lag) + .5 * ac(lag * 2)) * std::exp(-.5 * pref * pref);
        if (v > best) {
            best = v;
            period = lag;
        }
    }
    out.confidence = std::clamp(ac(period), 0.0, 1.0);
    // Golpes: camino que maximiza los ataques manteniendo el periodo (programación dinámica).
    std::vector<double> score(o);
    std::vector<int> from(size_t(n), -1);
    for (int i = 0; i < n; ++i) {
        double top = 0;
        for (int l = int(period * .5); l <= int(period * 2) && l <= i; ++l) {
            const double d = std::log(l / period), v = score[size_t(i - l)] - 40 * d * d;
            if (v > top) {
                top = v;
                from[size_t(i)] = i - l;
            }
        }
        score[size_t(i)] += top;
    }
    int at = n - 1;
    for (int i = std::max(0, n - int(period * 1.5)); i < n; ++i)
        if (score[size_t(i)] > score[size_t(at)]) at = i;
    std::vector<int> idx;
    for (; at >= 0; at = from[size_t(at)]) idx.push_back(at);
    std::reverse(idx.begin(), idx.end());
    // La ventana reacciona un poco antes de su final: el ataque está hacia el centro del último salto.
    for (int i : idx) out.at.push_back(std::max<Tick>(0, sampleToTick(std::int64_t(i) * kHop, 48000)));
    if (idx.size() > 1) out.bpm = 60.0 * kHz * double(idx.size() - 1) / (idx.back() - idx.front());
    return out;
}
void writeWav(const std::string& path, const float* s, size_t frames, int ch, int rate) {
    std::ofstream f(u8p(path), std::ios::binary);
    auto u32 = [&](std::uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](std::uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const auto bytes = std::uint32_t(frames * size_t(ch) * 2);
    f << "RIFF";
    u32(36 + bytes);
    f << "WAVEfmt ";
    u32(16);
    u16(1);
    u16(std::uint16_t(ch));
    u32(std::uint32_t(rate));
    u32(std::uint32_t(rate * ch * 2));
    u16(std::uint16_t(ch * 2));
    u16(16);
    f << "data";
    u32(bytes);
    std::vector<std::int16_t> q(frames * size_t(ch));
    for (size_t i = 0; i < q.size(); ++i)
        q[i] = std::int16_t(std::lround(std::clamp(s[i], -1.f, 1.f) * 32767));
    f.write(reinterpret_cast<const char*>(q.data()), std::streamsize(q.size() * 2));
    f.close();
    if (!f) throw std::runtime_error("no se pudo escribir " + path);
}
std::string proxyPathFor(const MediaItem& m, const std::string& dir) {
    std::error_code ec;
    const auto p = u8p(m.path);
    const auto size = std::filesystem::file_size(p, ec);
    const auto mt = std::filesystem::last_write_time(p, ec).time_since_epoch().count();
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : m.path + "|" + std::to_string(size) + "|" + std::to_string(mt))
        h = (h ^ c) * 1099511628211ull;
    char b[40];
    std::snprintf(b, sizeof b, "/px_%016llx.mov", static_cast<unsigned long long>(h));
    return dir + b;
}
std::string makeProxy(const MediaItem& m, const std::string& dir, const std::atomic<bool>& cancel,
                      const std::function<void(double)>& progress) {
    std::filesystem::create_directories(u8p(dir));
    const std::string out = proxyPathFor(m, dir);
    if (std::filesystem::exists(u8p(out))) return out;
    int div = 2;
    while (m.width / div > 2048) div *= 2;
    EncodeSpec s;
    s.path = out;
    s.container = "mov";
    s.video = VCodec::ProxyDNxHR;
    s.fps = m.fps;
    s.audio = false;
    s.width = std::max(256, m.width / div) & ~1;
    s.height = std::max(120, m.height / div) & ~1;
    VideoReader r(m.path);
    Encoder e(s);
    const Tick d = frameDuration(m.fps);
    std::int64_t last = -1;
    Tick pts;
    while (auto img = r.nextImage(pts, s.width, s.height)) {
        if (cancel) return {};
        const std::int64_t idx = last < 0 ? 0 : floorDiv(pts + d / 2, d);
        if (idx <= last) continue;
        e.video(*img, idx);
        last = idx;
        if (progress) progress(std::min(1.0, double(pts) / double(std::max<Tick>(1, m.duration))));
    }
    e.finish();
    return out;
}
}  // namespace fg
