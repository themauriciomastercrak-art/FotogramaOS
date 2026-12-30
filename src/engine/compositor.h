// Compositor de referencia en CPU (RGBA16, multihilo). La versión GPU debe dar el mismo resultado que este.
#pragma once
#include "engine/grade.h"
#include "engine/looks.h"
#include "media/frame_cache.h"
#include "media/reader.h"
#include <functional>
#include <map>
#include <mutex>
#include <set>

namespace fg {
using TitleRasterizer = std::function<ImagePtr(const TitleSpec&, int w, int h)>;

// Lectores reutilizables por archivo. Adquirir da uso exclusivo; elige el que menos tenga que decodificar.
class ReaderPool {
public:
    explicit ReaderPool(HwDecode hw, size_t maxIdle = 12) : hw_(hw), maxIdle_(maxIdle) {}
    ImagePtr frame(const std::string& path, Tick t, int w, int h);  // lanza si el archivo no abre
    std::string decoderFor(const std::string& path) const;

private:
    struct Entry {
        std::string path;
        std::unique_ptr<VideoReader> r;
        Tick pos = 0;
        std::uint64_t used = 0;
    };
    HwDecode hw_;
    size_t maxIdle_;
    mutable std::mutex m_;
    std::vector<Entry> idle_;
    std::map<std::string, std::string> names_;
    std::uint64_t tick_ = 0;
};

struct RenderOptions {
    int width = 960, height = 540;
    bool proxies = true, fill = false;
};  // fill: recorta en vez de bandas negras
class Compositor {
public:
    Compositor(std::shared_ptr<FrameCache> cache, std::shared_ptr<ReaderPool> pool, TitleRasterizer titles)
        : cache_(std::move(cache)), pool_(std::move(pool)), titles_(std::move(titles)) {}
    std::shared_ptr<Image> render(const Project&, Id seq, Tick t, const RenderOptions&);
    void prefetch(const Project&, Id seq, Tick t,
                  const RenderOptions&);    // decodifica las fuentes de t en la caché (otro hilo)
    std::vector<std::string> takeErrors();  // medios ausentes o ilegibles (una vez cada uno)
private:
    struct Placed {
        ImagePtr img;
        double cx, cy, w, h;
        double rot = 0, op = 1;
        const FilterKernel* filter = nullptr;
        std::uint32_t seed = 0;
    };  // rectángulo destino antes de rotar
    Placed layer(const Project&, const Clip&, Tick local, const RenderOptions&,
                 int depth);  // fuente + filtro, efecto y animación
    Placed source(const Project&, const Clip&, Tick local, const RenderOptions&, int depth,
                  bool compose = true);  // compose: aplica croma y recorte de fondo
    void draw(Image& dst, const Placed&, const Clip&, double opacity);
    std::shared_ptr<Image> renderDepth(const Project&, Id seq, Tick t, const RenderOptions&, int depth);
    void report(const std::string&);
    std::shared_ptr<const GradeKernel> kernel(const Grade&);
    const FilterKernel* filterKernel(const std::string& id, double mix);
    std::vector<std::unique_ptr<FilterKernel>> filters_;
    std::shared_ptr<FrameCache> cache_;
    std::shared_ptr<ReaderPool> pool_;
    TitleRasterizer titles_;
    std::vector<std::shared_ptr<const GradeKernel>> kernels_;
    std::vector<std::pair<std::pair<TitleSpec, std::pair<int, int>>, ImagePtr>> titleCache_;
    std::mutex em_;
    std::set<std::string> seen_;
    std::vector<std::string> errors_;
};
}  // namespace fg
