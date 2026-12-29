# Para desarrolladores

Cómo está organizado el código, los formatos de la biblioteca y cómo añadir elementos, estilos o métodos.

## Organización

| Carpeta | Contenido |
|---|---|
| `core/` | Núcleo sin interfaz; se compila solo y lo reutilizará la aplicación de animación |
| `model/` | Páginas, paneles, dibujo a mano, composición, exportación y deshacer; sin interfaz |
| `ui-gtk/` | Ventana; no contiene cálculo |
| `cli/` | Programa de consola |
| `library/` | Personajes, objetos, estilos y fuentes: solo datos |
| `examples/` | Cómics completos: `duelo.json`, `playa.json`, `pelota.json` y `lluvia.json`; `jardin.json`: escena de prueba |

Dibujo en 2D: los estilos «Tinta y color plano» y «Bolígrafo con tramas» (`library/styles`, clave `"drawing"`:
`"tinta"` o `"boligrafo"`) usan la escena como maqueta y dibujan encima con un pincel (`core/src/drawn.inl`,
`core/src/brush.*`): contornos de grosor variable, sombras en manchas limpias, cara, pelo por mechones y pliegues
según la pose. En un peinado, `"flow"` dice hacia dónde cae: `frente`, `raya`, `medio`, `atras`, `dos`, `arriba`,
`puntas`, `cresta`, `revuelto`, `rizo`, `barba`, `rape`, o `malla` para dibujarlo tal cual. En los recogidos, `"tie"` es
el punto de la cabeza donde se atan y `"tail"`, lo que cuelga: `suelta`, `mono` o `trenza`. A los cómics guardados antes
de la 4.13 se les completa al abrirlos, por el nombre del peinado. El icono sale de `library/icons` y, en Windows, de `ui-gtk/donart-comics-maker.ico`.

En esos dos estilos el fondo se dibuja más suelto que los personajes (`sketch`, `sparse` y `hazed`, en `drawn.inl`): casas y suelos
con trazos que se pasan de las esquinas y se interrumpen, ladrillos y tejas solo a manchas y, cuanto más lejos del personaje más
cercano, menos detalle y color más claro. Se regula por escena en *Dibujo del fondo > Soltura* (`"loose"`, 0 a 1; 0.6 si no se
dice); en 0, el fondo se dibuja como lo cercano.

Fluidez: copiar una escena no copia sus elementos hasta que una de las dos cambia (`Scene::own`); un `Node*`
guardado antes de copiarla ya no sirve para escribir. `core/src/plan.cpp` calcula los planos y
`core/src/parallel.hpp` reparte el trabajo entre los núcleos sin que cambie el resultado.

## Convenios

- Metros, sistema dextrógiro, Z hacia arriba. Los personajes miran hacia -Y.
- `T_mundo = T_padre * T_local`. Las poses no llevan escala: las medidas son
  parámetros (`dims`), así no deforman a los hijos.
- Ángulos en grados solo en los JSON (`euler`, con R = Rz·Ry·Rx).

## Idiomas

Los textos se escriben en español dentro de `tr("…")` (nombres de piezas, `trName`); ese texto es la clave de
`library/i18n/en.json` e `it.json`. Lo que se guarda en los archivos queda siempre en español. Al añadir un texto o un
elemento, añade su traducción en los dos: las pruebas comprueban que tienen las mismas claves, los mismos `%d` y todos los
nombres de la biblioteca. Para otro idioma: su `.json` y una línea en `languages()`, en `core/src/i18n.cpp`. No traduzcas dos
veces el mismo texto. Los mensajes de error también llevan `tr`.

## Añadir un elemento

Copia un `.json` de `library/objects` o `library/characters`; no hay que
recompilar. Cada nodo tiene `id`, `parent` (opcional, ya definido antes), `name`,
`pos`, `euler`, `shape`, `dims` (metros) y `color`. `group`, al principio, es el apartado del menú Insertar (`"Interiores / Sala"` lo mete dentro de otro);
`"air": true` lo coloca en el aire (chispas, estelas).

