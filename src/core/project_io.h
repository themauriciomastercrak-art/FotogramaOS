#pragma once
#include "core/model.h"
#include <string>
namespace fg {
// JSON versionado (.fgproj). Escritura atómica: temporal + rename. Lanza std::runtime_error.
std::string serialize(const Project&);
ProjectPtr deserialize(const std::string& json);
void saveProject(const Project&, const std::string& utf8Path);
ProjectPtr loadProject(const std::string& utf8Path);
}  // namespace fg
