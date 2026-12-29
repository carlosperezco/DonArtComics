# Manual de DonArt Comics Maker

## Empezar

Los cómics se guardan en un archivo `.comic`. Para ver uno terminado, compila el programa con `scripts/build.sh`, que crea
los ejemplos en `build/`, y ábrelo con *Archivo > Abrir*.

Las páginas y los paneles nuevos empiezan en blanco: con doble clic se elige una escena
nueva, una existente o una copia. En la escena: un clic elige el personaje. Después, al arrastrar una mano o un pie, el
resto del brazo o la pierna lo sigue; el torso, la cabeza, los codos y las rodillas giran; y
al mover la cadera los pies se quedan fijos. A la izquierda hay poses y expresiones.

Arriba a la derecha están la posición y el giro de lo elegido (o de la cámara, si no hay nada
elegido), con «Al suelo», «Girar 90°» y «Encuadrar». Debajo, tres planos de la escena (superior,
frontal y lateral) con el contorno de cada elemento: nada tapa a nada y lo elegido sale con la línea
gruesa. En ellos: clic elige, arrastrar mueve, arrastrar el fondo o con el botón derecho desplaza, la
rueda acerca hacia el ratón y el doble clic encuadra un elemento o, en el vacío, toda la escena. Una
habitación se elige por sus paredes; sus muebles, uno a uno.

«Sentar con un clic» (con una persona elegida) pide el sitio y la coloca en la silla, el sofá, la
cama o el banco, mirando hacia el borde libre. «Guardar con sus muebles» guarda una habitación con
todo lo que tiene dentro, menos las personas y los animales.

Mientras algo se mueve, el dibujo es un borrador cuya nitidez se adapta al ordenador; al parar se
repite completo.

Cada panel tiene una **fase del dibujo**: solo construcción, boceto a lápiz, definitiva con guías o
versión definitiva. Cambiar de fase no modifica la escena, así que se puede ir y volver. «Crear página
con el proceso» añade una página con los cuatro pasos de un panel; «Panel → Todo el cómic» cambia
todos a la vez.

En la escena, «Unir con un clic» cuelga el elemento elegido de la pieza que señales (chispas en la
espada, sombrero en la cabeza) y «Poner en» lo coloca en una mano; desde entonces se mueve con ella.
«Tamaño» cambia el conjunto entero.

**Ropa y conjuntos.** «Poner conjunto» viste al personaje con un clic (policía, bombero, médico, cocinero, traje de
oficina…) y respeta pelo, barba, gafas y joyas. Después cada prenda sigue suelta: su color, un interruptor para
quitarla sin perderla y × para borrarla. «Añadir prenda» la coloca en su capa y sustituye la del mismo sitio (unos
zapatos por otros). «Guardar conjunto» guarda el tuyo en tu biblioteca.

**Objetos en la mano.** Al poner uno en la mano queda en postura de uso: la caja y el paraguas, derechos; el móvil,
según la palma. Coloca antes la pose.

**Poses y cuerpos.** «Tipo de pose» filtra la lista de poses por grupos. «Tipo de cuerpo» (atlético, robusto,
con barriga, adolescente, anciano encorvado…) mueve los controles de «Cuerpo», que después se siguen
ajustando; conserva el sexo, y también la edad y la altura si el tipo no las indica. Las poses se pueden usar
con cualquier tipo de cuerpo.

**Rostros.** Al elegir un personaje, «Pelo y barba» cambia peinado y barba (uno sustituye al anterior),
«Rasgos» elige forma de ojos, cejas, nariz y boca, pestañas, arrugas y ojeras, y «Expresión» pone un gesto.
«Cara a medida» lo ajusta: rubor, sudor, lágrimas, lengua, colmillos u ojos de historieta. El gesto es de
esa escena; los rasgos, el pelo y la barba son del personaje y cambian en todo el cómic.

**Edificios configurables** (Insertar): medidas, pisos, tejado, puertas, ventanas, porche, balcones, alas,
torres, rótulo y materiales. El primer clic elige el edificio y el segundo una puerta o ventana, para
abrirla sola. El proyecto guarda la descripción, no las piezas. «Ver por dentro» quita la pared que mira a la cámara; los muebles se
añaden aparte.

**Dibujar y retocar** (Ctrl+B) abre el panel para dibujar encima. El dibujo va en capas aparte y no
modifica la escena: sigue al panel si se mueve o cambia de tamaño y, si después cambian la escena o la
cámara, aparece un aviso para revisarlo. Teclas: P lápiz, T tinta, R rotulador, F relleno, G goma,
C o Ctrl + clic tomar color, + y - grosor, Mayús recta.

- Con tableta, el grosor sigue la presión y la goma del lápiz borra. En Windows, GTK usa Windows Ink:
  actívalo en el programa de la tableta. Para usar Wintab: `GDK_WIN32_TABLET_INPUT_API=wintab`.
- Con ratón, «Suavizado» corrige el pulso y las puntas se afinan solas.

En los paneles en blanco y negro, los textos, el borde y los retoques pasan a gris. Cada texto puede
conservar su color.

