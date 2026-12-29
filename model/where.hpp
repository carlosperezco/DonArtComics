// Dónde está la carpeta «library» que acompaña al programa.
#pragma once
#include "artcore/io.hpp"
namespace comic {
// Junto al ejecutable, un nivel por encima (al compilar), instalada o en la carpeta actual.
art::fs::path findLibrary();
}
