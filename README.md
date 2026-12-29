<p align="center"><img src="library/icons/hicolor/256x256/apps/donart-comics-maker.png" width="140" alt="Tortuga con un cómic en el caparazón"></p>

# DonArt Comics Maker

*[English](README.en.md) · [Página del programa](https://donatellatech.com/DonArtComics)*

**Para que cualquiera pueda contar una historia.** DonArt es un programa libre de escritorio para hacer cómics sin saber
dibujar: colocas personajes, casas y paisajes en una escena, eliges la cámara y el estilo, y añades globos y títulos.

![Cuatro páginas de los cómics de ejemplo](docs/img/ejemplos.jpg)

> **Versión 0.9, beta.** Para Windows y Linux. En español, inglés e italiano. Guarda copias de tu trabajo y
> cuéntanos lo que falle en [Issues](../../issues).

## Qué puedes hacer

- **Páginas y paneles** de cualquier forma, con globos, cartelas, títulos y onomatopeyas.
- **Personajes** con cuerpo, cara, pelo, ropa y expresión a medida, y poses que se cambian arrastrando.
- **Escenarios**: casas y edificios configurables, habitaciones con muebles, vehículos, animales, árboles, lluvia, nieve y noche.
- **Terreno** dibujado desde arriba: césped, calles, ríos y mar.
- **Estilos de dibujo**: línea clara, manga, noir, boceto, tinta y color, bolígrafo, infantil, realista…
- **Dibujo a mano** encima de cada panel, con ratón o tableta.
- **Exportar** a PDF (imagen o vectorial) y CBZ.

![La ventana de una escena](docs/img/escena.jpg)

## Instalar

**Windows 10 y 11 (64 bits):** descarga el instalador en [Releases](../../releases). No pide permisos de administrador. Como
aún no está firmado, Windows puede mostrar un aviso: «Más información» y «Ejecutar de todas formas».

**Linux:** de momento, compilando (GTK 4.10 o posterior):

    sudo apt install g++ cmake pkg-config zlib1g-dev libfreetype-dev libpng-dev libjpeg-dev libgtk-4-dev
    cmake -B build && cmake --build build --parallel
    sudo cmake --install build

**Compilar en Windows:** en la terminal UCRT64 de MSYS2, `bash scripts/build.sh --rapido`. El instalador se crea con
`bash scripts/instalador-windows.sh`.

El programa se abre en el idioma del sistema; se cambia en *Ayuda > Idioma*. El [manual](docs/manual.md) explica cada parte, y [para desarrolladores](docs/desarrollo.md), el código y los formatos.

## ¿Usa inteligencia artificial?

**El programa se desarrolló con ayuda de IA. Para crear tus cómics, no la usa.** DonArt no contiene ningún modelo de IA, no
genera imágenes a partir de frases y no envía nada a internet. El dibujo se calcula con geometría a partir de lo que tú
colocas: la misma escena da siempre la misma imagen. La historia, los textos, las poses, la cámara y la composición son
decisiones tuyas.

La ayuda de IA incluye el código, los elementos de la biblioteca y los cómics de ejemplo, siempre con la dirección del
autor. Si en tu cómic añades textos o imágenes hechos con IA en otro programa, tenlo en cuenta al publicarlo.

## Tus cómics son tuyos

Puedes publicar y vender lo que hagas con DonArt, incluidos los personajes y objetos de la biblioteca, sin pagar ni pedir
permiso. Mencionar el programa se agradece, pero no es obligatorio. Las fuentes incluidas tienen su propia licencia, que
también permite usarlas en obras comerciales.

## Por qué se llama DonArt

Por Donatella, la tortuga que dio origen al proyecto y a [donatellatech.com](https://donatellatech.com).

## Apoyar y escribir

DonArt es gratis. Si te sirve y quieres apoyarlo, puedes [invitarme a un café](https://buymeacoffee.com/carlosnperezm).
Para fallos e ideas, usa [Issues](../../issues); para lo demás, contacto@donatellatech.com.

## Licencia

[MIT](LICENSE). © 2026 Carlos N. Perez Montenegro (Donatellatech). Las fuentes y bibliotecas de terceros están en
[THIRD_PARTY.md](THIRD_PARTY.md).
