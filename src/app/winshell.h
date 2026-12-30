#pragma once
#include <QString>
#include <atomic>
#include <functional>
class QWidget;
// Integración con el escritorio de Windows. En otros sistemas no hace nada.
namespace winshell {
void setAppId();  // identidad propia en la barra de tareas; antes de crear ventanas
void playSound(const QString& wav);  // escuchar un sonido de la biblioteca, sin tocar el proyecto
void darkTitleBar(QWidget*);
// Descarga por HTTPS (en otro hilo). Devuelve el error, o vacío.
QString download(const QString& url, const QString& file, const std::atomic<bool>& cancel,
                 const std::function<void(qint64)>& progress);
void taskbarProgress(QWidget*, double f);  // 0..1; negativo lo quita
}  // namespace winshell