Sin ventana:

    donart-cli build examples/jardin.json jardin.comic
    donart-cli render jardin.comic salida.png --style manga --camera 1 --size 1200x800 --dpi 200
    donart-cli export jardin.comic jardin.pdf --dpi 300
    donart-cli export jardin.comic jardin.pdf --vector

## Biblioteca con vista previa

En la escena, los botones de «Añadir a la escena» (o `Ctrl+L`, o *Insertar > Biblioteca con vista previa*)
abren una ventana con miniaturas de personajes, fantasía, animales, objetos, estructuras y terreno. Se puede
buscar, marcar favoritos y ver lo reciente. Lo elegido se ve en grande y se cambia con los mismos controles que
en la escena antes de insertarlo. Las miniaturas se dibujan la primera vez y se guardan en la carpeta de caché.
En *Estructuras* (y en las demás con «Elegir el sitio») se ve además la escena desde arriba: el elemento nuevo se
arrastra, se gira y sale en verde si cabe o en rojo si pisa algo; la flecha señala su fachada. El sitio inicial se
busca solo, fuera de la calzada y sin tapar lo que mira la cámara.
Un archivo de la biblioteca puede decir en qué sección sale con `"section"`: `personajes`, `fantasia`,
`animales`, `objetos`, `estructuras` o `terreno`.

## Editor de terreno

*Escena > Editor de terreno* (`Ctrl+T`), «Dibujar mi terreno…» en la sección Terreno de la biblioteca o
«Editar terreno…» con un terreno elegido. El suelo es plano y llega al horizonte; cada escena tiene uno.

- **Zona**: elige el material y haz clic en cada esquina. Se cierra con doble clic en la última, con un clic en la
  primera o con Intro.
- **Mar u horizonte**: se marca solo la orilla; el resto llega hasta el horizonte («Cambiar de lado» lo pasa al otro).
- **Calle o camino**: se marca el recorrido y se termina con doble clic o Intro. Con ancho, aceras y bordillos; los
  cruces salen solos. **Paso de cebra**: un clic sobre la calle.
- Retroceso quita el último punto; Esc cancela. Ya cerrada, arrastra sus puntos; los pequeños, en mitad de cada
  borde, añaden otro; Supr quita el elegido. Botón derecho: mover la vista; rueda: acercar.

Lo que estaba apoyado en el suelo sigue apoyado, y el suelo anterior se quita salvo que digas lo contrario.
En los archivos es `"building": {"kind": "terreno", "land": {"base": "cesped", "items": [...]}}`; cada elemento es
`zona`, `hasta` (lo que queda a la izquierda de la línea), `calle` o `paso`, con `points` en metros: x, y, x, y...
Las piezas salen de `core/terrain`; lo que hace cada clic, de `model/landedit` (sin interfaz).

## Copia de rescate

Mientras haya cambios sin guardar, la ventana guarda una copia cada 20 segundos en la carpeta
`donart-comics-maker/rescate` de los datos del usuario (en Windows, dentro de `%LOCALAPPDATA%`). Si el programa
se cierra de golpe, al abrirlo de nuevo pregunta si quieres recuperarla. Tu archivo no se toca hasta
que guardas, y la copia se borra al guardar o al cerrar bien. En Windows, un cierre inesperado deja
además `fallo.txt` en esa carpeta, con el módulo y la posición donde ocurrió.

GTK 4.24.1 para Windows puede cerrarse al escribir en las casillas (corregido en 4.24.2). Con versiones
anteriores a esa se usa el teclado sencillo de GTK; para elegir otro, define `GTK_IM_MODULE`.

## Naturaleza, tiempo y ciudad

* **Árboles, arbustos, montañas y rocas** (Insertar > Objeto > Árboles y montañas): al elegir uno aparecen
  sus controles a la izquierda: tipo, alto, copa, estación, flores o frutos, nieve... «Otra variación» da una
  forma distinta con las mismas medidas, para que un bosque no salga repetido.
* **Tiempo**, en las propiedades de la escena sin nada elegido: lluvia, nieve, niebla, nubes, viento y noche.
  Cambia el cielo, la luz, las sombras y el suelo, y enciende ventanas.
* **Vehículos**: cada uno mira hacia -Y. La pieza `cristales` es opaca: ocúltala (Ctrl + clic y «Visible»)
  para ver a quien conduce. La pose «Conduciendo» y el alcance de las manos al `volante` completan la escena.

## Animales

Caballos, gatos, perros, zorros, conejos, aves y tortugas están en Insertar > Personaje. Tienen piel continua, poses
propias (menú «Poner pose»), tamaño, y un apartado **Pelaje** con colores y dibujo: liso, atigrado, manchas, moteado...
Las poses de vuelo cambian solas el ala plegada por la abierta. Para montar a caballo: pose «Montando a caballo» en la
persona, y «Unido a» el caballo.

**Luces**: en las propiedades de la escena, «Luces encendidas» enciende farolas, faros, sirenas y linternas, que iluminan
lo que tienen cerca. Está apagado si no se pide, porque tarda más en dibujar. Cualquier pieza puede dar luz («Da luz»).
