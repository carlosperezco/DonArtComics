<p align="center"><img src="library/icons/hicolor/256x256/apps/donart-comics-maker.png" width="140" alt="Turtle with a comic on its shell"></p>

# DonArt Comics Maker

*[Español](README.md) · [Program page](https://donatellatech.com/DonArtComics)*

**So that anyone can tell a story.** DonArt is a free, open source desktop program for making comics without knowing how to
draw: place characters, houses and landscapes in a scene, choose the camera and the style, and add balloons and titles.

![Four pages from the example comics](docs/img/ejemplos.jpg)

> **Version 0.9, beta.** For Windows and Linux. In English, Spanish and Italian; the manual is in Spanish for now. Keep copies
> of your work, and report problems in [Issues](../../issues).

## What you can do

- **Pages and panels** of any shape, with balloons, captions, titles and sound effects.
- **Characters** with adjustable body, face, hair, clothes and expression, posed by dragging.
- **Settings**: configurable houses and buildings, furnished rooms, vehicles, animals, trees, rain, snow and night.
- **Terrain** drawn from above: grass, streets, rivers and sea.
- **Drawing styles**: clear line, manga, noir, sketch, ink and colour, ballpoint, children's, realistic…
- **Freehand drawing** over each panel, with a mouse or a tablet.
- **Export** to PDF (image or vector) and CBZ.

![The scene window](docs/img/escena.jpg)

## Install

**Windows 10 and 11 (64-bit):** download the installer from [Releases](../../releases). No administrator rights needed. It is
not signed yet, so Windows may show a warning: choose "More info", then "Run anyway".

**Linux:** build it for now (GTK 4.10 or later):

    sudo apt install g++ cmake pkg-config zlib1g-dev libfreetype-dev libpng-dev libjpeg-dev libgtk-4-dev
    cmake -B build && cmake --build build --parallel
    sudo cmake --install build

**Building on Windows:** in the MSYS2 UCRT64 terminal, `bash scripts/build.sh --rapido`. The installer is made with
`bash scripts/instalador-windows.sh`.

The program opens in the system language; change it in *Help > Language*.

## Does it use artificial intelligence?

**The program was developed with the help of AI. It does not use AI to make your comics.** DonArt contains no AI model, does
not generate pictures from prompts and sends nothing to the internet. The drawing is computed with geometry from what you
place: the same scene always gives the same picture. The story, the text, the poses, the camera and the composition are your
decisions.

The help of AI covers the code, the library elements and the example comics, always under the author's direction. If you add
text or images made with AI in another program, keep that in mind when you publish.

## Your comics are yours

You may publish and sell what you make with DonArt, including the characters and objects of the library, without paying or
asking. Credit is welcome but not required. The bundled fonts have their own licence, which also allows commercial works.

## Why DonArt

After Donatella, the turtle that inspired the project and [donatellatech.com](https://donatellatech.com).

## Support and contact

DonArt is free. If it is useful to you and you would like to support it, you can
[buy me a coffee](https://buymeacoffee.com/carlosnperezm). For bugs and ideas, use [Issues](../../issues); for anything else,
contacto@donatellatech.com.

## Licence

[MIT](LICENSE). © 2026 Carlos N. Perez Montenegro (Donatellatech). Third-party fonts and libraries are listed in
[THIRD_PARTY.md](THIRD_PARTY.md).
