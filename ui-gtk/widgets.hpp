// Ayudas para la interfaz: señales con funciones de C++, imágenes y carpetas.
#pragma once
#include <gtk/gtk.h>
#include <functional>
#include "app.hpp"
#include "artcore/io.hpp"
template <class F> struct Call { F f; };
// Conecta una señal con una función de C++ que se libera junto al objeto.
inline void onChange(gpointer obj, const char* signal, std::function<void()> f) {
    using C = Call<std::function<void()>>;
    g_signal_connect_data(obj, signal, G_CALLBACK(+[](gpointer, gpointer p) { static_cast<C*>(p)->f(); }), new C{std::move(f)},
                          [](gpointer p, GClosure*) { delete static_cast<C*>(p); }, GConnectFlags(0));
}
inline void onNotify(gpointer obj, const char* signal, std::function<void()> f) {
    using C = Call<std::function<void()>>;
    g_signal_connect_data(obj, signal, G_CALLBACK(+[](gpointer, GParamSpec*, gpointer p) { static_cast<C*>(p)->f(); }), new C{std::move(f)},
                          [](gpointer p, GClosure*) { delete static_cast<C*>(p); }, GConnectFlags(0));
}
inline void clearBox(GtkWidget* box) { while (GtkWidget* c = gtk_widget_get_first_child(box)) gtk_box_remove(GTK_BOX(box), c); }
inline cairo_surface_t* toSurface(const art::Image& im) {
    cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, im.width, im.height);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) return s;
    unsigned char* d = cairo_image_surface_get_data(s);
    const int stride = cairo_image_surface_get_stride(s);
    for (int y = 0; y < im.height; ++y) {
        auto* row = reinterpret_cast<uint32_t*>(d + y * stride);
        const uint8_t* p = &im.rgb[size_t(y) * size_t(im.width) * 3];
        for (int x = 0; x < im.width; ++x, p += 3) row[x] = 0xFF000000u | uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2];
    }
    cairo_surface_mark_dirty(s);
    return s;
}
