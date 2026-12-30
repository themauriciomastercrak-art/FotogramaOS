// Plantillas: receta de cortes, transiciones, efectos y textos que se convierte en una secuencia normal,
// editable.
#pragma once
#include "core/edit.h"
#include <string>
#include <vector>
namespace fg {
struct TemplateSlot {
    double seconds;
    std::string transition, effect;
    double transitionSeconds = .3;
};
struct TemplateText {
    int slot, span;  // primer hueco y cuántos dura
    std::string text, anim;
    double y, size;                           // fracción del alto respecto al centro
    std::string color = "#ffffff";
    std::string boxColor = {};  // boxColor vacío: sin caja
    bool outline = false;
};
struct Template {
    std::string id, name, description, filter;
    double filterMix = .8;
    std::vector<TemplateSlot> takes;
    std::vector<TemplateText> texts;
};
const std::vector<Template>& templateCatalog();
// Crea una secuencia nueva con los medios en el orden dado. Los de video e imagen llenan los huecos (se
// repiten si faltan y se añaden huecos si sobran); los de solo audio van como música. result.ids =
// {secuencia}. Con `beats` (golpes de la música, desde su inicio) cada corte se mueve al golpe más cercano.
EditResult applyTemplate(const Project&, const Template&, const std::vector<Id>& media, int width,
                         int height, const std::vector<Tick>& beats = {});
// Ajusta la duración de los clips de la primera pista de video para que cada corte caiga en un golpe. `beats` va
// en tiempo de secuencia. applied = cortes ajustados.
EditResult cutToBeats(const Project&, Id seq, const std::vector<Tick>& beats);
}  // namespace fg
