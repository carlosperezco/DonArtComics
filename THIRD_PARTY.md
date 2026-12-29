# Componentes de terceros / Third-party components

## Incluidos en el repositorio / Included in this repository

| Componente | Licencia | Texto |
|---|---|---|
| Fuente Comic Neue | SIL Open Font License 1.1 | `library/fonts/comic-neue/OFL.txt` |
| Fuente Bangers | SIL Open Font License 1.1 | `library/fonts/bangers/OFL.txt` |

## Bibliotecas que usa el programa / Libraries used by the program

| Biblioteca | Licencia |
|---|---|
| GTK 4, GLib, Pango, GdkPixbuf | LGPL 2.1 (o LGPL 2) o posterior / or later |
| Cairo | LGPL 2.1 o MPL 1.1 |
| FreeType | FreeType License o GPL 2 |
| libpng | PNG Reference Library License 2 |
| libjpeg-turbo | IJG y BSD de 3 cláusulas |
| zlib | zlib |

El instalador de Windows incluye esas bibliotecas, y otras de las que dependen, como archivos DLL sin modificar de MSYS2
([código fuente](https://packages.msys2.org)). Sus licencias y versiones están en `share/licenses`, dentro de la carpeta del
programa. Se pueden sustituir por otras versiones compatibles.
