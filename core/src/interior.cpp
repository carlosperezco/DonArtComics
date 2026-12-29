// Habitaciones: qué se puede ajustar. Las piezas las hace building.cpp, con las mismas puertas y ventanas.
#include "nature.hpp"
namespace art {
const std::vector<BuildingParam>& roomParams() {
    static const std::vector<BuildingParam> t = {
        {"ancho", "Ancho (m)", "Medidas", 1, 40, 5, 0.1, 1, {}}, {"fondo", "Fondo (m)", "Medidas", 1, 40, 4, 0.1, 1, {}}, {"alto", "Alto (m)", "Medidas", 1.8, 15, 2.7, 0.05, 2, {}},
        {"paredes", "Paredes", "Medidas", 0, 2, 0, 1, 0, {"Las cuatro", "Sin la de delante", "Fondo e izquierda"}},
        {"techo", "Techo", "Medidas", 0, 1, 1, 1, 0, {"No", "Sí"}},
        {"luz", "Luz del sol", "Luz", 0, 1, 0, 1, 0, {"Entra por todas partes (estudio)", "Solo por puertas y ventanas"}},
        {"ventanas_fondo", "En la pared del fondo", "Ventanas", 0, 12, 1, 1, 0, {}}, {"ventanas_izquierda", "En la izquierda", "Ventanas", 0, 12, 0, 1, 0, {}}, {"ventanas_derecha", "En la derecha", "Ventanas", 0, 12, 0, 1, 0, {}}, {"ventanas_frente", "En la de delante", "Ventanas", 0, 12, 0, 1, 0, {}},
        {"ventana", "Forma", "Ventanas", 0, 2, 0, 1, 0, {"Recta", "En arco", "Redonda"}},
        {"ventana_ancho", "Ancho (m)", "Ventanas", 0.25, 8, 1.4, 0.05, 2, {}}, {"ventana_alto", "Alto (m)", "Ventanas", 0.25, 8, 1.25, 0.05, 2, {}}, {"ventana_altura", "Altura desde el suelo (m)", "Ventanas", 0.05, 8, 0.95, 0.05, 2, {}},
        {"cruceta", "Divisiones", "Ventanas", 0, 2, 1, 1, 0, {"Ninguna", "Cruz", "Cuadrícula"}}, {"alfeizar", "Repisa", "Ventanas", 0, 1, 1, 1, 0, {"No", "Sí"}},
        {"cortinas", "Cortinas", "Ventanas", 0, 3, 0, 1, 0, {"Ninguna", "Abiertas", "Cerradas", "Persiana"}}, {"ventanas_abiertas", "Abrir todas", "Ventanas", 0, 1, 0, 0.05, 2, {}},
        {"puertas_fondo", "En la pared del fondo", "Puertas", 0, 4, 0, 1, 0, {}}, {"puertas_izquierda", "En la izquierda", "Puertas", 0, 4, 1, 1, 0, {}}, {"puertas_derecha", "En la derecha", "Puertas", 0, 4, 0, 1, 0, {}}, {"puertas_frente", "En la de delante", "Puertas", 0, 4, 0, 1, 0, {}},
        {"puerta_sitio", "Sitio", "Puertas", 0, 2, 0, 1, 0, {"En medio", "Hacia la izquierda", "Hacia la derecha"}},
        {"puerta", "Tipo", "Puertas", 0, 3, 0, 1, 0, {"De una hoja", "De dos hojas", "De cristal", "Hueco sin puerta"}}, {"puerta_arco", "En arco", "Puertas", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"cuarterones", "Con cuarterones", "Puertas", 0, 1, 1, 1, 0, {"No", "Sí"}},
        {"puerta_ancho", "Ancho (m)", "Puertas", 0.5, 5, 0.9, 0.05, 2, {}}, {"puerta_alto", "Alto (m)", "Puertas", 1, 8, 2.05, 0.05, 2, {}}, {"puertas_abiertas", "Abrir todas", "Puertas", 0, 1, 0, 0.05, 2, {}},
        {"rodapie", "Rodapié", "Acabados", 0, 1, 1, 1, 0, {"No", "Sí"}}, {"friso", "Alto del friso (m)", "Acabados", 0, 4, 0, 0.05, 2, {}}, {"moldura", "Moldura del techo", "Acabados", 0, 1, 0, 1, 0, {"No", "Sí"}}, {"vigas", "Vigas en el techo", "Acabados", 0, 16, 0, 1, 0, {}}};
    return t;
}
const std::vector<BuildingPart>& roomParts() {
    static const std::vector<BuildingPart> t = {
        {"suelo", "Suelo", {176, 128, 82}, "parquet"}, {"pared", "Paredes", {238, 228, 206}, ""}, {"pared_fondo", "Pared del fondo", {238, 228, 206}, ""}, {"techo", "Techo", {248, 246, 240}, ""},
        {"friso", "Friso", {250, 248, 242}, ""}, {"marco", "Marcos, rodapié y molduras", {250, 247, 240}, ""}, {"puerta", "Puertas", {150, 98, 58}, "madera"}, {"cortina", "Cortinas", {196, 92, 72}, ""},
        {"vigas", "Vigas", {98, 66, 42}, "madera"}, {"hierro", "Tiradores y barras", {92, 84, 72}, ""}};
    return t;
}
}  // namespace art
