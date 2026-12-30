#include "ai/matte.h"
#include "ai/runtime.h"
#include "media/analysis.h"
#include "media/encoder.h"
#include "media/reader.h"
#ifdef __MINGW32__  // anotaciones SAL que el sal.h de MinGW no trae
#include <sal.h>
#ifndef _Frees_ptr_opt_
#define _Frees_ptr_opt_
#endif
#ifndef _stdcall
#define _stdcall __stdcall
#endif
#endif
#include "onnxruntime_c_api.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>
namespace fg::ai {
namespace {
std::filesystem::path u8p(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
class Model {
public:
    explicit Model(const std::string& path) {
        using Base = const OrtApiBase*(ORT_API_CALL*)();
        api_ = reinterpret_cast<Base>(symbol(true, "OrtGetApiBase"))()->GetApi(ORT_API_VERSION);
        if (!api_) throw std::runtime_error("La carpeta «motor» no es de esta versión");
        std::ifstream f(u8p(path), std::ios::binary);
        bytes_.assign(std::istreambuf_iterator<char>(f), {});
        if (bytes_.empty()) throw std::runtime_error("Falta el modelo para quitar el fondo (motor/rvm.onnx)");
        ok(api_->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "fotograma", &env_));
        OrtSessionOptions* so = nullptr;
        ok(api_->CreateSessionOptions(&so));
        api_->ReleaseStatus(
            api_->SetIntraOpNumThreads(so, std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 8)));
        OrtStatus* st = api_->CreateSessionFromArray(env_, bytes_.data(), bytes_.size(), so, &s_);
        api_->ReleaseSessionOptions(so);
        ok(st);
        ok(api_->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mem_));
        for (auto& r : rec_) r = tensor(&zero_, 1, {1, 1, 1, 1}, 4);
    }
    ~Model() {
        for (auto* r : rec_)
            if (r) api_->ReleaseValue(r);
        if (mem_) api_->ReleaseMemoryInfo(mem_);
        if (s_) api_->ReleaseSession(s_);
        if (env_) api_->ReleaseEnv(env_);
    }
    // rgb: planos R, G y B seguidos en 0..1. Devuelve la silueta w×h.
    std::vector<float> run(std::vector<float>& rgb, int w, int h, float ratio) {
        OrtValue* src = tensor(rgb.data(), rgb.size(), {1, 3, h, w}, 4);
        OrtValue* rt = tensor(&ratio, 1, {1, 0, 0, 0}, 1);
        const char* in[] = {"src", "r1i", "r2i", "r3i", "r4i", "downsample_ratio"};
        const char* on[] = {"pha", "r1o", "r2o", "r3o", "r4o"};
        const OrtValue* iv[] = {src, rec_[0], rec_[1], rec_[2], rec_[3], rt};
        OrtValue* ov[5] = {};
        OrtStatus* st = api_->Run(s_, nullptr, in, iv, 6, on, 5, ov);
        api_->ReleaseValue(src);
        api_->ReleaseValue(rt);
        ok(st);
        for (int i = 0; i < 4; ++i) {
            api_->ReleaseValue(rec_[size_t(i)]);
            rec_[size_t(i)] = ov[i + 1];
        }
        void* d = nullptr;
        OrtStatus* s2 = api_->GetTensorMutableData(ov[0], &d);
        std::vector<float> o;
        if (!s2) o.assign(static_cast<float*>(d), static_cast<float*>(d) + size_t(w) * size_t(h));
        api_->ReleaseValue(ov[0]);
        ok(s2);
        return o;
    }

private:
    void ok(OrtStatus* s) {
        if (!s) return;
        const std::string m = api_->GetErrorMessage(s);
        api_->ReleaseStatus(s);
        throw std::runtime_error("Quitar fondo: " + m);
    }
    OrtValue* tensor(float* d, size_t n, std::array<std::int64_t, 4> dim, size_t rank) {
        OrtValue* v = nullptr;
        ok(api_->CreateTensorWithDataAsOrtValue(mem_, d, n * sizeof(float), dim.data(), rank,
                                                ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &v));
        return v;
    }
    const OrtApi* api_ = nullptr;
    OrtEnv* env_ = nullptr;
    OrtSession* s_ = nullptr;
    OrtMemoryInfo* mem_ = nullptr;
    std::array<OrtValue*, 4> rec_{};
    float zero_ = 0;
    std::vector<char> bytes_;
};
}  // namespace

MatteResult makeMatte(const MediaItem& m, Tick from, Tick to, const std::string& dir,
                      const std::atomic<bool>& cancel, const std::function<void(double)>& progress) {
    const Tick d = frameDuration(m.fps);
    if (m.isImage) from = to = 0;
    from = std::max<Tick>(0, floorDiv(from, d) * d);
    to = std::max(from + d, to);
    std::filesystem::create_directories(u8p(dir));
    std::string out = proxyPathFor(m, dir);
    out.insert(out.size() - 4,
               "_m" + std::to_string(tickToFrame(from, m.fps)) + "_" + std::to_string(tickToFrame(to, m.fps)));
    MatteResult res{out, from, to};
    if (std::filesystem::exists(u8p(out))) return res;
    // Lado largo de 720 px para la imagen y unos 290 px para la red: buen borde de pelo a ritmo razonable.
    const double k = std::min(1., 720. / std::max(m.width, m.height));
    const int w = std::max(2, int(m.width * k) & ~1), h = std::max(2, int(m.height * k) & ~1);
    Model net(motorDir() + "/rvm.onnx");
    EncodeSpec s;
    s.path = out;
    s.container = "mov";
    s.video = VCodec::ProxyDNxHR;
    s.fps = m.fps;
    s.audio = false;
    s.width = std::max(256, w);
    s.height = std::max(120, h);
    VideoReader r(m.path);
    Encoder e(s);
    std::vector<float> rgb(size_t(w) * size_t(h) * 3);
    const std::int64_t frames = m.isImage ? 1 : std::max<std::int64_t>(1, (to - from + d - 1) / d);
    for (std::int64_t i = 0; i < frames; ++i) {
        if (cancel) return {};
        auto img = r.frameAt(from + i * d, w, h);
        if (!img) break;
        const size_t n = size_t(w) * size_t(h);
        for (int y = 0; y < h; ++y) {
            const auto* p = img->row(y);
            for (int x = 0; x < w; ++x, p += 4)
                for (size_t c = 0; c < 3; ++c)
                    rgb[c * n + size_t(y) * size_t(w) + size_t(x)] = float(p[c]) / 65535.f;
        }
        std::vector<float> a;
        for (int rep = i == 0 ? 3 : 1; rep > 0; --rep)  // la red se estabiliza con el primer fotograma repetido
            a = net.run(rgb, w, h, .4f);
        auto g = std::make_shared<Image>(s.width, s.height);
        for (int y = 0; y < s.height; ++y) {
            auto* q = g->row(y);
            for (int x = 0; x < s.width; ++x, q += 4) {
                const auto v = std::uint16_t(
                    std::clamp(a[size_t(y * h / s.height) * size_t(w) + size_t(x * w / s.width)], 0.f, 1.f) *
                        65535.f + .5f);
                q[0] = q[1] = q[2] = v;
                q[3] = 65535;
            }
        }
        e.video(*g, i);
        if (progress) progress(double(i + 1) / double(frames));
    }
    e.finish();
    return res;
}
}  // namespace fg::ai