| `shape` | `dims` |
|---|---|
| `box`, `prism` | x, y, z (`prism` es un tejado con la cumbrera en X) |
| `sphere` | radios x, y, z |
| `cylinder` | radio base, radio punta, alto (punta 0 = cono) |
| `capsule` | radio inicial, radio final, largo |
| `plane` | x, y, 0 |
| `ball` | radio, aplastamiento 0..0.8, alargamiento 0..1: conserva el volumen y apoya en z = 0 |
| `torus` | radio, grosor, 0 |
| `arc` | radio, ancho, grados: estela de un golpe |
| `slab` | 1, grosor, 1, con `outline`: `[[x, z, x, z…]]`, contorno libre y huecos |
| `blade` | alto, ancho, grosor: hoja de hacha |

`pattern` dibuja la superficie (`ladrillo`, `piedra`, `teja`, `madera`, `adoquin`, `arena`, `agua`…, lista
completa en `core/src/surface.cpp`), con `patternSize` y `color2`. `shine` va de 0 (mate) a 1 (metal).
`inked: false` quita el contorno. `joinOutline: true` elimina la línea de unión con el padre. `locked: true` hace que el ratón lo ignore.

## Personajes

Un personaje no lleva `nodes`, sino `body`: `params` (altura, edad, sexo, IMC, musculatura, cara…),
`colors` y `wear` (pelo, ropa y armadura, de dentro afuera). Lo que falta usa su valor normal.
Una medida `cm_...` queda fija; las demás se calculan. La tabla de parámetros está en
`core/src/body.cpp` y la ventana crea sus controles a partir de ella.

El cuerpo es una superficie implícita: unión suave de elipsoides y conos sujetos a los huesos.
Se extrae una malla en postura neutra y se dobla con cuaterniones duales. El proyecto guarda la
descripción, no la malla.

`library/clothes`: una prenda es la piel separada `thick` metros en los tramos de `cover`
(`[hueso, inicio, fin]`, 0 en la articulación y 1 en la siguiente). `fold` da pliegues, `skirt` añade
una falda, `add` y `cut` suman o recortan piezas, y `over` suma otras después de recortar (flequillos,
mechones sobre la cara). Vale para cualquier cuerpo. `"group": "Peinados"` o `"Barbas y bigotes"` los lleva a
su lista en la ventana. Unidades en la cabeza: su alto, desde el centro; la cara mira hacia -Y.
`slot` es el sitio que ocupa (`torso`, `piernas`, `pies`, `cabeza`…) y `layer`, la capa: menor, más pegada a la piel.
`paint` cose dibujos planos: franjas (`bone`, `from`, `to`) o figuras (`pos`, `dims`, `shape` o `path`), con `color`, o
`shade` para un tono de la propia prenda; `line` deja solo el contorno. `{"collar": 0.01}` es el ribete del
escote. Una prenda con mangas que llega al cuello lo rodea con un escote inclinado; su altura es el final del tramo
`cuello`. Una prenda de tronco queda siempre por fuera de las que tiene debajo. `off` la quita sin borrarla.

Un sombrero lleva `covers: true` para que el pelo no lo atraviese.

`library/accessories`: prendas que además (o en su lugar) llevan `parts`, piezas rígidas sujetas a un
hueso. `anchor` las sitúa en la cara (`ojo`, `ceja`, `nariz`, `aleta`, `labio`, `lobulo`, `helix`), `snap` las
apoya en la piel en esa dirección, `end` cuenta desde el extremo del hueso, `both` las duplica y
`side` elige lado. `"shape": "slab"` con `outline` (`[x, z, …]`) hace alas y orejas planas. En la cabeza la unidad es su alto; en el resto, metros para 175 cm.

