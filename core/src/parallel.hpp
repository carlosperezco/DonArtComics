// Reparto de tareas entre los núcleos. Uso interno del núcleo.
#pragma once
#include <cstddef>
#include <functional>
namespace art {
// Llama a f(0) ... f(n - 1) en cualquier orden y espera a que terminen. Se puede anidar: quien llama
// también trabaja, así que nunca se queda esperando un hilo libre. threads: 1 lo hace todo aquí; 0, todos.
// Si alguna falla, relanza la primera excepción.
void parallel(size_t n, const std::function<void(size_t)>& f, int threads = 0);
}  // namespace art
