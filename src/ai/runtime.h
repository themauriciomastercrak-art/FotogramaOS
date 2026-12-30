// Carga en tiempo de ejecución de las bibliotecas de la carpeta «motor» (voz y visión, todo local). Sin ellas la
// aplicación arranca igual y solo se desactivan estas funciones.
#pragma once
#include <string>
namespace fg::ai {
void setMotorDir(const std::string& utf8);
const std::string& motorDir();
void* symbol(bool onnx, const char* name);  // onnx: onnxruntime; si no, sherpa-onnx. Lanza si falta
bool available();
}  // namespace fg::ai
