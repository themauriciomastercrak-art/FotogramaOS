#pragma once
#include "core/model.h"
#include <memory>
#include <string>
#include <vector>
namespace fg {
struct Lut3D {
    int n = 0;
    std::vector<float> rgb;
    float lo[3]{0, 0, 0}, hi[3]{1, 1, 1};
    void apply(float* c) const;                                              // interpolación tetraédrica
    static std::shared_ptr<const Lut3D> parse(const std::string& cubeText);  // lanza si no es válido
    static std::shared_ptr<const Lut3D> load(const std::string& utf8Path);   // con caché; lanza
};
// Compila un Grade a tablas 1D por canal + matriz de saturación + LUT 3D. Entrada y salida: Rec.709 con
// gamma, 0..1.
class GradeKernel {
public:
    explicit GradeKernel(const Grade&);
    void apply(float* rgb) const;
    const Grade& grade() const { return g_; }
    const std::string& error() const { return err_; }

private:
    Grade g_;
    std::vector<float> t_[3];
    std::shared_ptr<const Lut3D> lut_;
    std::string err_;
    float sat_, mix_;
};
}  // namespace fg