`library/marks`: tatuajes, cicatrices y pintura. `paths` son contornos en una caja de lado 1, con Y
hacia arriba. En el personaje, `marks` indica `bone`, `along`, `around`, `size` (cm), `turn`, `opacity` y
`wrap`. Con `image` en vez de `paths` se usa un PNG, que se guarda dentro del cómic.

`missing` lista los huesos que faltan; `ojo_izq` y `ojo_der`: 1 cerrado, 2 falta, 3 ciego.

`library/hands`: formas de la mano, escritas para la izquierda; la derecha es su reflejo.

## Poses, expresiones y esqueletos

- `library/poses`: giros respecto a la postura de reposo. Cada articulación usa `euler`
  (grados), `swing` (hacia delante o atrás, y hacia un lado) con `twist`, o `rot` (cuaternión).
  `lift` separa del suelo, en proporción al tamaño.
- `library/outfits`: conjuntos; `wear` con las prendas de la biblioteca y sus colores;
- `library/objects`: una pieza vacía `recto` (objeto derecho) o `agarre` (gira con la mano) dice por dónde se coge;
- `library/bodies`: tipos de cuerpo; `params` con los controles de «Cuerpo» que cambian, el resto vuelve a lo normal. Los que fijan `cm_cabeza` (estilo infantil) cambian también la cara;
- `library/expressions`: `face` para los personajes con `body` (campos en `Face`, `core/include/artcore/body.hpp`); `parts` para los hechos con piezas.
- `library/rigs`: reposo, límites y cadenas de cada esqueleto. Un personaje indica el suyo
  con `"rig"`; sirve cualquiera cuyas piezas tengan esos nombres.

Lo que guarda el usuario va a su carpeta de datos (`donart-comics-maker/poses`, `donart-comics-maker/characters`) y tiene prioridad.

## Recetas de cómic

`examples/*.json` describe un cómic entero. En cada instancia: `pose`, `face`, `hand_izq`, `hand_der`,
`joints`, `body` (cambios sobre la biblioteca), `dims` y `parent` («Brann/mano_der»). En la escena,
`reach` lleva una mano o un pie a un punto o a una pieza. En el panel: `points` (contorno) y
`effect` (`focus` o `speed`) y `draft`: `{"stage": "final|guided|sketch|blocks", "method": "loomis|reilly|bridgman"}`.

En una escena, `"weather": {"rain": 0.7, "snow": 0, "fog": 0, "cloud": 0, "wind": 0.3, "night": 0}` pone el tiempo.
En un elemento, `"hold": "Ana"` (y `"hand": "izq"`) lo pone en la mano de Ana, `"paint": {"chapa": "#a02020"}`
cambia colores de piezas y `"hide": ["cristales"]` las oculta. `examples/lluvia.json` lo usa todo.

## Añadir un método de construcción

`core/src/construction.cpp`: una función por método, que dibuja líneas en 3D sobre los huesos
y las medidas del personaje. Las tres versiones son interpretaciones propias de cada método, no
copias de láminas. Se añade a `Method`, y el resto (lápiz, líneas ocultas, PDF) ya funciona.

## Añadir un edificio

`library/objects/edificio-*.json` lleva `"building"` con `params`, `colors`, `patterns` y `sign`; solo hace
falta lo que cambia respecto a los valores normales. La lista de parámetros y partes está en
`buildingParams()` y `buildingParts()` (`core/src/building.cpp`), y la ventana crea los controles con ella.

## Habitaciones y muebles

