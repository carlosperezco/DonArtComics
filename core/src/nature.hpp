// Árboles, montañas, rocas y habitaciones descritos como los edificios. Uso interno.
#pragma once
#include "artcore/building.hpp"
namespace art {
const std::vector<BuildingParam>& natureParams(const std::string& kind);
const std::vector<BuildingPart>& natureParts(const std::string& kind);
const std::vector<BuildingParam>& roomParams();
const std::vector<BuildingPart>& roomParts();
std::vector<Node> natureNodes(const Building& b);
}  // namespace art
