// Catálogo de filtros, efectos y transiciones, y su implementación en CPU.
// Para añadir uno: una línea en la tabla correspondiente de looks.cpp (y su caso, si no es un filtro).
#pragma once
#include "engine/grade.h"
#include "media/image.h"
#include <cstdint>
#include <string>
#include <vector>
namespace fg {
struct LookDef {
    std::string id, name, category;
};
struct FilterDef : LookDef {
    Grade grade;
    float shadow[3]{0, 0, 0}, light[3]{0, 0, 0};  // virado de sombras y luces, después de la saturación
    float vignette = 0, grain = 0;
};
const std::vector<FilterDef>& filterCatalog();
const std::vector<LookDef>& effectCatalog();
const std::vector<LookDef>& transitionCatalog();  // la primera es la disolvencia
const FilterDef* findFilter(const std::string& id);

class FilterKernel {
public:
    FilterKernel(const FilterDef&, double mix);
    // u,v: posición 0..1 dentro del clip (viñeta); x,y,seed: ruido determinista (grano).
    void apply(float* rgb, float u, float v, std::uint32_t x, std::uint32_t y, std::uint32_t seed) const;
    const std::string& id() const { return d_.id; }
    double mix() const { return mix_; }

private:
    FilterDef d_;
    GradeKernel k_;
    double mix_;
};

struct Pose {
    double scale = 1, dx = 0, dy = 0, rotation = 0, opacity = 1;
};
Pose effectPose(const std::string& id, double mix, double sec, double dur);     // efectos de movimiento
ImagePtr stylize(ImagePtr, const std::string& effect, double mix, double sec);  // efectos de imagen
Pose titlePose(const std::string& anim, double sec, double dur);
int typewriterLetters(const std::string& utf8, double sec);

// a y b: capas premultiplicadas del mismo tamaño; p de 0 (solo a) a 1 (solo b).
ImagePtr mixTransition(const ImagePtr& a, const ImagePtr& b, const std::string& id, double p,
                       std::uint32_t seed);
ImagePtr blurred(const ImagePtr&, double radius);
// Croma y/o silueta (mismo tamaño que la imagen, en grises; puede faltar) -> imagen con transparencia.
ImagePtr isolate(const ImagePtr&, const ImagePtr& matte, Cutout, const ChromaKey&);
}  // namespace fg