`library/objects/sala.json` es un ejemplo: `"building": {"kind": "habitacion", "params", "colors", "patterns"}` y, si viene
amueblada, `"instances"` con los muebles, como en una receta. `"parent": "pared fondo"` cuelga algo de esa pared.
Los parámetros están en `core/src/interior.cpp`. La pared que queda entre la cámara y la habitación no se dibuja
(`Node::cut`), y con `luz` 0 el sol atraviesa paredes y techo (`Node::airy`). En una casa, `"corte": 1` hace lo mismo.
Los muebles son objetos normales; sus puertas cuelgan de una pieza vacía, que se gira para abrirlas:
`"joints": [{"joint": "puerta de abajo", "euler": [0, 0, 100]}]`.
Una habitación guardada desde la ventana lleva `"contents"` (sus muebles, como una escena) y `"hangs"` (de qué pared
cuelga cada uno). `core/src/seat.cpp` busca dónde sentarse: un llano de 25 cm, a entre 15 y 95 cm del suelo.

## Añadir un animal

`library/characters/gato.json` es un ejemplo: `"creature"` lleva `bones` (nombre, padre, `at`, `to`, en metros y en
reposo, mirando a -Y), `parts` (los volúmenes de una escultura, con su `bone` y, si tienen color propio, `color`),
`tints` (zonas de otro color), `details` (zonas con malla más fina) y los colores. `pieces` son piezas rígidas sujetas a
un hueso (ojos, bigotes, alas). Cada especie tiene su esqueleto en `library/rigs`, cuyo reposo debe coincidir con los
huesos: lo comprueban las pruebas. `"swaps"` son piezas que una pose muestra u oculta.
En una receta: `"creature": {"coat": 2, "colors": {"pelo": "#ffffff"}}`, `"size": 1.2` y, en la escena, `"lamps": true`.
`"mouth"` (`at` comisura, `to` punta, `wide`, `gap`, `open` en grados) corta la boca: lo de abajo sigue al hueso
`mandibula`. Con los huesos `parpado_izq` y `parpado_der` cierra los ojos. `library/gestures` guarda los gestos:
`jaw` 0..1, `lids` -1..1, `anger` -1..1, `ears` -1..1 y `wink`; en una receta, `"gesture": "04-rugiendo"`. Las poses no
tocan el gesto ni al revés. `"creature": {"head": 1.4}` agranda la cabeza y `"size"`, en el archivo, hace una cría.
Una pieza da luz con `"lamp": {"power": 4, "reach": 14, "cone": 60, "dir": [0, -1, 0], "color": "#ffe0a8"}`.

## Añadir una forma orgánica

`"shape": "sculpt"` une piezas suaves: `"sculpt": {"cell": 0.02, "add": [...], "cut": [...], "over": [...]}`, con
elipsoides, `cone` (`pos`, `to`, dos radios), `box` y `profile` (contorno `path` en Y, Z extendido en X). `cell` es
el tamaño del detalle en metros; `rough` y `grain` dan rugosidad. Ver `library/objects/coche.json`.
Los árboles y montañas se describen en `core/src/nature.cpp`.

## Añadir un estilo

Un `.json` en `library/styles`. `tone`: `cel`, `dots`, `ink` o `none`. Los demás
parámetros están en `Style`, en `core/include/artcore/render.hpp`. Al añadirlo, la prueba pedirá
su huella: cópiala en `core/tests/golden.inc`.

## Fuentes

`library/fonts` incluye Comic Neue y Bangers, ambas con licencia SIL OFL 1.1 (el texto
está junto a cada una). El usuario puede añadir otras desde la ventana. El proyecto guarda
el nombre de la fuente, no el archivo.

## PDF vectorial

Cada panel se dibuja a unos 1200 ppp con colores planos, se siguen los contornos de cada
zona y se ajustan con curvas de Bézier (`core/src/vectorize.cpp`). Textos, globos y bordes
son contornos desde el principio; el cielo es un degradado PDF. Un estilo con
`bands: 0` y tono `cel` no tiene zonas planas: ese panel se incluye como imagen.

## Reglas para no perder el determinismo

- Nada de `-ffast-math`; `-ffp-contract=off` siempre.
- Trigonometría solo con `art::det`, nunca `std::sin`, `std::pow`, `std::hypot`, etc.
- Ruido como función de la posición, nunca del orden de los hilos.
