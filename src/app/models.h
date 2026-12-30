// Modelos de voz que se descargan una sola vez, con comprobación SHA-256.
#pragma once
#include <QString>
#include <vector>
class QWidget;
struct ModelInfo {
    const char *id, *name, *about, *url, *sha;
    long long size;  // bytes de la descarga
    bool voice;
};
namespace models {
const std::vector<ModelInfo>& catalog();
const ModelInfo* find(const QString& id);
QString path(const QString& id);
bool installed(const QString& id);
bool ensure(QWidget* parent, const QString& id);  // pregunta, descarga con progreso e instala
void remove(const QString& id);
}  // namespace models
QString assetDir();                             // recursos/ junto al programa
QString keepAsset(const QString& relative);     // copia un sticker o sonido a la carpeta del usuario y da la ruta
QString recordingsDir();
