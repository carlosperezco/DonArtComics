// Copia de rescate: si el programa se cierra de golpe, el trabajo sin guardar se puede recuperar.
// Nunca toca el archivo del usuario: vive en una carpeta aparte y se borra al guardar o al cerrar bien.
#pragma once
#include "comic.hpp"
#include <ctime>
namespace comic {
struct Rescue {
    art::fs::path copy, original;       // la copia y el archivo del que salió (vacío si nunca se guardó)
    std::string title;
    std::time_t time = 0;
};
// Nombre propio de esta ejecución: número de proceso y hora de arranque.
std::string rescueId();
void writeRescue(const art::fs::path& dir, const std::string& id, const Comic& c, const art::fs::path& original);
void dropRescue(const art::fs::path& dir, const std::string& id);
void dropRescue(const Rescue& r);
// Las que dejaron programas que ya no están en marcha, de la más reciente a la más antigua.
std::vector<Rescue> findRescues(const art::fs::path& dir, const std::string& own);
}
