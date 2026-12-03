> Archivo historico del port. Contiene resultados y comandos de distintas
> etapas; algunas rutas y limitaciones ya no describen la estructura actual.
> Para trabajar en el repositorio, consulta la [guia de desarrollo](../DEVELOPMENT.md).

# AoE2DC: port parcial PS2 -> Dreamcast (Hito C jugable en campanas)

**Estado real:** Los escenarios de **Tutorial** y **Campanas** ya se ejecutan en vivo desde
el menu original de Dreamcast usando los subsistemas PS2 portados
([ps2_campaign.c](../../src/ps2_campaign.c), [ps2_scenario.c](../../src/ps2_scenario.c),
[ps2_object.c](../../src/ps2_object.c), [ps2_object_update.c](../../src/ps2_object_update.c),
`ps2_action*.c`, [ps2_path.c](../../src/ps2_path.c), [ps2_spatial.c](../../src/ps2_spatial.c),
[ps2_visibility.c](../../src/ps2_visibility.c), [ps2_sprite.c](../../src/ps2_sprite.c),
[ps2_behavior.c](../../src/ps2_behavior.c), [ps2_combat.c](../../src/ps2_combat.c),
[ps2_triggers.c](../../src/ps2_triggers.c) y [ps2_live_world.c](../../src/ps2_live_world.c)), con
render isometrico PowerVR, niebla LOS, sprites SLP, triggers reales de campana,
minimap interactivo, produccion/construccion, combate automatico por LOS y
controles de mando/raton en [dc_live_play.c](../../src/dc_live_play.c).
Las intros, la navegacion y la presentacion usan adaptadores nativos y recursos
del disco. Como personalizacion solicitada, el bootstrap muestra debajo del
logo SEGA el credito "Desarrollado por @JavierBule" junto a la foto facilitada
y debajo "Age of Empires II" y "Beta 0.1.0", mediante `assets/boot-credit.png` (no versionado: es la foto del autor y
solo existe en su copia local). No modifica el logo SEGA.
La BIOS/emulador debe mostrar el logo de licencia;
si omite el arranque BIOS, tambien omite esta imagen. El MR ocupa 7936 bytes
(limite 8192, comprobado al construir el disco).
El [generador](../../tools/make_boot_logo.swift) usa un bitmap fijo de 320x90,
independiente de la escala Retina; su PNG se reduce a 128 colores con
`palettegen`/`paletteuse` de FFmpeg, sin dithering, antes de llamar a `makeip`.

**Regla del proyecto: solo contenido original.** No hay sandbox, menus, textos,
iconos ni sonidos inventados. Todo texto sale de la tabla de cadenas de PS2
(`ps2_ui_string`), las fuentes son las originales y la interfaz de partida
(barra de recursos, panel inferior, minimapa, dialogos) usa los SLP de
`interfac.drs`. Lo que aun no se ha podido recuperar se deja ausente en lugar de
inventarlo (ver "Limitaciones conocidas" mas abajo).

El inventario de descompilacion PS2 (exportacion automatica con Ghidra) es
material interno de desarrollo y no se publica en el repositorio; no implica
que todas las funciones esten portadas.

El arranque reproduce los videos y abre el menu con sus 5 letreros conectados
a fondos originales de `ALL_DATA.BIN` (Archivo 1):
- **Tutorial (`cam8` 50242):** lista los escenarios de William Wallace
  leidos del disco con el codigo original portado (`cam8`, como
  `func_00258A80`). Al confirmar un escenario (`| A: Jugar`), libera los
  buffers del menu para respetar los 16 MiB de RAM y lanza directamente la
  partida en vivo en Dreamcast.
- **Un jugador (`scr2` 50100):** **Partida estandar** (la configuracion
  original no esta portada todavia) y las **5 Campanas** (Wallace, Juana de
  Arco, Saladino, Gengis Kan, Barbarroja). Cada campana lista sus escenarios desbloqueados segun el
  registro de progreso persistente en sesion (`ps2_func_342C30` desbloquea el
  siguiente escenario al ganar). Al confirmar un escenario carga (`vt+0x50`)
  el mapa con casillas de 28 bytes, regiones, jugadores, unidades y
  civilizaciones, y lanza una simulacion parcial jugable con triggers en tiempo real
  ([ps2_triggers.c](../../src/ps2_triggers.c)), dialogo de objetivos (instrucciones
  del escenario), dialogos de **Victoria/Derrota**, seleccion
  simple/caja/multiple, ordenes contextuales `ps2_func_13A280`, entrenamiento en
  edificios (`ps2_func_270660`), colocacion y construccion de edificios
  (`kind 0x65`) y combate automatico por alcance visual (`ai_auto_combat_scan`).
  Si el efecto de trigger **Create Object** no puede crear una unidad (por
  ejemplo, al agotarse el pool), el tick de la partida falla con diagnostico
  en vez de contar el trigger como completado y perder la unidad en silencio.
  Los efectos/condiciones de trigger aun no portados siguen pendientes.
  Al elegir una construccion aparece su huella isometrica original
  (`31B8E0`/`2D5F70`, dimensiones `size_x/y`, paleta `0xFF`).
  Todos los edificios comparten la misma ruta: el recuadro y el clic usan
  el ajuste a casillas de `1C84B0`, no tamanos fijos por edificio. Se recorta
  al terreno visible y desaparece al cancelar, confirmar o pasar sobre el HUD.
  Los clics, ordenes y recuadro consultan la altura de la malla visible
  al invertir la proyeccion. La interseccion usa los mismos vertices ajustados
  a pixel y diagonales que el render, sin iteraciones aproximadas de altura;
  ante superficies superpuestas elige la ultima segun el orden de dibujo.
  Esto recupera el contorno previo, no el sprite fantasma tintado de PS2;
  el port lo muestra para todos los edificios aunque su flag PS2 `f92&1`
  no lo solicite. El spawn vivo selecciona el grafico de obra con las reglas
  de `26BA70` (incluidas las excepciones de clase51, ID357 y `f1A0`), y las
  obras normales con tiempo de construccion arrancan con 1 HP. Al completar,
  el adaptador cambia al grafico en pie como `26C7A4`, regenerando sus sprites.
  Esto no porta el constructor ni el setter `26C600` completos: faltan otros
  efectos de finalizacion. Si falta el recurso, no se inventa una estructura
  de sustitucion. La comprobacion de obstrucciones conserva el sondeo existente.
- **Interfaz de partida original (`dc_live_play.c`):** barra superior
  `interfac.drs` SLP `56200 + civ` con los recursos en sus huecos, panel
  inferior SLP `56213 + civ` (marco + panel del minimapa), minimapa isometrico
  en rombo con el rectangulo de la vista, y dialogos sobre los pergaminos SLP
  `56232` (Menu, confirmacion de salida, Victoria/Derrota) y `56238`
  (Objetivos) con el boton `btn6_2` (SLP `50606`). Los textos son las cadenas
  PS2 `4115` Menu, `4145` Objetivos, `9728` Instrucciones del escenario, `9413`
  Volver a la partida, `9273` Abandonar la partida, `3101` confirmacion, `4001`
  Aceptar, `4003`/`4004` Si/No, `1150`/`1151` Victoria/Derrota, `9005`
  texto de derrota, `1103` "Loading scenario ..." y `3094` solar obstruido. Los
  nombres de unidad son la cadena indicada por el campo `f04` del registro
  Genie (p. ej. `5079` Militia) y los costes usan `4301`-`4304`.
- **Controles en partida (`dc_live_play.c`):** Stick/Raton mueve el cursor;
  Cruceta o cursor a 8 px de cualquier borde de la pantalla desplazan la camara; `A` selecciona unidad o toca el minimapa
  para recentrar la camara (`Y+A` anade a la seleccion). Con el raton, arrastrar
  el boton izquierdo sobre el mapa selecciona unidades propias dentro del
  rectangulo de pantalla; soltar tras un arrastre no genera un clic.
  `B` o clic derecho dan orden contextual; con un edificio propio que produce
  unidades fijan un punto de reunion en el terreno o un recurso. Las unidades
  creadas reciben la orden contextual; la bandera de reunion original aun no
  esta portada y no se dibuja una bandera de sustitucion. La opcion de
  guarnecerlas en el propio edificio aun no esta implementada.
  La seleccion usa la huella original del modo 2 de PS2 (`264AD0`/`1F1800`):
  cuatro vertices u ocho/doce para obstrucciones circulares, con dimensiones
  `+94/+98`, no una caja estimada del sprite. La paleta original da blanco
  en seleccion normal, verde con el bit 2 y amarillo con el bit 4 o los bits
  1+8. La barra de vida original mide 24x2; contorno y barra se intercalan
  con los sprites en capas 11 y 30. Las coordenadas estan contrastadas
  ejecutando el ELF PS2; esto no certifica todo el rasterizador ni el viewport.
  `Y`/`X` ciclan/ejecutan
  comandos de produccion o construccion (`A` confirma la colocacion); `L`/`R`
  salta a la siguiente unidad propia; `Start` abre/cierra el menu (Objetivos /
  Abandonar la partida / Volver a la partida; Cruceta o raton eligen, `A`/clic
  confirman, `B` retrocede un nivel; la confirmacion de salida arranca en
  "No"). Con un dialogo abierto el mundo no avanza. Con la partida ganada o
  perdida, `Start`/`A` vuelven a la campana.
  Las unidades o edificios sin grafico original disponible tampoco reciben
  cuadrados ni edificios geometricos de sustitucion. El menu de construccion
  sigue limitado a seis opciones y la investigacion no esta conectada al HUD.
- **Terreno y cursor en partida:** las baldosas `61x31` de `terrain.drs` se
  pintan a tamano nativo (paso `60x30`); los terrenos sin SLP (`slp=-1`) usan
  el terreno `alternate` de la entrada 168. El cursor es el original
  (`mcursors` 51000, 19 fotogramas exportados a `UI/CURSORS.BIN` con la paleta
  del juego): flecha normal, espada sobre un enemigo con unidades
  seleccionadas y martillo al colocar un edificio.
- **Colocacion y combate en partida:** `ps2_live_world_place_building` valida el
  solar (`ps2_live_world_site_clear`: muestrea la huella con la consulta de
  ocupacion `ps2_func_1DD7E0`) y devuelve `-2` si esta obstruido, sin cobrar
  recursos; la interfaz muestra la cadena original `3094`. Las unidades
  rechazadas por cola llena o disponibilidad tampoco se cobran. Se permite
  agrupar el mismo tipo en la ultima entrada de una cola llena, sin desbordar
  el contador de 8 bits. La reserva de cola precede al cobro; construir solo
  cobra despues de crear el objeto correctamente. Los errores de produccion
  o colocacion se propagan al bucle de partida, no se ignoran. Las unidades
  creables reciben su ranura de comportamiento (`fC8`, `ps2_func_276D50`) al
  aparecer, y el combate usa los campos reales del maestro
  (`combat_master`), de modo que las ordenes de ataque y el combate automatico
  infligen dano (cubierto por `make test-live-world`).
- **Recoleccion:** las fuentes arrancan con las reservas del maestro (`264220`).
  Los atributos guardados en el escenario solo sustituyen los campos presentes;
  asi se conservan los multiplicadores de la civilizacion, incluido el del oro.
  La tala entra en el estado original `0x6E`: corta el arbol antes de recoger.
  Si hay un centro urbano o molino cercano, las ovejas propias se acercan
  al deposito antes de recogerlas; la orden de movimiento usa el estado `0x6B`.
  Se usan las animaciones de tarea y carga originales. `make test-live-world`
  verifica la extraccion y que el deposito abona una sola vez el importe
  exacto de comida (bayas, oveja, ciervo y granja), madera, piedra y oro.
  Se comprueban dos entregas consecutivas sin nuevas ordenes para bayas,
  madera, piedra y oro mientras la fuente conserva reservas.
  **Agotamiento pendiente:** al agotar un arbol se reproduce un fallo en
  `267EB0`/`328300` porque el indice de objetos por jugador no esta conectado
  al mundo vivo. La busqueda posterior tambien depende de metodos de
  comportamiento aun provisionales; no se considera resuelta.
  La prueba de caza requiere que el proyectil se desplace antes de matar al
  ciervo y que se retire del mundo antes de que el aldeano termine la entrega.
- **Sonido en partida:** los efectos compartidos se reproducen con el
  formato original del driver `SOUNDCD.IRX`: `DATA.CAT` contiene
  bancos SCEI `IECS` (Prog -> Sset -> Smpl -> Vagi) con PS-ADPCM, y bloques
  `SdDt` que asignan cada `tvag` a programa/nota/volumen (`src/ps2_audio.c`,
  `make test-audio`: 262 efectos con datos y 15 huecos silenciosos). La
  seleccion ponderada, pan y atenuacion usan las funciones PS2 ya portadas y
  el volumen respeta el ajuste de sonido. Los cues `0x4500..0x453d` se
  resuelven en los 12 bancos de voces, y las ocho secuencias KDT1 se parsean y
  pueden reproducirse con el banco original de instrumentos: el ELF pide
  `0x5000` al entrar en partida. En `SOUNDCD` ese comando no fija la primera
  pista: el hilo `0x1C0` avanza un candidato con cada vblank y excluye las
  cuatro ultimas entradas, mientras `0x49C` encola el candidato actual.
  Las partidas RMS usan esa seleccion, incluido el avance entre canciones,
  con el reloj SH4 como equivalente del vblank IOP; no consumen el RNG del
  mapa. El historial sobrevive al cierre del audio entre partidas.
  Tutorial y campanas usan la misma rotacion (SOUNDCD sustituye todo cue
  `>= 0x5000`), y entre pistas se respeta el silencio de 551 vblanks. El
  menu principal pide `0x3004` (`BGM_open`), decodificado por streaming desde
  `DATA.CAT`; el cue `0x3005` (`BGM_town`) aparece en la ruta del overlay
  original de lobby, que no esta portado. Tambien se resuelven los cues de un
  solo stream `0x3001..0x3055` (incluidos los 62 usados dinamicamente por
  overlays de lobby/multijugador) y `0x3200..0x3202`. La tabla corresponde a
  `country=1`, que fija el arranque original con `0x100B`.
  Los cues `0x3000..0x3055` se decodifican en dos voces: cada bloque conjunto
  de `0x5000` bytes contiene `0x2800` por canal; el ultimo bloque se divide
  en dos mitades del resto real. Cada voz conserva su propio predictor
  PS-ADPCM, tambien entre segmentos. El PCM16 llega a AICA intercalado y el
  stream se inicia en estereo. La cola cuenta frames (no muestras sueltas)
  y precarga las dos mitades completas del buffer AICA para ambos canales.
  La familia `0x3200..0x3202` conserva su ruta mono y sus marcadores de bucle.
  El catalogo usa `open`/`read` con cache de 32 KiB: tanto el destino como el
  offset de cada recarga estan alineados para DMA. Usar solo un descriptor no
  basta: KOS sigue leyendo sector por sector si el buffer no esta alineado.
  Fuentes y recursos graficos del menu usan tambien lecturas agrupadas y
  alineadas (`src/disc_read.h`). En Flycast, la carga residente del menu paso
  de 10904 a 234 ms y el primer dibujo de 4427 a 51 ms; son fases concretas,
  no una medida del intervalo completo desde el ultimo video.
  La imagen final registro 450 ms desde la entrada al menu hasta su primer
  dibujo terminado (incluye inicializacion de audio y recursos).
  La entrada en partida usaba antes un `FILE` con buffer, y el atlas de
  iconos hacia un `fseek`+`fread` por fila. Por eso la pantalla se quedaba
  en negro mientras se cargaban los recursos del HUD. Ahora todo se lee en
  bloques alineados: `drs_read_at` en `src/drs.c`, una sola lectura por
  tabla del DRS y por atlas, y la cache de partida sin buffer.
  En Flycast, con el tutorial, el primer fotograma de partida bajo de
  5751 ms a 668 ms, y el primer HUD de ~4,9 s a 22 ms.
  `make LIVE_AUTOTEST=1` crea un CDI que entra directamente en el tutorial
  y registra ese tiempo por la consola serie. Falta medirlo en hardware real.
  El callback AICA solo consume la cola PCM; otro hilo lee y decodifica el
  stream del menu. El relleno AICA y el reloj KDT1 de partida tienen prioridad
  sobre el bucle grafico (hay fallback al reloj de frame si falla crear el
  hilo KDT1). El reloj KDT1 duerme 1 ms entre comprobaciones en vez de 10 ms
  para reducir la cuantizacion de los eventos por el planificador de KOS.
  Las trazas periodicas son optativas: `make AUDIO_TRACE=1 -W src/ps2_audio.c`
  registra cada 5 s el deficit PCM acumulado (`underrun`), el coste maximo del
  productor, el mayor hueco entre sondeos y las metricas del reloj KDT1.
  El CDI normal no imprime durante la reproduccion estos desgloses, porque
  el puerto serie puede bloquear el hilo musical. Al detener un stream se
  imprime su resumen de deficit y tiempos maximos. Un callback rapido por
  si solo no prueba continuidad. Al volver a compilar sin trazas, usar
  `make -W src/ps2_audio.c` para reconstruir el objeto con los flags normales.
  El lector de sectores de campanas usa tambien el buffer DMA alineado:
  la carga del escenario no debe bloquear el productor del BGM del menu.
  La prueba de transicion detecto 221184 frames PCM faltantes y una lectura
  de 3,85 s con el lector anterior. Tras agrupar esas lecturas, registro
  deficit cero y productor de 795 us maximo. Al cerrar, se detiene AICA
  antes de esperar la ultima lectura del productor.
  Antes de corregir el formato estereo, la prueba automatica de tutorial en
  Flycast completo 240 frames en 8499 ms,
  con reloj KDT1 de 112 us maximo, hueco maximo de 13 ms (antes 20 ms) y cero
  cargas en frio.
  Es una comprobacion corta del planificador, no una validacion auditiva ni
  una prueba de todas las pistas. La prueba de menu registro deficit PCM cero
  y recargas del productor de 840 us maximo.
  El cue `0x3000`
  se reproduce como el par de extents contiguos que declara el driver: el
  primero una vez y el segundo en bucle, como indica el driver original.
  En estereo, A dura nominalmente 2,4114 s y B 35,5733 s; el menu `0x3004`
  contiene 2692256 frames por canal, 61,0489 s a 44100 Hz. Las antiguas
  duraciones dobles procedian de leer ambos canales como una pista mono.
  La navegacion y la activacion de opciones del menu usan los cues originales
  `0x40fe` y `0x40ff`. El port lee de `AGE2.ELF` la tabla original de
  `25D060` para los IDs de muestra `5000..6499`, en vez de calcular los
  cues mediante rangos consecutivos. La tabla contiene 227 entradas para
  efectos, 766 para voces, 143 nulas y 364 cues bajos. El driver original
  `SOUNDCD.IRX` descarta los cues inferiores a `0x1000` al procesar su cola;
  no se sustituyen por otros sonidos.
  En mono, el decodificador conserva el primer marcador PS-ADPCM LOOP_START y
  salta a el al encontrar END+REPEAT. En estereo manda el limite de los
  extents: A una vez y B en bucle para `0x3000`; el menu conserva la repeticion
  del extent completo que ya tenia el port. No se atribuye esa repeticion a
  una ruta de reinicio del EE que aun no se ha recuperado.
  `make test-audio` separa independientemente los bytes por voz y compara
  todo el PCM de dos vueltas de `0x3004` y A/B/B de `0x3000`, incluidos
  bloques finales parciales, fronteras de lectura y continuidad del predictor.
  Conserva la regresion mono de `0x3200` y contrasta la playlist contra el
  avance vblank original, cubriendo las ocho pistas y la exclusion de cuatro.
  Audio y RMS pasan tambien ASan/UBSan. El menu rellena el stream en un hilo
  independiente con doble buffer de transferencia; el reloj musical de partida
  tambien corre separado del dibujo. **Pendiente:** confirmar la salida
  audible y la continuidad del nuevo stream estereo en Flycast o hardware.
  La automatizacion de Flycast quedo bloqueada por la proteccion de
  interaccion del escritorio; los logs de deficit anteriores no validan
  esta version del reproductor.
  En RMS, el terreno FOREST usa el master 411 de E[168]/`random_map.def`,
  no el roble fijo 349. Los graficos marcados con flag4 reciben el heading
  aleatorio original de `263A30`, compartido con la creacion del mundo vivo;
  no se alteran los angulos guardados en campanas. El render usa `2621E0`
  para respetar las variantes sin espejo, en lugar de plegarlas como si
  todos los graficos fueran simetricos. Palmas, pinos y bambu mantienen sus
  masters y biomas originales. La regresion RMS contrasta los arboles de
  Arabia/Baltic con E[168] y comprueba headings distintos en el mundo vivo.
  Las ordenes y la seleccion ahora consultan las definiciones originales
  enlazadas al maestro; las tareas y el audio de graficos usan el mismo
  banco. La ganancia KDT evita el desbordamiento de 32 bits. Se comprueba
  la emision de cues en host, no su audibilidad. Los IDs de aldeano
  `5755..5758` resuelven `0x453a..0x453d`; el selector original `188A90`
  elige el banco celta, y los cuatro cues decodifican PCM no silencioso.
- **Tecnologias (datos, no jugabilidad):** los lectores PS2 `2D2AA0` y
  `1AE5E0` permiten decodificar los 426 registros de la entrada 165 y los
  438 programas de efectos de la 166. Las pruebas comprueban costes, tiempos
  y efectos de Telar, los parches del lector original y el rechazo de
  archivos truncados. `2D3EA0` comprueba edificio, disponibilidad y coste
  antes de iniciar la investigacion; `2D3790` avanza el trabajo y `2D4110`
  restaura el coste al cancelar. Los multiplicadores y requisitos se prueban
  en host. Todavia falta conectar la cola y aplicar los efectos en partida;
  no se puede investigar desde el HUD.
- **Distribucion del HUD:** se usa la de PS2 (`24AED0`/`2432C0`, pantalla
  640x448): barra de recursos en y=-16, paneles inferiores en y=0x12F,
  panel del minimapa (segundo frame) en x=0x194 y vista del mundo en
  0x29..0x12F. El rombo del minimapa se ajusta al rombo negro del arte
  (centro ~(508,367), 202x101) y el rectangulo de camara se recorta a la
  ventana original (0x19B,0x13E,0xC5,99); el panel de informacion usa la
  ventana `106C` (0xE3,0x133,0xAF,0x9D) y la edad actual (cadenas
  0x1069..0x106C, `248740`) se dibuja en (0x1BC,0x12,0x80,0x14) con fuente 1
  centrada (fuente/alineacion supuestas). Las bandas negras de overscan del propio arte quedan fuera de
  pantalla como en el original. Los comandos de construccion usan sus iconos
  (SLP 50705, 36x36) en la cuadricula original (0x17+0x28*col, 0x137+0x28*fila). Los comandos de entrenamiento usan los iconos de unidad
  originales: `ico_unit.shp` (SLP 50730) es un SLP kind 2 cuyos registros de
  16 bytes (`u32 x|y<<16, u16 0, u16 flags, u16 w, u16 h, ...`) situan cada
  icono dentro del atlas 8bpp de 1024 px de ancho de la entrada 194 de la
  tabla de recursos del ELF (`flags & 0x10` = color de jugador en los indices
  16..23); el indice es el campo `icon` de Genie. Solo se listan unidades con
  el byte de disponibilidad master+0x42 activo (las variantes de tarea del
  aldeano quedan fuera). El coste del comando enfocado se muestra en el panel
  de informacion; el menu de partida ya incluye las 9 entradas recuperadas
  del overlay `SMENU_CD.BIN` en su posicion original (160,89), con sus iconos
  y botones del HUD. Objetivos, Tiempo, Salir, Cancelar, Registro y Reiniciar
  funcionan. Registro conserva los ultimos 51 mensajes Send Chat, consultables
  tras expirar el banner. Reiniciar confirma y recarga la sesion, incluidos
  los maestros originales; en RMS conserva semilla, mapa y civilizaciones
  resueltos, aunque despues se haya cambiado el lobby.
  Las baldosas inclinadas se dibujan como una malla estanca: cada vertice
  toma la altura maxima de las esquinas (`1CAFB0/266D20`) de las hasta cuatro
  baldosas que lo comparten, porque en los mapas generados ~1% de los
  vertices compartidos no coinciden y el estirado por baldosa dejaba grietas
  negras (2446 px en Arabia; 0 con la malla, ver `check_elevation_seams`).
  No revela zonas sin explorar. El HUD conserva barras/paneles DRS y fuentes bitmap del ELF,
  sin sustituirlas por fuentes del sistema.
  Opciones usa los recursos originales y permite ajustar scroll, volumenes
  y Mono/Estereo con OK/Cancelar. Los deslizadores usan los rangos nativos
  (scroll 100, volumenes 50, paso 5/10), autorrepeticion 250/100 ms de
  flechas y paginas, arrastre del thumb y aplicacion en vivo con
  restauracion al cancelar. Mono/Estereo cambia el mezclador maestro AICA
  mediante `spu_master_mixer`, tambien desde las opciones del menu principal,
  y se conserva al recargar el firmware; no cambia el modo mono de voces KDT.
  La salida mantiene la ganancia maestra 15 del firmware, sin cambiar los
  volumenes individuales. Faltan los demas controles y el desplegable
  visual original; la salida audible no se ha comprobado en hardware.
  Diplomacia muestra nombres localizados, civilizaciones y relaciones, pero
  no permite cambiarlas ni enviar tributos. Tarjeta de memoria muestra su
  dialogo original; Guardar/Cargar/Borrar siguen deshabilitados porque no hay
  serializacion completa de partidas (el progreso VMU es otro servicio).
  Tiempo recupera origen (162,106), fuentes 0/2, cifras, marco de tres capas
  y caja de OK del constructor. Como `2261C0`, captura el reloj general al
  abrir, no el tiempo simulado; permanece fijo hasta cerrar el dialogo.
  Foco, confirmaciones y otras partes de la composicion siguen
  aproximados. La lista de comandos de unidad conserva solo las 3 entradas
  recuperadas. Las pantallas y el reinicio se prueban en host; esto no acredita
  paridad audiovisual ni rendimiento en Dreamcast. Para exportar los dialogos:
  `AOE2DC_DUMP_MENUS=/directorio/existente make test-live-world`.
- **Verificado en vivo (Flycast 16 MiB, `Dreamcast.RamMod32MB=no`; medicion
  anterior a la reescritura de la interfaz original, pendiente de repetir):**
  `wallace_scn1` `120x120`, `spawned=1647`, `skipped=0`, `moved=3.16` casillas,
  `triggers=1`, `banner=1`, `38.6 fps`, `heap_free=4584192` bytes antes de la
  reserva principal de `ps2_live_world_t` (`sizeof=2252824`). Sin errores de
  busqueda de sonido (`sound_slots[512]`). Host + ASan/UBSan +
  `tests/test_decomp_manifest.py` + `2700/2700` casos diferenciales MIPS R5900.
- **IA de escenario y captura de ovejas (verificado en host):** el mundo
  vivo ya crea una IA por jugador `2..N` con los scripts `.per` tokenizados de
  `ALL_DATA.BIN` `[4]` (`ps2_ai_create_for_player`), la libera con el mundo y
  la ejecuta cada tick tras los triggers (`make test-ai`; `wallace-scn7_player_2`
  y `ai_petersen_rules` activos). La accion kind `0x6B` (captura de ovejas por
  el jugador) ya porta el cuerpo original `351C90` (descompilado con Ghidra):
  cambio de dueno (`vt+B8`/`vt+58`), envio al centro urbano/molino mas cercano
  (`1EC080`, `vt+B0`) y captura recursiva de ovejas gaia visibles en 7x7. El
  panel/ping/mensaje y el sonido `0x4029` quedan como no-op en el mundo sin HUD;
  la contabilidad de IA `297390` solo se alcanzaria con una seccion
  `player+1B6C`, que el mundo vivo no instala, y se diagnostica si aparece.
- **Progreso de campaña en VMU:** al ganar una misión se aplica la regla
  original de desbloqueo (`ps2_func_342C30`) y se guarda el estado en dos
  paquetes alternos por VMU (`AOE2DCSAVE0/1`). El formato está versionado y
  protegido con CRC; al cargar se elige la generación válida más reciente.
  Los fallos de lectura/escritura se notifican y el progreso de la sesión se
  conserva en RAM. La persistencia está compilada para KOS, pero aún no se ha
  validado en una VMU física.
- **Mapa aleatorio (estado real):** `src/ps2_rms.c` interpreta los 14 `.rms`
  tokenizados originales (`make test-rms`: 14/14 mapas generan un mundo vivo,
  Arabia arranca con IA y renderiza en host). **No es una descompilacion del
  generador PS2**: es un interprete que sigue el contenido `.rms` y usa ids de
  objeto fijos, por lo que el resultado puede diferir del original. *Random
  Map*, *Regicide* y *Death Match* abren ahora una pantalla de ajustes y generan
  una partida al confirmar: tipo de juego, mapa, tamano, 2-4 jugadores y
  civilizacion por cada uno de los cuatro slots visibles. El texto y los valores
  de opciones reutilizan cadenas originales del ELF; Crater Lake y Migration
  se omiten cuando hay IA, como indica la validacion nativa. El lobby `scr3_1`
  (.sin 50053, `func_003752D0`) conserva la tabla de jugadores y el resumen
  original de ajustes; su panel derecho abre el popup `scr3_2` (.sin 55004).
  El popup reconstruye las filas de dificultad, otros jugadores, tipo y tamano
  de mapa, recursos, poblacion, mapa revelado, edad, victoria y limites de
  tiempo/score; usa el fondo y las cadenas originales. Todavia no es un port
  widget por widget: faltan los desplegables nativos. Los valores nuevos se guardan en la
  configuracion, pero recursos, dificultad, edad, revelado, victoria y poblacion
  aun **no se aplican a la simulacion RMS**; el score/tiempo tampoco terminan una
  partida. Pulsar una fila de la tabla abre el dialogo
  *Civilization Setting* (clase `0x900`, constructor `0x380280`, mismo `scr3_2`):
  geometria, cabeceras y cadenas del ELF; permite elegir civilizacion, color de
  mapa (8) y equipo (-, 1..4) por jugador, con OK/Cancel/B. El color y el equipo
  se guardan pero aun no se aplican a la simulacion, y el boton Technology Tree
  (sin portar) solo se senala. *Saved Game* sigue sin portar. No validado en Flycast ni hardware.
- **Pendiente (pulido posterior):** portar el generador `.rms` fiel al original,
  audio restante de partida (mapeo de voces/streams, seleccion de pistas y
  validacion auditiva), reglas de IA estrategica `.per` completas, investigacion de
  tecnologias y cola de mejoras en partida, y validacion en hardware real
  Dreamcast.
- **Historia (`scr_hist` 50161) y Jugador (`psel` 50230):** enciclopedia y
  perfiles siguen sin portar. Pista: el ELF no contiene `scr_hist` ni `psel`;
  la pantalla "History Screen" (cadena en 0x4CB338, `hist_cd.bin`) se carga en
  el constructor ~0x258E5C y `hist_cd.bin` no esta en el disco. Sus entradas no abren pantallas vacias; el menu
  informa que no estan implementadas.
- **Opciones:** (fondo opaco `scr2`, .sin 50051; el .sin original de esta pantalla no esta localizado en el ELF) la pantalla abre desde el menu principal con volumen de sonido y de musica, mono/estereo, velocidad de scroll y taunts de audio (cadenas y ayudas del ELF). Los valores se guardan en `dc_options_get()`; la velocidad de scroll se aplica a la camara y los volumenes de sonido/musica controlan sus buses durante la partida. Las intros siguen el orden MSLOGO, ESLOGO, AGE2 y START/A/B/X saltan solo la actual. El cursor con joystick va a ~420 px/s independiente de los fps (valor estimado, no verificado contra el ELF). Pendientes: hotkeys, ajuste de pantalla, validacion completa del disco/tablas Genie y creditos.
La integracion actual enlaza 506 unidades reales de
`samuelcaldas/age-of-empires-2-decomp`
(entre ellas `drs_parser`, `resfile_stream`, `render_clip_math`, `render_blit_converter`,
`hud_*`, `screen_manager`, `tribe_app`, `game_window`) mediante
[dc_kcet_hal.c](../../src/dc_kcet_hal.c). Son archivos fuente enlazados, no modulos
completos verificados ni una medida de cobertura del juego.

Tambien se consulta `samuelcaldas/aoe2-ps2-recomp`
como referencia para limites KCET, carga de overlays y puntos de dibujo.
Su README declara que aun no es jugable; su runtime de escritorio/Switch
no se integra directamente en los16 MiB de RAM de Dreamcast.

FreeAoE se consulta para recursos
Genie, sprites y separacion del render. Es una reimplementacion GPLv3
con C++20/SFML, no codigo original PS2; sus acciones no sustituyen las
rutinas del ELF en este port.

### Codigo original contrastado

El clasificador de entrada `0x00185160` y el flujo de la bomba de mensajes
`0x00185230` se han contrastado con el MIPS de `AGE2.ELF` SLES-50282.
La tabla de entrada completa tiene 13 registros / 156 bytes; la prueba la
compara directamente con el ELF. `MSG` conserva su layout original de
28 bytes tambien en un host de 64 bits. Se prueban cola vacia, filtrado,
pulsacion/liberacion, estado entre llamadas y WM_QUIT, normalmente y con
AddressSanitizer/UndefinedBehaviorSanitizer. Tambien se comprueba que las
llamadas virtuales relean la vtable si un callback la cambia.

La cadena de campanas (`0x0021BC30`, ficheros en memoria `0x00219FB0`..,
informacion de campana `0x00188C20`.., registro de progreso
`0x00342820`..`0x00342D20` y puerta de version de `0x003322F0`) esta
portada en [ps2_campaign.c](../../src/ps2_campaign.c) y probada con los 31
escenarios del disco.

La UI usa callbacks nativos explicitos: no se presenta como una aplicacion
original construida. El constructor RGE_App, el registro de pantallas y los
overlays SMENU/MULTIM pendientes devuelven error con diagnostico, en lugar de
simular exito. Tampoco esta portado el renderizado original de notificaciones
GS. Evidencia, direcciones y bloqueos en
[la arquitectura del port](./architecture-ps2-to-dc.md).

Los menus son ahora las **pantallas PS2 originales** reconstruidas desde los
constructores del ELF: main1 (`func_002569A0`: lista, carteles de SLP 56282,
placa de titulo y caja de ayuda), Campanas (`func_00254BB0`: estandartes de
SLP 50232, etiquetas 34928+30s, descripcion 35928+30s, boton "Main Menu" con
foco inicial) y las cinco campanas cam1..cam4/cam8 (`func_002553E4` y
`func_002561F0`: banderas de las tablas 0x484D20/0x485020, nombres
34929+30(c-1)+i, fotogramas `func_002E7FF0`/`func_002E7F70`, botones
"Campaign Menu"/"Main Menu" y "Save"). Textos y fuentes salen del ELF; fondos,
paletas, botones y colores de los `.sin` del disco. Elegir un escenario
ejecuta la puerta de version (`func_003322F0`) y la lectura del mundo
(vt+0x50, `src/ps2_scenario.c`); la creacion del motor no esta portada. Multijugador, Guardar y
las opciones sin portar muestran "no portado a Dreamcast todavia".

`src/ps2_object.c` porta el despacho de creacion `func_2DCC30` y el trabajo
de construccion `func_26EAB0` (salvo los servicios de la bandera `0x800`).
Tambien porta el reset, reserva y liberacion de pools (`func_366F90`,
`func_367230`, `func_367470`) y las entradas de fabrica de tipos 20 y 80
(`func_1C2DC0`, `func_2D5E60`). Se conservan las capacidades originales,
la reutilizacion de huecos y las llamadas a inicializadores/destructores;
**no estan instaladas las clases completas**. Si falta el
inicializador, la fabrica devuelve error y revierte su reserva, no entrega
un objeto vacio. Las pruebas usan dobles de esos metodos, no una partida.
Estas rutinas aun no se invocan desde el menu.

El registro nativo de identificadores porta la busqueda `func_332E60` y
la seleccion `func_332EA0`, con 10.000 entradas, recorrido circular y modo
de id forzado. Coinciden con MIPS 2330 selecciones; si la tabla esta llena,
DC notifica el fallo en lugar de devolver un indice fuera de rango.
Las listas densas (`func_1EBA00`, `func_1EBAA0`, `func_1EBB10`) y los dos
juegos de contadores de jugador (`func_207AB0`, `func_207C30`) coinciden
con 630 y 672 estados MIPS: retirada con intercambio, bloqueo de retirada,
alias de unidades, alternativas de edificios y aritmetica de 16 bits.
Las listas enlazadas `func_1ECAE0`/`func_1ECA30`, necesarias para las
membresias TRIBE, coinciden con otros 390 estados; gestionan nodos nativos,
sin apropiarse de los objetos.

El alta/baja RGE de jugador (`func_2077B0`, `func_207890`), la
insercion/retirada mundial (`func_332F60`, `func_333000`) y la reasignacion
(`func_264120`) coinciden con 768 estados MIPS adicionales. Esta cadena usa
los cuerpos RGE nativos reales, no dobles de sus llamadas virtuales.
Conserva las tres listas del jugador, sus contadores y el orden reentrante
de las colisiones con id forzado. Los overrides TRIBE con IA/listas
especiales tambien estan portados y contrastados, como se detalla abajo.
**Siguen pendientes las clases y su conexion al mundo**: estos componentes
no construyen el mundo ni hacen jugables los escenarios.

El cambio de bandera `func_26A540` coincide con 504 transiciones MIPS,
incluidas retirada/reinsercion en las listas RGE reales y sus contadores.
Conserva las ramas del bit 2 y no sustituye las notificaciones TRIBE.
El generador original ya no depende de `rand()` del sistema: sus entradas
SDK y de juego coinciden con 33537 extracciones MIPS, incluidas las semillas
con bit alto y los alias que comparten estado.

La inicializacion de recursos del objeto (`func_264220`, `func_264290`)
coincide con 1500 estados MIPS: ultimo almacenamiento modo 0 y efectos
modo 1/2 a traves del propietario. La actualizacion base RGE
`func_204160` coincide bit a bit en 4096 casos float32 finitos.
El prerrequisito de destruccion `func_2643C0` devuelve los almacenamientos
modo 2 de id no negativo en orden, negando la cantidad float32 mediante
el metodo real vt+0x7C del propietario. Coincide con 2500 estados completos
contra MIPS, incluido el metodo RGE original; no instala ni llama al
destructor de objetos.
El override TRIBE `func_2E2A00` y su recalculo `func_3330A0` tambien estan
portados, sin sustituirlos por RGE: 1544 casos MIPS comprueban estadisticas,
diplomacia, mascaras, notificaciones y cambio de aplicacion entre paneles.
El modo conserva los 32 bits antes de sus comparaciones de byte.

Tambien estan portados 11 cuerpos completos de la cadena de destruccion:
enlaces de hijos (`268980`/`2689C0`/`268940`/`2685C0`), cadena de
obstrucciones (`1EE720`), retirada de seleccion (`205F70`/`206010`),
referencias pendientes (`316010`/`317410`) e indice por categoria
(`328230`/`328300`). Coinciden 11777 snapshots completos con el MIPS;
se conserva el orden de los despachos, swap-last, bits opacos y frees.
**No esta instalado el destructor completo ni hay callers de partida
para estos servicios**: no se anuncia seleccion ni movimiento jugables.
Sus consultas reales de adjuntos `268530`/`268590` coinciden ademas en
1650 snapshots MIPS completos, sin hooks: `f1C` suprime el conteo, no la
indexacion; el indice conserva los32 bits, incluidos negativos/extremos.

Los servicios de sprites necesarios para la niebla ya incluyen copia real
de cadenas (`182550`), destructor (`1820F0`) y consulta/cambio de fotograma
en sprites, listas y objetos. Coinciden 1152 snapshots completos con MIPS,
incluidos los pools, RNG, casillas marcadas y orden de liberacion.
La copia reconstruye la animacion y fusiona graficos duplicados; no copia
su estado temporal. Los bytes de visibilidad `03/90/91` del master tambien
coinciden con los 8183 registros originales de las 14 civilizaciones.

Esta implementado ademas el ciclo de ghosts tipo25, su fabrica y las
transiciones originales de estado/visibilidad (`1A9F40`, `1AA370`,
`1AA8A0`, `1C48C0`, `267EB0`, `268070`, `268200`, `267DD0`, `267E60`).
Coinciden 764 llamadas MIPS sobre 466 fixtures distintos, repartidos en
ocho procesos sin solapamientos. Los bytes de color76/78 coinciden tambien
en los 8183 masters, incluido el override original de clase5.
Las pruebas nativas, ASan/UBSan y la compilacion SH-4 pasan.
**No se ha instalado una clase ni conectado estos servicios a una partida.**

La retirada original de grupos (`333B30`, `1B8910` y sus dependencias)
esta portada en [ps2_group.c](../../src/ps2_group.c): 4824 casos MIPS verifican
clasificacion, listas, registros de40 bytes, scratch compartido y vt+23C
real. El destructor base `2637C0` y su wrapper `2639D0` ya componen esos
servicios, sprites, seleccion y registros en pruebas nativas sanitizadas;
el contraste compuesto pasa 2882 casos de borrado indexado `1D09C0`,
incluidas 1131 ejecuciones de los destructores reales. Se corrigio un
detalle detectado por el original: con tile.f0F!=0, el cuerpo conserva
el puntero a casilla. El wrapper base no sustituye los destructores de
clases derivadas/pools.

La limpieza de solapamientos de edificios `30FF80` tambien esta portada:
894 casos MIPS comprueban filtros de clase/vida, limites estrictos,
conversiones signed16, modo7 frente a263 y fuerza de32 bits. Se ejecutan
`267DD0`/`268200` o `1D09C0`/`2639D0` reales, no observadores ficticios.
Otros48 casos verifican directamente el destructor, con y sin supresion
espacial, sprites, grupos y seleccion. Las pruebas nativas sanitizadas
incluyen borrar dos objetos heap consecutivos por swap-last.
Siguen pendientes los inicializadores/clases completos de edificio80.

Los eventos originales `27B6B0`/`27B700`/`27B950` estan portados en
[ps2_event.c](../../src/ps2_event.c): 13501 snapshots MIPS/C, cuatro shards
disjuntos y ningun hook. El allocator busca timestamp0; solo kind11
activa la poda, no kind12. Se conserva incluso la reutilizacion de un
registro enlazado con reloj0; no se normaliza el comportamiento original.
Las pruebas estrictas, ASan/UBSan y SH-4 pasan, sin clase de jugador instalada.

El control de tecnologias y sus programas de efectos estan portados en
[ps2_technology.c](../../src/ps2_technology.c):34073 casos MIPS/C, cuatro shards
disjuntos y cero hooks. Incluye la cadena real `1AED60`/`1AEAE0`,
deshabilitado de investigaciones antes del segundo pase, recursos,
los selectores originales de los opcodes0/4/5, veinticuatro metodos de
atributos master, siete de objetos y cinco servicios de carga adjunta.
Incluye las herencias reales TRIBE70/80; no usa callbacks de atributos.
**No es un motor de tecnologias completo**: faltan el opcode3 y la
clonacion derivada; la copia base `1C6C20` si esta portada completa.
En la partida viva tampoco estan enlazados los estados privados ni los
programas de efectos. Los jugadores de una misma civilizacion comparten
definiciones master: modificarlas directamente contaminaria al otro jugador.
Hay que resolver su propiedad y enlazar los servicios nativos antes de
habilitar investigacion; el stub instantaneo no se expone en el HUD.
Vision rectangular no vacia desde efectos tiene prueba nativa,
no contraste MIPS integrado de vision activa. Las dependencias ausentes
fallan explicitamente, conservando los efectos anteriores; no se instala
un callback vacio ni una clase.

El registro TRIBE `2E14C0`/`2E15D0` incluye ahora sus metodos AI reales
vt+48=`2A5EA0` y vt+4C=`2A5F10`: BuildAI, ConAI, TacticalAI, InfAI,
busquedas, recursos y grupos. Pasan13324 casos MIPS compuestos sobre76
cuerpos originales, en ocho shards disjuntos; los unicos hooks son
asignacion/liberacion SDK. Las pruebas nativas, ASan/UBSan, HAL y SH-4
integradas tambien pasan. Se usan vistas prestadas del estado real:
`f980` referencia `strategic_numbers[74]`, no una copia independiente.
**Falta enlazar esas vistas al jugador/AI construidos por el mundo**;
no se instala una vtable parcial ni se anuncia gameplay.

Los cuerpos base `263700`/`263A30`, de tipo20 `151A80`/`151BB0`
y de tipo30 `1DBEA0`/`1DC180`, tipo40 `139A10`/`139C80`
y tipo50 `194C60`/`194E90` ya enlazan esos servicios reales:
944 snapshots completos contra MIPS
incluyen recursos, registro de 10000
slots, listas/contadores RGE, graficos, RNG, movimiento, obstrucciones y
despacho de sonido de creacion. Se conservan el reset parcial, enabled de
32 bits y el clamp aleatorio del heading base. Tipo30 conserva ademas
el angulo continuo aleatorio flag2 sin ese clamp y su refresco final.
La fabrica `2641D0` y el
inicializador `1820D0` crean listas reales, retiran flag1 y vuelven a dar
de alta el grafico de reposo en los pools originales. El id sonoro se lee del archivo
y se contrasta en los8183 masters. Las clases completas y sus variantes
TRIBE siguen pendientes; no se instala una vtable parcial ni se conecta
esta interfaz prestada a una partida.

Las fabricas de listas de acciones `3668C0`/`366980` y sus despachos
`139D40`/`273320`/`36A840` usan los4200 slots originales.
108 snapshots completos verifican primer hueco, reutilizacion, ultimo
slot, agotamiento, tags signed-byte y la seleccion real de tipos1/2.
Los constructores40/50 conservan sus resets parciales y el orden del
padre; el agotamiento se diagnostica, sin simular una lista valida.
Esto aun no ejecuta acciones, ordenes ni combate.
El vaciado `139580`/`138D10`/`138AB0`/`139E10`, la limpieza base `13B820`,
sus referencias `13BF50`/`13C010`, los contadores `269030`/`269060` y las
liberaciones de pools ya estan portados en [ps2_action.c](../../src/ps2_action.c).
Coinciden1264 casos MIPS compuestos en ocho shards disjuntos, sin hooks,
con listas anidadas, objetivos vivos y los metodos RGE reales.
Se conservan los enlaces de nodos liberados, los ids almacenados y el
orden de los efectos previos a un error; las clases derivadas siguen
necesitando sus propios metodos, no los no-op de la clase base.
Las transiciones de almacen de edificios `26C1F0`/`26C2D0` pasan otros768
casos compuestos: modos>=4, ids signed16 y limpieza del recurso transportado4
mediante el verdadero setter `268F40`.
La retirada `26C360` encadena ese despacho real, vaciado de acciones,
retirada del footprint y borrado del flag8000. Pasan360 composiciones MIPS
sin hooks; la fixture presta explicitamente el setter RGE, no construye una
clase80 ni sustituye su setter pendiente `26C600`.
La consulta densa `1EC350`, necesaria para ese setter, pasa1470 casos
y1702 snapshots regionales completos en cuatro shards disjuntos:
ids signed16 frente a peticiones word, estado low8, sentinel exacto-1,
empates/NaN y listas de300 objetos, sin sustituir sus callees regionales.
El lector `2D54D0` conserva tambien174/176/1B1 y la referencia sonora168;
coinciden los8183 masters de14 civilizaciones. Es un id serializado,
no un puntero sonoro cargado ni una construccion de edificio.
**Estas vistas prestadas aun no construyen ni ejecutan las clases de acciones.**
El contador por clase `272A90` coincide en9324 snapshots adicionales:
escribe directamente recursos37/40, sin reemplazarlo por vt+7C.

El estado comun de comportamiento `1460C0`/`146140`/`146320` ya conserva
sus buffers propios, referencias prestadas a rutas/puntos y temporizadores
aleatorios originales:328 snapshots completos y108 de temporizadores.
El pool de1260 slots coincide en122 snapshots completos, incluido el
reset sin liberar payload, el reciclaje LIFO y la limpieza solo de tags
no cero. Los once inicializadores de subtipos y su dispatcher `2C3040`
coinciden en1842 snapshots adicionales: listas ordenadas, ramas de
jugador/master, coordenadas y consumo exacto del RNG.
El byte master+160 y el selector signed-word master+158 se leen del archivo
real. La fabrica C8 `276D50` coincide en3270 snapshots completos:
libera el comportamiento anterior y ejecuta la seleccion/asignacion e
inicializacion originales, conservando los payloads locales independientes.
Son vistas de inicializacion sobre estados preconstruidos: faltan los
constructores de las interfaces completas, su ejecucion y su conexion al
mundo; esto aun no permite jugar.

Los inicializadores tipo70 `272C20`/`272E80` coinciden en1024 snapshots
compuestos con sus padres, fabrica C8 y pools reales. Se contrastan tambien
los recursos, costes, registros, graficos, limpieza y RNG. El propietario
RGE del fixture no sustituye al jugador TRIBE: las clases completas siguen
pendientes. El cuerpo tipo80 `26BA70` ya encadena el inicializador70 y
los servicios reales de estado, grafico, terreno, obstruccion, overlap,
fabricas de hijos y tres listas de accion. Hay una prueba nativa de la
rama de clase51 con pool80 y mapa regional real. El constructor
`26B360` tambien hace sus resets, llama al cuerpo anterior cuando
enabled!=0 y registra la huella contra el plano de visibilidad compartido
cuando el gate original lo permite (tambien con enabled=0).
La rama disabled coincide en1024 snapshots MIPS de958 words, en ocho
procesos, incluyendo los200 slots de huellas y el plano compartido:
257 inserciones y767 retornos sin insercion, sin hooks de motor ni SDK.
`26BA70` conserva el master/owner originales para las fabricas de hijos
y recarga el estado vivo tras callbacks; pruebas nativas/sanitizadas
cubren sustitucion de ambos e IDs negativos invalidos.
El fixture enabled usa el setter RGE `268200`, no el virtual real de
edificios `26C600`: su cadena con `273970` sigue pendiente de port y
contraste. No se ha instalado la vtable de edificios ni hay partida jugable.

El cambio base de propietario `267530` conserva la proporcion de HP,
recursos, registro, seleccion de grafico y evento original. Coincide
en896 casos MIPS con30.667 words por snapshot y ocho procesos:452
transferencias y444 no-op por master destino ausente. Compara los10.000
huecos del registro, seleccion y ambos buffers de visibilidad completos.
Incluye state2 con LOS cero o positiva usando las tablas originales:
96 retiradas de seleccion y68 transferencias con vision positiva sobre
tiles ya explorados. Ejecuta los helpers RGE reales, sin hooks de motor
ni SDK. El reset de objetivo `14BCE0`, dependencia de la cancelacion
de ordenes `1950D0`, coincide tambien en256 casos MIPS con repeticion.
La notificacion de exploracion nueva, el override de edificios `26DE90`
y los callers/clases completos siguen pendientes. Las pruebas nativas/
sanitizadas y la compilacion SH4 pasan; el CDI restringido no se ha
modificado.

El vt+34 compartido de graficos de dano `266430` (RGE, tipo70 y
edificios) y la proyeccion `1D0350` coinciden en1024 casos MIPS
(14.336 pasos de HP, ocho procesos) con pools reales de nodos/sprites,
listas, tiles3x3 sucios y RNG: 729 altas `182610`, 1043 bajas `1827B0`,
369 proyecciones y860 llamadas vt+4C registradas en la frontera de clase.
Solo se usa shim de memset; la prueba nativa cubre modo2, restauracion
del grafico standing y no-ops.

Helpers de cambio de dueno y destruccion: `207DB0`/`2E00D0` (limite de
poblacion/atributos, 4096 casos MIPS), el reset de cola `150F50` (4096
casos, cancelacion 0x1FA y vt+5C) y la familia vt+358/vt+80
`26E710`/`26E750`/`2742C0`/`2796E0` con TRIBE vt+158 `2E1870` sin IA
coinciden en3072 casos MIPS (ocho procesos) con seleccion, bits de
jugador `26A540`, reembolsos RGE reales `204160` y division EE saturada;
la vt+7C de edificios `26C360` sigue siendo frontera registrada.
El cambio de dueno del tipo 70 (vt+58 `274970`, con `13AB90` para la
clase 1) recolorea fD0, mueve el objeto entre listas de jugador, escala
hp por el master nuevo, reinicia la cola con `150F50`, notifica vt+168 y
aplica el limite 0x46; coincide en 3072 casos MIPS (ocho procesos).
La vt+B8 de edificios `270EF0` (con `1950D0`/`13AA40`) y la cancelacion
de produccion `270530` (reembolsos `2E04D0`, `2E6C60`, `26FF60`) coinciden
en 4096 casos MIPS.

El buffer vectorial `1DEDB0`/`1DED60` y su dispatcher `369AA0`
coinciden con240 snapshots MIPS. Los pools de rutas ya conservan768
pares,960 cadenas y960 nodos:114 snapshots completos contrastan
asignacion, bitmaps, referencias signed-byte, liberacion recursiva y
la lista del mundo. Se preserva la referencia de cadena cuando el
contador sigue positivo y el gate world+31; no se reemplazan por
`free` opacos. El asignador contiguo `1FC8C0` completo coincide en3424
snapshots de bitmap, y `145D00` en135 pools completos de800 puntos.
El crecimiento vectorial de nodos `1FDE40` coincide en747 snapshots
adicionales, incluida la capacidad signed-byte, su truncado y los arrays
propios liberados realmente. Esto aun no incluye busqueda de rutas ni
construye un mundo. Los servicios sin llamadas activas se eliminan al
enlazar con `--gc-sections`; compilar estas vistas para SH-4 no acredita
su conexion a una partida ni un cambio de jugabilidad en el CDI.

El registro original de huellas de edificio `1ECBD0`/`1ECBF0`/`1ECD00`
coincide en406 operaciones y snapshots completos de sus200 entradas
contra el MIPS: filtro de propietario, duplicados, capacidad, referencia
alternativa segun tipo/C6 y borrado con intercambio. Es un servicio
prestado; no conecta aun el inicializador de edificios a la partida.
La inicializacion y limpieza de las listas enlazadas del jugador
`1EC970`/`1EC9E0` conservan el orden de liberacion de nodos sin liberar
objetos, tambien contrastado contra MIPS.
Las transiciones `26E940`/`26E9C0` retiran y reactivan la obstruccion,
actualizan ese registro y guardan el reloj real del mundo. Coinciden
802 snapshots compuestos con sus llamadas MIPS reales; se comprueba
tambien la recarga del reloj despues de un callback original.
La celda registrada pertenece al plano de visibilidad, no al de
obstrucciones. Son servicios del futuro inicializador tipo80, sin clase
parcial instalada ni nueva jugabilidad.
La consulta espacial `1D1100` coincide en3012 snapshots completos:
primer objeto de clase signed, argumento full-word y ningun filtro
adicional de propietario o estado. La compatibilidad regional `334F00`
coincide en248 snapshots: compara los grupos <=0 y positivo/unordered,
no la igualdad de los costes. Estos servicios no instalan por si solos
la orientacion de vecinos en una clase ni una partida.
El pool `1D81C0`/`1D81E0`/`1D8340`/`1D8160` y la FIFO regional
`333EC0`/`333F40` coinciden en2622 snapshots compuestos con sus callees
MIPS reales. Se contrastan tambien el orden de malloc/free, la reserva
original4x, slots stale, retornos duplicados y la reutilizacion de nodos.
El relleno `334B30` y el etiquetado `334520` coinciden en69 snapshots
regionales completos, con207 estados compuestos del pool/FIFO/heap.
Conservan el orden izquierda/arriba/derecha/abajo, el origen no marcado
por el relleno, los bucles width/height cruzados y el reinicio del id255.
Se diagnostica una lectura rectangular fuera de memoria del original,
conservando exactamente el estado previo al error.
Las consultas y marcas `334710`/`334A30`/`334990` coinciden en625 snapshots:
id==count aceptado, ids low-byte, productos word con wrapping,
primer puente dirigido y matrices compartidas, incluso alias con el
conteo o las etiquetas. La marca conserva el limite WIDTH en ambos ejes
y no filtra el id vecino.
`334770` genera ahora esas matrices:16 snapshots completos contra MIPS
conservan los dos borrados exactos de9216 bytes, los nueve vecinos y
los puentes. Incluye un mapa200x200 con97 regiones donde el original
sobrescribe flags a traves del backing compartido; el nativo reproduce
esa escritura. Los accesos a metadata de punteros PS2 se diagnostican,
no se simulan con arrays ampliados.
El borrado `334430` y constructor completo `334220` coinciden en20 registros
de60684 bytes y60 estados compuestos de heap/pool. El owner nativo conserva
etiquetas, costes, conteos y backing compartido; solo presta el mapa.
La cache `3357B0`/`335920`/`335960` conserva los16 registros fisicos compartidos:
dos caches sobrescriben y limpian el mismo banco, no copias independientes.
Las consultas de objetos `269E50`/`269F30`/`269FF0` y getter `334FC0`
coinciden en25 snapshots completos con sus callees reales, incluida `123350`.
Conservan el unico indice no cacheado -1, referencias stale y el distinto
tratamiento de coordenadas negativas entre las dos consultas de tiles.
La busqueda general `1D0F00` coincide en1260 snapshots compuestos: id signed
contra argumento full-word, filtro de estado, objetivo exactamente -1,
distancias float32 sin fusion host, NaN, empates y generacion regional
incluso antes de consultar un tile vacio. La cadena completa alcanza1327
estados de banco/cache y1329 de heap/pool contrastados.
`26E230`/`26E560` coinciden en1030 busquedas de ocho vecinos y1031 estados
de orientacion/propagacion, con2586 despachos ordenados de los cuerpos
reales `26EE70`/`1DCF10`/`26A680`. Incluyen las256 mascaras, las alternativas
id117/clase39, el primer match extranjero que bloquea candidatos posteriores,
coordenadas signed-short, duplicados y propagacion full-word256.
Los tests C comprueban tambien el cambio de propietario/mundo durante
refresh: la recursion debe resolver el mapa nuevo, no una vista capturada.
Native/ASan/UBSan/HAL/SH-4 correctos. Siguen sin instalarse la clase tipo80,
el mundo y sus callers: no es una busqueda de rutas ni gameplay activos.

Los servicios de terreno `1D1CC0`/`1D00C0` conservan las17 listas de
overlays, el reciclado de nodos y el marcado por prioridad en orden original:
680 y7054 estados completos coinciden con MIPS, incluidos los6561 patrones
de vecinos y la parada inmediata en el primer vecino de mayor prioridad.
`1CF350` coincide en6152 consultas completas: conserva el corte en33,
los flags no booleanos y coordenadas signed16, sin resolver el alias.
Son vistas de almacenamiento real prestado, no un constructor de mapa
ni un renderer. El cambio completo `1CF9B0`, su notificacion `1CDF30`,
los wrappers de edificio `270A20`/`270BA0` y el validador `1C7860`
ya estan portados en [ps2_terrain.c](../../src/ps2_terrain.c): 18300 snapshots
ELF/C coinciden en ocho procesos independientes. Conservan poblacion,
RNG, creacion/eliminacion reales, overlays, clipping, niebla y terreno
diferido. El vt+3C de colocacion debe ser el real de cada master: el
override de edificios `2D6290` no se sustituye por `1C7860`.
Las pruebas nativas sanitizadas y SH-4 pasan; no hay clase/mapa de
partida instalados.
El constructor de bitmap de overlay `25DBF0` coincide en808 estados
completos de registro/heap/entrada/asignacion: empaquetado, offsets low16,
huecos, flags previos, filas signed y tamanos word con wrapping originales.
No se instala una clase de bitmap ni se sustituye su destructor `25DE30`
por la liberacion nativa del buffer que posee este constructor.

El puente `ps2_object_master_table_load` ya construye tablas nativas de
metadatos desde una entrada real de civilizacion: ids/alias, clase, vida,
tiempo/local de produccion, `f77`, almacenamientos, costes/modos,
master+148 y campos de edificio. Del lector original `2D54D0` se conservan
ademas la referencia grafica16C, el signed-short170, 1A2/1B0 y los cuatro
ids178 con sus pares float32 en180/190. La seleccion de alternativa
sigue usando solo el primer id; no se construye todavia el edificio.
De `1C5E50` se conservan tambien el byte40 de solapamientos y los floats
4C/50 usados por el pintado de terreno, distintos de los tamanos20/24.
Las clases5/31/33 fuerzan byte40=0 como en el original; se preservan
los bits float32, incluidos sNaN y signed-zero en el test de carga.
Sus 8183 definiciones coinciden con los lectores MIPS de las 14
civilizaciones, hasta EOF; incluye los tiempos sobrescritos por
`func_2D7050`, incluida la sobrescritura del segundo coste2/100/modo1
para sus veinte ids especiales. Conserva los huecos de la tabla y deja sin fabrica los tipos
todavia no portados. **Es un puente de datos, no el constructor completo de
civilizacion/jugador ni una transicion a partida**: faltan la conexion al
mundo, las clases completas y el bucle original.
La representacion nativa ya conserva la base completa0xA4, incluidos
los registros de dano completos, sin imagen empaquetada paralela.
`1C6C20` conserva la identidad destino, las mutaciones del origen y
el alias original de `+7C/+80`:2880 copias y8183 masters coinciden
con MIPS,11063 casos disjuntos, sin hooks de motor (solo calloc SDK).
Las14 civilizaciones contienen5928 registros de dano; cada tabla posee
los suyos, requiere zero-init antes de la primera carga y debe permanecer
inmovil. Ningun clon puede
sobrevivir a su release/recarga. Las referencias cargadas se enlazan
como punteros reales o permanecen explicitamente NULL, nunca como ids.
**No son los constructores derivados ni vtables completas instaladas.**
Las copias de datos20/25/30 `1C2ED0`/`1C49E0`/`1C5850` conservan ya
sus extensiones completas originales0xA8/0xA8/0xC8 y las referencias
graficas reales o NULL. Coinciden28850 casos MIPS nuevos, incluidos
origen/destino completos, alias y las14 civilizaciones; pasan11063
regresiones de base y34073 de tecnologias, sin hooks de motor.
La familia40 `1C2740` conserva tambien sus228 bytes originales completos,
incluidas tareas y sonidos prestados. Otros28360 casos MIPS sin hooks
verifican lector, copia y comandos:6040 prefijos40 completos por modo,
extraidos de registros50+ reales (el archivo no tiene registros40 sueltos),
y el recurso171 completo,750 slots/720 listas/942 comandos. Se repiten
las73986 regresiones anteriores con el ABI actual. La liberacion `2CC1A0`
pone el contador a cero incluso sin array, como confirma su salto original.
Las copias50+, los selectores de upgrade y opcode3 siguen pendientes.
La carga de metadatos de civilizacion ya conserva tambien su cabecera y
recursos iniciales: las 14 cabeceras y los 2646 valores float32 coinciden
con `func_1EB2B0`/`func_2DBAB0`. Se pueden cargar desde el archivo por
indice, sin sobrescribir el staging de un escenario abierto; son datos
propios con liberacion explicita, no jugadores activos.
La sesion nativa posee ya tambien el recurso171: enlaza las listas por
`master.id` y las referencias graficas de masters/comandos con el banco
real cargado. Civilizaciones y comandos se liberan antes de ese banco;
los sonidos siguen sin enlazar. Las pruebas nativas y ASan/UBSan cubren
fallos de carga, sesiones independientes y supervivencia al cierre del
transporte. **Son datos de comandos, no ejecucion de ordenes ni partida.**

La sesion nativa posee tambien las tablas de terreno del recurso169,
seleccionado por el descriptor original de `32F3E0`: 20 bancos de32
costes float32 y efectos de cuatro words signed. Cuatro snapshots contra
el cargador MIPS verifican el recurso real y los bancos vacios/dispersos,
incluidos NaN sin conversion, tokens y lecturas/reservas originales.
Se liberan con la sesion y no dependen del transporte tras su shutdown.
Un efecto PS2 sin banco de costes se diagnostica, no se usa como puntero
nativo. Esto no construye el mundo ni su cache regional.

La carga grafica nativa ya conserva los metadatos de los 5024 graficos
y sus 10828 enlaces delta, contrastados con `func_261920`/`func_261E20`
hasta EOF. No hereda el limite de cuatro deltas del renderer anterior.
El constructor de sprite animado (`func_183780`) coincide con 1800 casos
MIPS; su pool original de 6000 entradas tambien esta portado. Comparten
el generador original con el HAL. **Esto aun no proporciona las clases
SLP/sonido, el renderer ni una partida ejecutable.**
Tambien estan portados el calculo original de frame/espejo
(`func_2621E0`: 6352 casos de limites y 20608 direcciones reales contrastadas)
y el pool de 10000 nodos (`func_183150`/`func_1831B0`/`func_183210`:
14 snapshots completos y 10004 intentos de asignacion contrastados con
MIPS). Son prerrequisitos del renderer, no un sustituto de este.
La actualizacion temporal original `func_1839D0` conserva avance,
velocidad, repeticion y one-shot: 3072 snapshots en el modelo float32
del comparador, no una certificacion de la FPU EE fisica. La invalidacion
de tiles `func_1C9E00`/`func_1C9F00` tambien esta portada: 21609
rectangulos y tres resets contrastados byte a byte. La altura y el
footprint de objetos ya alimentan esa invalidacion; la retirada y
actualizacion de listas de sprites tambien usan las funciones reales,
con 480 snapshots de listas, sprites, nodos y tiles contrastados.
Su limpieza y adopcion de cadenas conservan el propietario y coinciden
en otros 200 snapshots con los cuerpos originales.
La fabrica `263450` y el alta `182610` ya usan pools originales de 4000
sprites estaticos, 6000 animados y 10000 nodos: 180 snapshots completos
contra MIPS. Conservan orden por byte bajo, referencias con wrap, payload
reutilizado e invalidacion previa al lookup de duplicados. Solo la rama
estatica despacha sonido al inicializar; no hay reproduccion fingida.
El reemplazo de grafico `2673D0`/`1DC9D0`/`279060` y su dispatcher
`367FA0` ya usan esas listas y el refresco real de orientacion:
1568 snapshots completos coinciden con
MIPS, incluida la excepcion de clase27, el grafico previo, el fallback
real del master y la retirada flag100 por el word opaco master+15C.
Ese word se lee del archivo y se contrasta con los lectores originales
en los 8183 masters. Se conserva la orientacion al reemplazar en `279060`;
no se instala una clase parcial ni se acredita renderer o playback.
Las conversiones SDK compartidas coinciden en 26144 casos con sus cuerpos
MIPS, incluido el decodificador original de float32, sin sustituir sus llamadas.
Los arrays de ocupacion de tiles y sus cuatro pools originales tambien estan
portados: 775 snapshots coinciden con MIPS, incluidos crecimiento, reutilizacion
LIFO, duplicados/NULL, limite de 250 y retirada con intercambio del ultimo.
Conservan el tile de 28 bytes usando punteros nativos externos; la base de
movimiento `266D20` ya los usa, pero falta un constructor de mundo completo.
El ajuste original de elevacion (`267380`/`1DD650`/`367F60`) conserva el
modo del master y el flag 0x20: 37632 snapshots contrastados con MIPS
en el modelo de comparaciones flotantes del host.
La visibilidad nativa porta inicializacion/reset, consulta de mascaras y
retirada rectangular: 7613 estados completos y 2646 consultas coinciden
con MIPS. La retirada circular usa las dos tablas originales de 21 radios:
904 registros y 45 selecciones contrastados, mas 2208 estados completos,
incluida la geometria sin recortes en 48x48; no genera circulos aproximados.
La cadena de retirada de vision de objetos y edificios
(`268C30`/`26DA20`/`368AB0`) coincide en 1671 estados, con las conversiones
SDK, LOS, excepcion de master112 y paridad del flag0x4000 originales.
Las colas originales de descubrimiento coinciden en 252 estados, y la
exploracion permanente rectangular (`1384C0`) en otros 480, incluidas las
colas reales del propietario y del jugador actual aliado, sin callbacks vacios.
Las consultas de ancla/limites de regiones del terreno (`1CA560`/`1CA670`)
coinciden en 10826 estados con los cuerpos MIPS; aun falta construir
la tabla de regiones en el mundo activo. Su productor real `1CA7F0` y
el append `1CAC00` ya coinciden en 2567 estados, 2112 consultas de metadata
producida y 44 buffers completos: sin recortar limites ni inventar regiones.
La notificacion TRIBE de exploracion (`2E6EA0`) ya ejecuta su cadena real
`2959F0` -> `1C1A80`; tambien estan sus consultas y origen de cuadrante.
Coinciden 3641 estados completos de buffer/AI/jugador, sin callbacks vacios.
Esto aun no construye una AI ni conecta la notificacion al mundo activo.
El alta visible rectangular `138040` coincide en 1152 estados completos,
incluidas colas/estadisticas y los 256 counts. A diferencia del circulo,
el rectangulo original no notifica a la AI ni consulta regiones.
El alta circular `137AA0` tambien coincide en 586 estados completos:
ejecuta las notificaciones AI reales, regiones producidas por `1CA7F0`
y exploracion anidada, sin callbacks de sustitucion.
La cadena de alta de vision de objetos/edificios (`268A60`/`26D960`/`368A70`)
coincide en 177 estados completos y retornos. Se conserva incluso que el
edificio sin flag0x4000 fuerce rectangulo al revelar, pero no al retirar.
No sustituye sus contadores por la niebla simplificada anterior; sigue pendiente
la integracion de mundo/movimiento y los inicializadores completos.
Aun faltan el mundo activo completo, su conexion a los sprites y el renderer original.
Del gestor de obstrucciones estan portados `1EE5A0`/`1EE660`/`1EE700`:
912 estados de casillas/callback y 912 enlaces coinciden con MIPS.
Usan su propio plano, conservan el byte bajo y propagan al callback los
cuatro limites originales; no se confunden con visibilidad. El pool real
`1F2320`/`1F24A0` coincide en 66 snapshots completos de 20000 records y
15024 asignaciones, incluida la reutilizacion del buffer embebido al crecer.
La insercion/actualizacion jerarquica `1EDA80` coincide en 3007 snapshots
completos y 6 geometrias producidas por el constructor MIPS real.
La retirada `1EDF20`/`1EE780` coincide en 1345 snapshots, incluida su
lectura del record despues del callback, distinta del alta, y la categoria0.
Los bytes originales `master+82/+83` se conservan en los 8183 masters.
Son servicios contrastados con vistas nativas, no constructores completos
del mundo/path manager; la partida original sigue pendiente.
Los filtros `1EE540`/`1EE850`/`1EE8C0`/`1EE8F0` y el registro de resultados
`1F0290` coinciden en2185 casos MIPS completos, sin hooks. Incluyen costes
NaN, flags de32 bits, punteros reales al colector y limite antes de leer
el payload. Pasan las pruebas nativas, ASan/UBSan y SH-4, incluida la
integracion con el master completo, HAL y la generacion del CDI.
La consulta `1EF900` y sus escaneos `1EFF50`/`1F1520` ya conservan el
recorrido jerarquico original, orden, duplicados y punto frente a segmento;
no se sustituyen por una busqueda plana. Sus seis cuerpos geometricos
coinciden en8300 casos MIPS. Otros1640 casos verifican las consultas y
`1DD7E0`/`1DD980`, el filtro de edificio `271500` y la alianza `202B90`, con todos
sus callees reales y sin hooks. Incluyen el limite25 del chequeo de espacio,
radio/exclusiones compartidos y ambas consultas reciprocas de diplomacia;
la fila `player+BD8` no se confunde con las relaciones LOS de `+C00`.
La variante `1DD980` conserva la lista de exclusiones prestada cuando su
longitud es positiva; en otro caso usa el id propio en `gp-7548`, distinto
del scratch `gp-7550` de `1DD7E0`. Sus208 casos incluyen la lista aliasada
al contador de resultados: no se hace una copia que altere la semantica.
Pasan pruebas nativas, ASan/UBSan y compilacion SH-4 estricta. El modelo
float32 no certifica excepciones FPU EE. **No instala mundo/clases ni conecta
todavia estos servicios a una partida original o ejecucion de ordenes.**
La integracion general y el CDI de esta tanda estan verificados. Los
entrypoints de consultas/copias sin caller de partida no se retienen en
el boot; no se fuerza su inclusion para aparentar integracion jugable.
La siguiente pieza,2699A0, ya reproduce la busqueda de perimetro original:
50 intentos, RNG compartido, margen0.01, outputs aliasados, regiones dirigidas
y las dos virtuales reales.312 composiciones MIPS sin hooks coinciden
(81 exitos/231 agotamientos); tambien pasan Native/san, SH4 y campaign.
Incluyen la base14AEF0 genuinamente cero y1DD7E0, no una respuesta ficticia
de espacio libre. Otros18780 casos de geometria/RNG coinciden bit a bit
en outputs y continuacion RNG, con las hojas reales14AEF0/13B520 y sin
hooks. Estos ultimos no ejercitan regiones ni sustituyen clases completas.

2697B0/2697C0 ya portan el almacenamiento directo de posicion y la
colocacion de miembros adjuntos: recorrido inverso, pila de centros hasta29,
desapilado al agotarse la busqueda, detach/move y actualizacion del destino
de comportamiento. Coinciden2400 casos MIPS sin hooks, con0..34 miembros;
en este diferencial E8 incluye268940->2689C0 reales y compara los enlaces;
44 usa exclusivamente la hoja ELF14AEF0, no se atribuye a el movimiento
real de clases. Una prueba nativa comprueba el
orden y argumentos de las llamadas, las escrituras y los errores.
El scratch inicial queda explicito, no se inventan los valores sin
inicializar de la pila original. Native/ASan/UBSan, SH4 y la integracion
campaign/technology/tribe/HAL/all/disc pasan. El CDI se ha regenerado y
verificado; estos helpers sin caller siguen descartados del boot.
**No hay partida original minima ni validacion jugable nueva.**

La retirada TRIBE276080 tambien conserva su extension real: tras parent
vtF0, solo si cambia f1C y el padre es type80 llama vtF8(owner,0,5,0);
relee f1C antes de limpiar f118. Coinciden3024 casos MIPS sin hooks, con
2689C0 real y la hoja14AEF0 para vision en ese diferencial. Native/san
comprueban argumentos, reattachment durante vision y fallos sin rollback;
SH4 estricto pasa. No se instala como clase.

La reserva de acciones366AA0/366B70/366C30 usa el primer pool_flag0
de los1000 slots y cambia solo ese byte a1.741 casos MIPS sin hooks
contrastan retorno, flags y cada byte modificado; Native/ASan/UBSan
y SH4 pasan. Agotamiento devuelve-1/NULL sin borrar campos obsoletos.
Los setters de comportamiento147180/1471B0/14BD90 coinciden en30000
casos MIPS. La inicializacion13B740/13BA60/13BAD0 y las ordenes
34FA60/34FB10,1397E0,138AE0,139430,13A9D0,13A0A0 y279430
coinciden en6000 casos de setup y3000 de ordenes MIPS; pasan las
pruebas nativas, sanitizers y SH4. Ese diferencial de ordenes usa la
vtable base: no verifica la reutilizacion de ordenes de la clase pooled.
Faltan las clases completas y la conexion al bucle de partida. El CDI
regenerado en esa etapa verifica sus
sectores y ficheros, pero conserva exactamente el mismo ejecutable de
arranque: estas rutinas sin caller activo no producen cambios visibles.

El despacho de objetivo pooled346830 y sus dependencias34A500,
3535E0/361270,35C6D0,347BD0 y353560/3611F0 coinciden en69632
casos MIPS sin hooks, incluidos todos los65536 tipos signed16.
Conservan las ramas que no hacen nada, la limpieza de fF8, la referencia
validada contra el mundo global, la redireccion de edificio80 por f130
y el decremento byte de f119. Pasan Native/ASan/UBSan, SH4 estricto,
1264 casos de colas y las regresiones de setup/ordenes. No se instala
una vtable pooled parcial: faltan los despachadores completos de
begin/state/update/cleanup y su conexion al bucle real.

1397E0/13A0A0 ya entregan el objetivo entrante y x/y/z a vt+38:
su resultado indica que la accion existente atiende la orden, no que
esta ocupada.3473D0 y sus13 handlers conservan esa reutilizacion sin
reservar otra accion/nodo ni incrementar fC5. La redireccion type80
por f130 se usa solo para clasificar; las virtuales reciben el objetivo
entrante. Se portan tambien13BD80/13BE10/13BE90, la ejecucion real de
lista139370, begin/state/cleanup de movimiento34FC50/34FD10/34FBD0 y
su cadena de parada1E02D0/1DFEF0/1DFF80/1DEB30.76288 comparaciones
MIPS, repartidas en6 procesos sin prioridad reducida, cubren28 entradas
y todos los65536 tipos signed16. Pasan Native/ASan/UBSan, SH4 estricto,
el build Dreamcast y las regresiones1264/30000/6000/3000.
Los fixtures prestan virtuales originales RGE y de movimiento derivado:
no construyen una clase pooled ni un objeto derivado completo. Falta
34FDC0 con sus servicios reales, los otros despachadores y el mundo/caller
de partida;196500 no se sustituye por la liberacion RGE269060.
Estas pruebas no certifican animacion ni una partida original jugable.

El predicado de finalizacion350440 usa la distancia entre footprints2690D0
cuando hay target y la distancia de punto al footprint269190 cuando no lo
hay. Conserva el limite inclusivo, los NaN y la altura ignorada; el helper
compartido mantiene los dos productos float32 separados.8192 casos MIPS
sin hooks (4096 de350440 y4096 de34FC50), Native/ASan/UBSan y el build
Dreamcast pasan. Esto todavia no es el integrador de movimiento1E0500.

Las consultas de orden1392B0/144D20 usan ahora el mismo slot/estado C8
que13A0A0 y sus setters1471B0/14BD90, en lugar de reinterpretar un estado
comun como un payload reducido. Un repro nativo que antes fallaba verifica
que la consulta observa la orden actual y sus cambios. Se reutiliza el
getter de comportamiento original; no se duplica estado ni se instala
una clase. Pasan las regresiones de TRIBE/acciones y sus sanitizers.

Los auxiliares comunes de comportamiento147170/1471A0/C0/D0 y
151220/151410/151450 coinciden con274432 casos MIPS sin hooks:65536
por getter signed16 y4096 por predicado/liberacion de path. La liberacion
de nodos con payload de heap se comprueba aparte con Native/ASan/UBSan.

La solicitud original1DF530 prepara una polyline/controlador: reutiliza
B8, transfiere hijo/payload y consume los vectores reales del objeto.
Los helpers de crecimiento, insercion y scratch compartido conservan la
capacidad inicial8, los bytes signed y el aliasing original.12288
comparaciones MIPS pasan:3072 de1DF530 y9216 de sus nueve auxiliares.
Se corrigio el intercambio incorrecto de los words y/z de f88, conservando
el orden fisico de los waypoints. El diferencial ejecuta117AF8 y los
constructores/destructores de array originales; sustituye solamente
las fronteras SDK malloc100730/free100670, sin hooks de motor.
Tambien pasan34944 comparaciones MIPS sin hooks de1FD040/070/770/830:
reset/state6, propagacion recursiva de bit2, longitud3D con scratch
aliasado e indices forward/ping-pong con wrap signed32. Pasan
Native/ASan/UBSan, SH4 estricto y el build integrado.
Los predicados26AC40/1DAA60 pasan6144 comparaciones MIPS sin hooks,
usando los cuerpos reales de velocidad1DEA80/2796A0 y altura3675D0.
Conservan las comparaciones con cero/NaN y el bit31. **No es A*,
no integra movimiento ni inicia una partida**: siguen pendientes1E0500,
34FDC0 y la construccion/conexion de clases y mundo originales.

La cadena de notificacion147BD0/150CE0/151E70/196500/196AD0 pasa16640
comparaciones MIPS: filtros y cola reales, decremento derivado y dispatch
de objeto. Conserva los words completos hacia el owner, los shorts hacia
el estado, el wrap255->0 de la cola y su padding al crecer.
Solo se sustituyen malloc/free SDK; los cuerpos de memset y notificacion
RGE147FC0 se ejecutan originales. Pasan Native/ASan/UBSan, regresiones
de TRIBE/acciones, SH4 estricto y build. El owner TRIBE sigue necesitando
su2E2050 real: no se sustituye por el no-op RGE ni se inicia una partida.

La seleccion de grids1D20D0/1D7BF0/1D7BB0 pasa24576 comparaciones
MIPS sin hooks, con Native/ASan/UBSan y build SH4 verificados. Conserva
una regla peculiar real:1D20D0 acepta counts distintos sin leer los
costes; con counts iguales exige igualdad float, no mera transitabilidad.
El selector devuelve el primer grid existente y no construye un pathfinder.

Los obstaculos temporales1EE130/1EE350/1EE070 pasan12288 snapshots
contra MIPS, sin hooks:6144 casos de insercion/setup y retirada real.
Conservan el XOR80 de casillas, la expansion/clipping originales, el
tail de geometria y el wrap del contador compartido. Pasan Native/
ASan/UBSan, SH4 y build; la extraccion del append tambien conserva36
snapshots de regresion. Son prerrequisitos de las consultas de movimiento,
no una partida original ni un pathfinder conectado.

El contexto1DB890 y los bancos de IDs/redirect1DBB80/1DBB90/1DBE50
pasan20736 casos MIPS compuestos sin hooks. Las consultas ejecutan
geometria, temporales y cleanup reales; no modifican los vectores de
entrada. El backing compartido tiene28 records antes de los hits, no32
punteros independientes. Se conserva el spill original del ID128 solo
con backing prestado suficiente. Pasan Native/ASan/UBSan, regresiones
de consultas y SH4/build. Smoothing1DBC70 se contrasta a continuacion;
integrador1E0500 y callers/clases de partida siguen pendientes.

Las consultas booleanas1EE910/1EEEA0/1EF180 y su geometria de primer
obstaculo1F0A10/1F1190 pasan20480 casos MIPS sin hooks. Se detienen
en el primer hit real, sin sustituirlas por collect-all ni escribir los
records de limites cuando salen del mapa. La retirada vectorial1FD6F0
pasa4357 snapshots completos, conservando count signed-byte, decremento
anterior al desplazamiento, payloads y tail sin limpiar.

El suavizado1DBC70 pasa4096 composiciones MIPS de13121 words, sin hooks:
14934 consultas con temporales reales,119472 getters y862 retiradas de
puntos. Conserva el filtro propio gp-7558, acumula obstaculos durante
todo el bucle y solo al final desactiva el radio/restaura las casillas.
Pasan Native/ASan/UBSan, SH4 estricto/build,8300+1640 regresiones
geometricas/jerarquicas y20736 regresiones de contexto/IDs. El integrador
1E0500,34FDC0 y los callers/clases/mundo siguen pendientes; no se ha
generado un CDI nuevo ni certificado una partida original jugable.

Las consultas de cadenas/nodos1FCE00/30/60/90 y1FCF10, el lookup
3334A0, el paso temporal333EB0 y la inicializacion1FD400/1FC6C0
pasan9216 snapshots MIPS sin hooks. Conservan las diferencias entre
padre e hijo terminal, countdown signed-byte del padre y lookup sin
adjuntar referencias. Native/ASan/UBSan, SH4 y build correctos; son
prerrequisitos, no la ejecucion del integrador ni una partida.

El destructor completo1FD480 y la retirada pooled1FC810 pasan4096
snapshots MIPS contrabalanceados, incluidos204 borrados de nodos heap.
Los flags se interpretan como signed low16; el nodo solo se libera
en modo positivo y los nodos stack/global/pool necesitan modo no borrador.
1FC810 llama directamente a1FDFC0, despues de limpiar el bitmap.
Los payloads, orden de frees y bitmap completo coinciden;100670 es la
unica frontera SDK sustituida. Native/ASan/UBSan, SH4 y build pasan.
Esto cierra lifetime, no el integrador ni una partida original.

El ajuste completo de candidato1E2790 pasa4096 snapshots MIPS de229
words sin hooks:648 candidatos ajustados,2048 aliases punto/scratch,
hasta15 ajustes en una llamada. Usa el lookup del owner, redirect1DBE50
y las tablas ELF reales con vt114 y dos vt220 en buffers distintos.
Conserva la excepcion del primer obstaculo, los limites estrictos de
epsilon, la altura del clipping positivo y los resets del vector completo,
ademas de los efectos del scratch incluso ante errores nativos.
Reutiliza13B360 existente; Native/ASan/UBSan, SH4/build y consumidores
TRIBE pasan. No ejecuta aun1E0500/34FDC0 ni instala una partida.

Las mascaras de navegacion1D3310/1D3440/1D3C70/1D3EB0/1D40E0
pasan6144 casos con9216 snapshots de881 words en seis procesos, sin
hooks. Reutilizan el grid del cache, sus cuatro niveles prestados y
los ultimos indices almacenados, independientes de width/height.
Conservan los distintos ordenes recursivos, los dos bytes de flags,
sqrt e igualdad inclusiva, y el fallback de centro cuando NO cambia
ningun bit, incluso con bbox vacia. Native/ASan/UBSan, SH4 estricto y
build pasan. No construyen todavia el grafo ni ejecutan la ruta/tick;
no se ha generado un CDI nuevo ni certificado gameplay.

Los nodos de busqueda1D42A0/1D4330 y el descenso de destino1D4C20/1D4E00
pasan6144 casos y13312 snapshots completos de1013 words en seis procesos.
Conservan reciclaje, tail y next stale, ties/NaN, el coste no Manhattan
y el descenso top-left aun cuando todos los hijos son inelegibles.
Hay1790 allocations originales: solo100850 se sustituye por records de44
bytes; el nativo usa malloc real y no observa el tail indeterminado del
heap nuevo. Native/ASan/UBSan, SH4 estricto y build pasan; la regresion
de las mascaras vuelve a pasar6144 casos/9216 snapshots. No completa
la busqueda del grafo, el integrador ni una partida original.

Los selectores de arista1D4440/1D48B0 pasan3072 casos y5120 snapshots
de1013 words en seis procesos, sin hooks. Conservan la proyeccion
entera original, productos wrap32/division signed, la preferencia
delantera en empates y la columna Y inicial del recorrido vertical
hacia atras. Incluyen248 selecciones traseras y11 divisiones overflow.
Los clamps distintos, fallbacks y aliases coinciden; Native/ASan/UBSan,
SH4/build y la regresion6144/13312 de nodos pasan. Son puntos de arista
originales, no la busqueda completa ni una partida jugable.

La busqueda original1D35C0/1D3880 ya pasa4096 casos y6894 snapshots
de1938 words en seis procesos. Se confrontan sus422 words completos:
el fallback de referencia de1D3880 era solo un chequeo de flags.
Conserva las listas open/closed/free, best, duplicados abiertos, descenso/
ascenso y el shortcut de coste del abuelo por1.1 sin cambiar el parent.
Hay140 shortcuts,1399 hojas ya abiertas y887 composiciones con aristas/
descenso de destino. Las9019 conversiones SDK entero/double/float se
ejecutan desde el ELF, sin hooks;266 casos adicionales validan conversion
y redondeo. Se compara el tail raw de96 records prestados, sin heap de
busqueda nuevo ni excepciones FPU EE certificadas. Native/ASan/UBSan,
SH4 estricto/build y las regresiones dirigidas de mascaras/nodos/aristas
pasan. No instala el movimiento/owner/mundo ni una partida.

La ruta completa1D2DE0 tambien pasa3072 casos con6144 snapshots de2045
words en seis procesos. Ejecuta mascaras, busqueda, aristas y la insercion
original de puntos, incluidos2629 resultados found,628 best fallback,
583 no path y2304 coordenadas invalidas que conservan los marks previos.
Se comparan target mutable, lista de puntos, estado de96 records y
reciclaje open/closed en llamadas repetidas; hay11251 puntos de portal
y3862 allocations/frees originales balanceados. Solo se sustituyen
malloc/free SDK de vectores; conversiones, cookies y constructores/
destructores originales se ejecutan realmente, y el nativo usa malloc.
Native/ASan/UBSan, SH4 estricto/build y la regresion de busqueda pasan.
**Aun faltan asignacion/cache/conexion del grid, movimiento/owner/mundo y
una partida original jugable. No se ha generado un CDI nuevo.**

La inicializacion de limites1D2140/1D21B0 pasa3072 casos y4096 snapshots
de1942 words en seis procesos, con sus117 words completos del ELF.
Preserva los indices asignados+D0/+E0 independientes de dimensiones/
limites, el level low8, el borrado byte1/byte0 y los bits de hijos fuera
del mapa. Hay748479 llamadas recursivas originales, sin hooks de motor
ni SDK; se comparan todos los bancos, guards, listas y metadata.
Native/ASan/UBSan y SH4 estricto/build pasan. Es inicializacion de los
records: **por si sola no construye aristas ni flags leaf/split**.

La reconstruccion1D2320/1D2460/1D29F0 completa sus590 words originales
y pasa4096 casos/5120 snapshots de10393 words en seis procesos.
Lee los tiles reales de28 bytes, costes y la misma word-plane+12B438
de obstrucciones; conserva costes unordered, orden left/up/right/down,
expansion wrapped de rectangles y el split con exactamente tres enlaces.
Hay90322 consultas de celda,202307 agregaciones y43269 publicaciones
leaf, incluidos837 splits de tres enlaces. Se confrontan todos los
tiles/costes/words, guards,96 records y outputs que pueden aliasar.
No usa hooks de motor ni SDK. Native/ASan/UBSan, SH4 estricto/build
y la regresion de rutas pasan. **No asigna el grid/cache ni instala
owner/mundo/tick; sigue sin haber una partida original jugable.**

La composicion del mapa reconstruido con la ruta original pasa768 casos:
1536 snapshots de construccion y1536 de ruta, en seis procesos. Los
bancos emitidos por1D2140/1D2320 se pasan sin modificar a1D2DE0; se
ejercitan mapas abiertos, el obstaculo de tres enlaces, regiones
separadas, bloqueo total, destino bloqueado e inicio invalido.
Los1152 pares de asignacion/liberacion de vectores originales cuadran;
hay2304 puntos de portal y resultados0/1/2/3. La integracion nativa
ejecuta toda la cadena sobre el mismo grid y recicla sus88 records;
Native/ASan/UBSan pasan. **Es composicion de estado, no un mundo
original conectado al owner/tick ni una partida jugable.**

El caller1D2C70 y la retirada por ID3335C0 completan otros129 words
originales. Pasan960 casos/1920 snapshots de11394 words en seis
procesos, con el pool real de960 nodos y la lista circular originales:
1440 rutas,960 publicaciones de punto y3720 asignaciones/liberaciones
de vectores balanceadas. Se conservan el scan inverso, los outputs
aliasables, el wrap y los IDs duplicados/no positivos. Estos ultimos
pueden dejar el temporal enlazado, como en PS2; no se inventa cleanup.
Native/ASan/UBSan, errores parciales y SH4 estricto/build pasan.
**Siguen pendientes los callers superiores y el owner/mundo/tick real.**

El append de IDs ignorados1E6EC0 completa sus33 words y pasa768 casos/
1280 snapshots de259 words, tambien en seis procesos. Solo la primera
capacidad64 limpia los64 words iniciales; crecer el contador logico
no asigna ni redimensiona memoria. Se preservan el offset count*4
wrapped, aliases con count/capacity y los errores tardios de backing.
El memset SDK original se ejecuta128 veces, sin hooks. Native/
ASan/UBSan y SH4 estricto/build pasan. El caller completo1E6CB0
(132 words) reinicia los IDs, consulta el registro de objetos real,
comprueba tamano/posicion y anade tokens de la word-plane de obstruccion.
Coincide con192 casos y snapshots de68 words frente al ELF, ejecutados
en ocho shards simultaneos sin hooks; cubre activacion, mascara, registros
ausentes y posiciones fuera de la fraccion positiva0.5. Las pruebas nativas
y ASan/UBSan/build pasan. Esta validacion no instala mundo/owner/tick
ni produce una partida jugable o CDI.

El tramo local de colision1E8CD0 completa279 words: genera los temporales
del terreno, consulta los registros reales y anade dos puntos directos
o tres puntos con un desvio por uno de los dos lados de la obstruccion.
Los limites1E7020/1E7070 (17+31 words) y el buffer1E6FC0 (23 words)
tambien estan portados completos. En ocho procesos pasan512 casos de ruta/
snapshots de12612 words y384 casos de buffer/snapshots de523 words.
Se preservan el orden de los lados, la excepcion por ID, los temporales
para el caller y los vertices existentes. Native, ASan/UBSan, SH4 estricto
y build pasan. **No completa1E9150/1FE0A0 ni el mundo/owner/tick jugable.**

La geometria de ruta1E3E60 (71 words) cruza segmentos con epsilon y
stores X/Y originales;1E5010 (130 words) escoge el cruce mas cercano
en un anillo;1E8BA0 (76 words) escoge el cruce mas cercano entre
poligonos prestados. Ocho procesos simultaneos compararon768 casos y
snapshots por rutina (2304 snapshots de13/25/58 words), incluidos
cruces, paralelas, segmentos degenerados, anillos cerrados, descartes
del punto inicial, aliases y mutaciones entre iteraciones. El ELF
ejecuto los tres cuerpos sin hooks. Pasan pruebas nativas, ASan/UBSan,
SH4 estricto y build. **Aun faltan1E9150/1FE0A0 y mundo/owner/tick:
estos servicios geometricos no son una partida jugable ni un CDI.**

La infraestructura original de candidatos y poligonos completa otros doce
cuerpos (1417 words):1E82D0/1E6B00/1E67A0/1E8A10,
1E4F40/1E5300/1E5340,1E5380/1E5220 y1E4140/1E4200/1E4520.
Ocho procesos compararon4608 snapshots nuevos, incluidos512 ciclos
compuestos de creacion, parentesco, cierre, reciclaje y reutilizacion.
Se preservan la deduplicacion, orden de empates, wrap del contador byte,
insercion con aliases, padding copiado y flags/retornos0/1/2/3 de cruce.
Los2657 malloc/free SDK cuadran; no se sustituyen servicios del juego.
Pasan Native/ASan/UBSan, SH4 estricto/build y2304 regresiones geometricas.
**Faltan construccion/merge superiores,1E9150/1FE0A0 y las clases,
owner/mundo/ordenes/tick reales: aun no hay una partida original jugable.
No se ha inspeccionado, regenerado ni lanzado el CDI restringido.**

Se completan ahora cinco cuerpos mas (614 words): constructor1E3F90,
cleanup1E4090, registros1E46E0 y mezcla1E4820/1E4EB0. Se conservan
el contador compartido, crecimiento200, deduplicacion solo contra vertices
antiguos, pseudoangulos Manhattan y desempates por distancia. Ocho procesos
comparan1024 ciclos de almacenamiento y1024 de mezcla, incluida la
reutilizacion del buffer y el caller real de registros; pasan tambien
las6912 comparaciones anteriores, Native/ASan/UBSan y SH4 estricto/build.
Los punteros liberados se limpian en la vista nativa; los IDs nuevos
sin inicializar solo se comparan despues del reset original1E5300.
**Todavia faltan el constructor superior de poligonos,1E9150/1FE0A0
y mundo/owner/ordenes/tick. No hay gameplay certificado ni CDI nuevo.**

El banco1E6F50, la fabrica1E8200 y el builder rectangular1E7EC0
completan282 words mas. Se conserva la reutilizacion del tail, el orden
asimetrico de overlap y el rescan despues de cada mezcla. La ejecucion
original confirma que count255/capacity256 publica0xFF como tabla y
falla; la vista nativa conserva capacidad/indice previos al fallo y
diagnostica el backing ausente, sin inventar una allocation.
Ocho procesos pasan2048 comparaciones nuevas (cuatro poses para builders),
con286 swaps al tail y68 cambios del indice seleccionado; tambien pasan
las8960 regresiones previas, Native/ASan/UBSan y SH4 estricto/build.
**Faltan1E7100 y sus entradas de grid, la busqueda superior y la
conexion al mundo original. No hay partida jugable ni CDI nuevo.**

Se completan las seis entradas/builders de grid1E7C60/1E7BC0/1E7910,
1E7450/1E7100/1E7620 (871 words), usando objetos/mapa/exclusiones
reales. Se conserva la precedencia entre altura, vt2C0, listas y vt270;
el gate de movimiento1E0270 tambien esta portado, sin instalar clases.
El builder agrupa runs de tiles bloqueados; la expansion admite area100
y rechaza101 con la formula original no inclusiva, sin mutar al rechazar.
1536 comparaciones de dos poses pasan en ocho procesos, incluyendo60
consultas adicionales al anchor del terreno y96 rechazos de expansion.
Con las bibliotecas recompiladas pasan12544 comparaciones totales,
Native/ASan/UBSan y SH4 estricto/build. **Aun faltan1EA7E0,
1E9150/1FE0A0 y mundo/owner/ordenes/tick para una partida jugable.**

1EB0D0 completa los80 words del suavizado y reconstruccion de la cadena:
prepara y consulta current->grandparent, desenlaza solo el padre si no
hay colision y prepende la ruta sin borrar los vertices existentes.
Conserva los obstaculos temporales para la limpieza del caller.
1024 comparaciones nuevas (dos snapshots) y896 regresiones locales
pasan en ocho procesos; Native/ASan/UBSan y SH4 estricto/build pasan.
No completa todavia la busqueda superior ni una partida original jugable.

Las once consultas cardinales1E5450/1E5950 y sus ocho ramas, mas1E6130,
completan838 words adicionales requeridos por1EA7E0. Conservan caras,
exclusiones, cierres, empates y el quirk1E5D90 que copia X, no Y.
2816 casos sin hooks comparan payloads y aliases; con todas las bibliotecas
recompiladas pasan17280 comparaciones en ocho procesos, Native/ASan/UBSan
y SH4 estricto/build. Sigue pendiente el cuerpo superior1EA7E0.

1EA7E0 ya esta completo (572 words): reutiliza la frontera original,
las16 salidas exactas, consultas de records/hull, distancia269190 y
reconstruccion1EB0D0. Conserva los siete estados de retorno y los
slots por direccion; las salidas sin target entran al banco closed.
512 casos de dos poses comparan31236 words y cubren todos los estados0..6.
En esa tanda pasaron17792 comparaciones en ocho procesos,
Native/ASan/UBSan y SH4 estricto/build; aun faltaba el caller superior.

Tambien estan completos1EB210/1EB250 (resets de rutas sin liberar sus
vertices) y269220 (distancia al footprint al cuadrado, sin sqrt).
1024 casos sin hooks y las regresiones anteriores suman18816 PASS
en ocho procesos; pasan Native/ASan/UBSan de espacial/TRIBE y SH4/build.

Ahora estan completos1E9150 (1441 words) y1FE0A0 (167): el caller de
busqueda integra los bancos, salidas de poligonos, metadata y consultas
reales; el wrapper prepara costes/exclusiones y el timestamp del mundo.
1024 casos comparan dos poses de38930 words, estados0..4 y ownership
de rutas. El diferencial corrigio el gate de1E6CB0: NULL IDs o count<=0
desactivan exclusiones antes de publicar su estado.
Trece verificadores suman20032 PASS en ocho procesos con bibliotecas
recompiladas; pasan Native/ASan/UBSan de espacial/TRIBE y SH4/build.
Tambien estan completos200B50 y sus nueve helpers de distancia, costes,
heap, obstaculos por casilla, lookup de owner/clase y coleccion de IDs
(792 words originales). El reconstructor usa las direcciones/generacion
reales, antepone los giros y el inicio, conserva payloads/timestamp y
recoge IDs duplicados con los limites originales de los bordes.
6656 casos adicionales sin sustituciones de motor comprueban esos cuerpos;
con todas las bibliotecas recompiladas pasan26688 comparaciones en ocho
procesos, Native/ASan/UBSan espacial, SH4 estricto y build Dreamcast.
Se conserva incluso SQRT.S de EE sobre la magnitud de una suma entera
desbordada negativa, el sift no convencional y el slot extra de200FF0.
Tambien esta completo1FF060 (1556 words): la busqueda original de casillas
usa el mismo controller prestado, costes, plano de obstrucciones, heap,
whitelist y reconstruccion. Conserva los limites iniciales por width,
presupuestos/scores wrapped, diagonales, fallback de clase, alias de los
overrides de terreno y coste del current anterior al insertar el destino.
13AF70/1DEAD0 consultan la accion activa real para la whitelist, no state39.
1024 casos del caller y1024 de ese virtual elevan la tanda a28736 PASS
con bibliotecas recompiladas y ocho procesos; pasan Native/ASan/UBSan de
action/espacial, SH4 estricto y build Dreamcast.
Estan completos2030D0/203120 y314FE0/3150A0/315180/3151E0
(127 words): gates/contador del player usado por1E0500 y los vectores
originales compartidos. Preservan comparaciones signed, wrap del contador,
lecturas/escrituras ordenadas incluso con alias desplazados y productos
float32 separados en el cross.3072 casos nuevos elevan la regresion a
31808 PASS en ocho procesos, con bibliotecas recompiladas; pasan pruebas
action/espacial normales y ASan/UBSan, SH4 estricto object/path y build.
Tambien estan completos3154A0,1E2C90,1E2E10,1E30A0 y los seis
getters reales de master58/5C/64 (389 words adicionales). El angulo usa
productos/sumas float32 y guards originales; el servicio SDK acosf se
contrasta en su frontera ABI, no el libm PS2 bit a bit.1E2E10 conserva
el clamp, el signo del cross y las mutaciones parciales.1E30A0 mantiene
los dos vectores del par con los setters y allocator reales: no mueve
la posicion. Las capacidades prestadas se conservan al clonar el master;
no se instala una clase parcial.2560 casos nuevos elevan la tanda definitiva
a34368 PASS,112 reportes y ocho procesos, incluidos512 calls de1E2E10
y1024 de1E30A0. Pasan Native/ASan/UBSan action/espacial, tecnologia,
SH4 estricto object/path, build Dreamcast y AST/ejecucion del verificador.
Los cuatro cuerpos33D530/33D560/1D7ED0/1D8000 (124 words) tambien
estan completos: lookups de fase y matriz de rotacion/transformacion,
prestando los2048 floats reales del ELF, sin generar una tabla alternativa.
2048 comparaciones adicionales pasan en ocho procesos, incluidos alias
desplazados y la conversion SDK123350 original sin hooks. Pasan las
pruebas espaciales normales/sanitizadas, SH4 estricto math y build Dreamcast.
Tambien estan completos26AA00/1DFC50/1E00E0 (286 words): heading,
orientacion y rotacion con normalizacion, virtual240 real y f7C posterior.
1536 comparaciones independientes pasan en ocho procesos con las tablas
reales, floor SDK completo y solo acosf sustituido en su frontera ABI.
Pasan Native/ASan/UBSan espacial, SH4 estricto object y build Dreamcast.
Tambien estan completos1E2CE0/1E2F00/1E3490 (260 words): direccion,
estado del paso y posicion candidata con el par y velocidad28C reales.
1536 comparaciones independientes pasan en ocho procesos,512 por cuerpo,
con snapshots de13 words, cero hooks de motor/SDK y bitmap de pares limpio.
Se preservan las salidas tempranas sin scratch/direccion y los efectos
anteriores a fallos tardios. Native/ASan/UBSan, SH4 estricto y build pasan.
Prioridad/espera/id y miembros13B3B0/1E04C0/1E04E0/13B700/2719E0
tambien estan completos (31 words):2560 snapshots independientes pasan
en ocho procesos, sin hooks. La espera conserva bits float y el2C4
derivado real4DC2D0 consulta child[0..3], sin fallback base inventado.
Pasan pruebas nativas/sanitizadas, SH4 estricto y build Dreamcast.
El278 completo1E0340 y sus consultas/predicado de grupo (192 words)
pasan2560 snapshots independientes en ocho procesos sin hooks. La
comparacion incluye el umbral10 exacto, estados signed-byte y tareas
prestadas; no se fabrica un grupo ni se sustituye su virtual70.
Los selectores2AC/2B0 completos (32 words) pasan1024 comparaciones
de grafico ausente o dispatch279060 real con input ya seleccionado.
La tanda final de cinco familias relinkadas suma9216 PASS/40 reportes
en ocho procesos:7680 casos nuevos y1536 de heading repetidos. No
se presenta como una nueva ejecucion completa de los34368 anteriores.
1E0500 ya tiene una implementacion completa contrastada con sus2209 words,
sin instalar una clase ni un tick parcial. Reutiliza las busquedas completas
de grid/poligonos/tiles y presta el world del owner, el game world, los
workspaces compartidos, las tablas y los virtuales reales. Conserva ownership
y efectos anteriores al error; las reservas pendientes se retienen para
recuperacion, no se ocultan mediante rollback o rutas inventadas.
La consulta auxiliar1FD9D0 completa (18 words) tambien esta portada.
La tanda final separada suma1536 PASS en ocho procesos:1024 ejecuciones
de la entrada1E0500 con snapshots de65 words y512 consultas auxiliares,
sin hooks de motor/SDK. Cubre gates/esperas, resolucion del nodo,
terminales, presupuestos, wrap, bounds originales, pools llenos, rechazo y
liberacion de rutas, candidato y constraints con changed0/1. Las tandas
preliminares no se suman otra vez. Pasa Native/ASan/UBSan, SH4 estricto
object/path y el build ELF Dreamcast.
La regresion congelada ampliada suma2560 PASS/24 reportes en ocho procesos:
repite1536 anteriores y anade512 swaps de child en estados4/5 y modos1/2/3,
mas512 ticks con el44 real197E40->1DCFE0->266D20. Contrasta movimiento
dentro del mismo tile, el gate de attachment,17 pendientes/fallback plano,
tres modos de elevacion, proyeccion signed-short y cache/prioridad/terminal.
Los nuevos snapshots son de78/89 words, sin hooks; las tandas preliminares
no se suman. Pasa de nuevo Native/ASan/UBSan con pruebas permanentes de
ownership, espera del child intacta al reiniciar y proyeccion con wrap.
El tail wrapper completo1E04F0 ya llama al integrador sin cambiar contexto
ni efectos. La tanda congelada posterior suma3072 PASS/32 reportes en ocho
procesos:2560 repetidos y512 ticks nuevos con26C/1E00E0 y240/1DFC50/
26AA00/26A680 reales. Compara91 words, direccion/orientacion/heading,
tabla sine original intacta, constraints y grafico ausente/presente.
Solo se sustituye acosf en su frontera SDK (768 llamadas); cero hooks
de motor. No certifica animacion o sprites actualizados durante el tick.
Pasan Native/ASan/UBSan, SH4 estricto object y ELF Dreamcast de nuevo.
La quinta tanda congelada suma3584 PASS/40 reportes/ocho procesos:
3072 repetidos y512 aceptaciones/adjunciones de ruta con snapshots115 words.
Ejecuta los allocators/constructores y1FCFD0/1FCF40/1FD030 completos:
ruta directa del modo sin colisiones o fallback original de grid por cache
vacia, seguido de restart con el presupuesto real. Comprueba el nuevo
head/nodo/polyline y liberacion de ambos chains y del payload nuevo.
Solo malloc/free/acosf son fronteras SDK; cero hooks de motor. No certifica
una busqueda grid/poligonos/tiles exitosa. Dos casos permanentes nuevos
pasan Native/ASan/UBSan con ownership y presupuesto de restart.
La sexta familia verifica 512 rutas grid positivas dentro de `1E04F0`/
`1E0500`: cache no vacia, seleccion de costes `1D20D0`, `1D2DE0`/
`1D35C0`, reconstruccion `1D4440` y attach `1FCF40`, con 2053 words
de tick/grid, 96 records de busqueda y toda la jerarquia prestada.
La jerarquia emitida por los builders originales se compara tambien con C.
La sexta tanda congelada da 4096 PASS/48 reportes/ocho procesos:
3584 repetidos y 512 nuevos. Native/ASan/UBSan verifica dos ticks con
reutilizacion de la misma jerarquia/lista de busqueda reciclada.
Estos casos encuentran el objetivo en la celda inicial: no ejercitan
expansion `1D3880` ni consultas de suavizado (la ruta tiene dos puntos).
La septima familia agrega 512 rutas de tiles positivas: `1FF060`/
`200B50`, heap/expansion reales, attach y consulta `1DB890`/`1EF900`
dentro del mismo tick. Se corrige una confusión de ABI: `A97F10` es el
controller, no un float; el caller original pasa NULL como output de coste.
Compara 719 words, incluidas generaciones con reset de 65025 bytes.
La tanda congelada de tiles dio 4608 PASS/56 reportes/ocho procesos:
4096 repetidos y 512 nuevos; cero hooks de motor. Dos ticks permanentes
verifican reconstruccion desde el centro del tile, reset/reuso y cleanup.
Native/ASan/UBSan, SH4 estricto y ELF Dreamcast pasan tras la correccion.
La estrategia de colision integrada ejecuta ahora los cuerpos originales
`1FE0A0`/`1E9150`/`1E8CD0`: ruta local libre, exclusiones reales,
consultas de segmento, attach, rotacion y recuperacion de allocations.
Son 512 snapshots de 227 words, sin hooks de motor; no ejercitan la
frontera de poligonos. Esa tanda suma 5120 PASS/64 reportes/ocho
procesos (4608 repetidos, 512 nuevos). Dos ticks Native/ASan/UBSan
comprueban reuso del controller, reset de bounds, ruta y ownership.
Los snapshots de tiles y colision leen ahora los 27 words del plano
real del manager, no un espejo del fixture. SH4 estricto y ELF pasan.
Otra familia verifica expansion real `1D3880` dentro del tick:
jerarquia original 10x3, objetivo en otra celda, portal y tres puntos
conservados por la consulta de suavizado contra el borde reservado.
La tanda actual da 5632 PASS/72 reportes/ocho procesos (5120 repetidos,
512 nuevos), con dos ticks Native/ASan/UBSan de reuso y cleanup.
No certifica la estrategia de grid secundario ni obstaculos dinamicos.
**Esta cobertura no certifica aun las cuatro estrategias de busqueda,
colisiones/yield, swaps con nodos sin resolver, movimiento entre tiles con
vision/obstrucciones ni animacion/sprites durante el tick, tampoco
una clase completa. Faltan esos contrastes y los bindings de
clases/mundo/owner/ordenes/tick: todavia no hay una partida original
jugable. El CDI restringido sigue sin inspeccionarse, regenerarse ni lanzarse.**

La espacializacion del sonido `26A700`/`186010` coincide en 1406 snapshots con
el selector de jugador, consulta de visibilidad y conversiones SDK reales:
panoramica, atenuacion, limites, wrap y outputs compartidos. No es
reproduccion de audio ni completa la cadena audiovisual de los objetos.

La base de movimiento `266D20` coincide en 1160 snapshots completos con
MIPS: ocupacion, retirada/alta real de vision, elevacion, obstrucciones,
17 pendientes y proyecciones con wrap. Las pruebas nativas cubren ademas
LOS positiva; no es pathfinding ni un sistema de ordenes.
El marcado de huellas `1CA180` y la limpieza `1CA430` coinciden en 512
snapshots; se conserva que la limpieza original solo toca la columna izquierda.
Su recorte comparte ahora el `314DC0` real; este y la variante signed-short
`314EA0` coinciden en10240 snapshots, incluidos los256 patrones de alias
entre outputs y el orden de escrituras cuando no hay interseccion.
Los512 casos de huellas se volvieron a contrastar tras la extraccion.
Del gestor de efectos se portan `260950`/`260A20`/`261340` y
`260FD0`/`260ED0`/`2611E0`/`2612C0`: 864 estados completos de proyeccion
y 528 de posicion/retirada/temporizadores contra MIPS, incluidos dos chunks
de 100 records, cadenas por tile y 60 buckets temporales.
Los masters conservan ahora selector de efectos por terreno y parametros
de rastro; los graficos conservan el sonido principal y los tres eventos por
direccion (3219 eventos contrastados con el lector MIPS).
Son metadatos de sonido, NO muestras cargadas ni reproduccion.
Se portan tambien la seleccion sonora `25F6E0`, los eventos graficos
`261ED0`, su espacializacion para efectos `2617B0` y la emision `260AB0`:
3375, 3240, 1440 y 1424 casos diferenciales contra MIPS, respectivamente.
La emision utiliza los cuerpos reales de crecimiento, proyeccion y despacho
sonoro. El reloj y la reproduccion siguen siendo fronteras de plataforma
explicitas: no hay backend Dreamcast instalado ni audio simulado por defecto.
Una rama que necesita esos servicios ausentes falla con diagnostico.
Todo pasa pruebas nativas, ASan/UBSan, HAL y compilacion SH-4.
Las consultas de velocidad `1DEA80`/`2796A0` conservan el dato de master y
el multiplicador grafico, sin instalar clases. Coinciden 3904 resultados
bit a bit; otros 16 productos con dos NaN coinciden solo en categoria,
no en payload IEEE del host. No se certifica una FPU PS2 bit-exacta.
El movimiento derivado `1DCFE0`, su extension `197E40`, los edificios
`26F9E0` y el dispatcher `367EE0` coinciden en 3072 snapshots compuestos
con todos sus callees reales: rastros, efectos de terreno, cache, registros
opacos y huellas/metadata de regiones. Se preservan las peculiaridades
originales de acumulacion, clamp y transiciones, sin FMA adicional del host.
El id del grafico de reposo usado por los rastros tambien se conserva y
contrasta en los 8183 masters, usando un lookup de identidad en la prueba.
Siguen pendientes recursos sonoros reproducibles, backends de plataforma
y constructores completos; no se instala una vtable parcial ni se activa una partida.

Al aceptar un escenario en Campanas/Tutorial, el menu conserva sus datos
leidos, las civilizaciones activas (mas Gaia), la metadata grafica completa y
las tablas LOS originales. A continuacion transfiere esa sesion a
`dc_live_play_run`, que libera solo los buffers graficos del menu y construye
el mundo vivo del escenario seleccionado.
Las civilizaciones se resuelven desde `scenario+1970`, como el setup
original, no desde `player+C58` (antes mal llamado `civ`).
Juana carga French y Wallace Celts; no se fuerza la tabla britanica.
La carga conserva direcciones nativas estables, comparte cada civilizacion
entre sus slots y no relee al aceptar otra vez el mismo escenario.
Volver, cambiar escenario o abrir un extra libera la sesion.
El puente de campana conserva el mapa, jugadores, unidades y civilizaciones del
escenario al crear `ps2_live_world`. Los modulos live-world, RMS, IA, combate,
triggers y la factoria de acciones forman parte de `make all` y del CDI normal.

Acciones de unidad y actualizacion por tick: el ELF usa una unica clase de
accion (vtable `0x4DF5A0`, pool de 1000 entradas de 0x88 bytes en `0x1095560`)
cuyos slots despachan por el `kind` de +04. Ya estan portados, enlazados en
host/SH-4 y contrastados diferencialmente contra MIPS (`AGE2.ELF`, 100% PASS,
2629/2629 comprobaciones bit a bit en `build/actions_verify/verify_actions_update_mips.py`):
- Despachadores unificados completos al 100% sobre los 32 kinds activos para
  `vt+30` (`346050`), `vt+34` (`345C60`), `vt+38` (`3473D0`), `vt+3C` (`346440`),
  `vt+4C` (`346FF0`, incluidos `3504D0`/`34A3B0` para kinds `1` y `9`)
  y `vt+5C` (`346830`), mas los switches `3454A0` (`vt+1C`), `345880` (`vt+24`),
  `346C10` (`vt+64`), `3450C0` (`vt+68`) y defaults `13BD30`/`13C250`
  (`src/ps2_action_dispatch.c`, `src/ps2_action_move.c`, `src/ps2_action.c`).
- Factoria de tareas y constructores de accion (`src/ps2_action_factory.c`):
  despachadores `138F90` (RGE) y `27FF20` (TRIBE) con los 35 constructores
  (incluido `365FA0`), mas snapshot de comportamiento `14BD20` (`src/ps2_behavior.c`).
- Ciclo completo (`vt+24`/`+30`/`+34`/`+38`/`+3C`/`+4C`/`+5C`/`+64`/`+68`) de los 11
  kinds nucleares (`1`, `3`, `4`, `5`, `8`, `9`, `0xC`, `0xD`, `0x15`, `0x65`,
  `0x66` en `src/ps2_action_core_a.c`, `src/ps2_action_core_b.c`, `move`, `k3`,
  `gather`, `missile`, `attack`, `make`, `build`) y cuerpos `vt+30`/`+34`/`+3C`
  de los 21 kinds restantes (`0x67..0x6C`, `0x6E`, `0x6F`, `0x78..0x7D`,
  `0x83..0x88`, `0x95` en `src/ps2_action_k67.c`, `k6A.c`, `k6E.c`, `k7A.c`,
  `k7C.c`, `k87.c`, junto con la biyeccion de recursos `2784D0`/`278530` y
  `347C30`).
- Cadena generica de actualizacion de objetos `vt+30` completa sobre la jerarquia
  de clases (`367CD0` con tipos `0x0A` `2660C0`, `0x14` `151C80`, `0x1E`
  `1DD700`/`1DD780`/`1FCC40`, `0x28` `13AA80`, `0x32` `196610`, `0x46` `2734F0`,
  `0x50` `26D010`, lista `1392C0`, cola/produccion `280680`/`270450`/`35D7C0`/`270660`
  y temporizador IA `331990`/`3319B0` en `src/ps2_object_update.c`), ordenes
  `13A280`, `13B0B0`, `279910`, seleccion de tarea TRIBE `305F30`, cambio de master
  `267A80`/`1DCAA0`/`139DE0`/`195130` y rastreador `3278E0` (`src/ps2_tracker.c`).
- Limpieza de `src/dc_kcet_hal.c`: eliminada la fuga/doble liberacion de `world_t`
  y el desvio falso de campanas, restaurando `AOE2DC_AUTOTEST`.
  Compilan `aoe2dc.elf` (`text=432289`, `data=9112`, `bss=114592`) y
  `build/aoe2dc.cdi` (`134,925,975` bytes) ademas de los 22 targets de prueba
  host/ASan/UBSan (`make test-*`) y `test_decomp_manifest.py`.
Los objetos `ps2_*` se compilan con `-ffp-contract=off` para que SH-4 no fusione
multiplicacion y suma en `fmac`. Quedan pendientes la serializacion `vt+1C`,
los `vt+24`/`+64`/`+68` de `0x67..0x95`, el **Hito B** (cableado en vivo en
Dreamcast del bucle tick/camara/HUD/entrada sobre los objetos y acciones reales)
y el **Hito C** (IA, comportamientos restantes, audio en partida y disparadores de campana).

Aproximaciones documentadas: el trazado GS de los botones, la CLUT de los
glifos 2/3, los colores `bevel_colors` como indices de paleta, el color de
botones de `func_00209580` (se usan los del `.sin`) y el ajuste de linea de
las etiquetas de Campanas (una linea salvo que el rectangulo admita dos).

Rendimiento: todas las pantallas comparten un estado residente; fondos, SLP,
paletas y `.sin` (< 3,5 MB) se decodifican una vez y se reutilizan, sin
recargar el archivo al navegar. `decomp_hal_test` compone cada pantalla y
foco (1-3 ms en host) y falla si una segunda pasada de navegacion recarga
algun recurso. `AOE2DC_DUMP_MENUS=dir` vuelca cada pantalla en PPM.
La nueva carga nativa tiene pruebas host del flujo de menu y ASan/UBSan;
su comprobacion en vivo en Flycast queda pendiente: el ultimo intento de
accesibilidad se interrumpio por entrada detectada, sin forzar el control.

### Sandbox y menu Dreamcast eliminados

Se eliminaron el sandbox (`world_sim`, `game`, `sim` y sus pruebas) y la fila
"Dreamcast" del menu principal (que no existia en el juego original). El
juego solo contiene las pantallas y partidas portadas de PS2.

La carga muestra la cadena original `1103` antes de inicializar PowerVR y
registra los errores solo por la consola serie. Corregido el bloqueo en negro
con raton conectado: Maple devuelve estados, mientras que el lector PS2 drena
una cola. El adaptador entrega ahora un solo estado por actualizacion y
termina la lectura; antes no salia del bucle de entrada ni presentaba el
primer fotograma. Conserva los botones mantenidos y calcula los clics por
flanco, sin repetir ordenes mientras se mantiene pulsado el boton.

### Menu principal

La pantalla compuesta se sube como textura al PowerVR y solo se recompone al
cambiar foco o pantalla. Cruceta/flechas mueven el foco al control mas cercano
en esa direccion; A/Enter o clic activan; B/Esc o clic derecho vuelven (en
Campanas y campanas, como el atajo ESC original). Con raton se usa el
**cursor original** (`mcursors` 51000, fotograma 0, `UI/CURSOR.BIN`); pasar
por encima de un control le da el foco.

La salida de video usa `DM_640x480` en modo RGB565 (480p). El area logica del
juego y las pantallas PS2 se conserva en 640x448 y se centra con 16 lineas
negras arriba y abajo; no se estira la imagen original. El modo de salida es
480p, aunque el render host conserva la altura logica PS2 de 448 lineas.

## Contenido y controles

Arranque directo sin pantalla previa (orden PS2 original): Microsoft
(13,52 s), Ensemble Studios (17,12 s), intro cinematica (103,20 s) y menu
principal. La comprobacion del disco y tablas Genie queda disponible bajo
demanda en Opciones.

| Accion | Mando | Teclado Dreamcast (Flycast) |
| --- | --- | --- |
| Saltar el video actual | A o START | Espacio, Z o Enter |
| Elegir letrero u opcion | Cruceta | Flechas |
| Aceptar | A o START | Espacio, Z o Enter |
| Volver | B o START | Esc, Retroceso, X o Enter |
| Senalar / aceptar en el menu | - | Raton: mover y clic izquierdo |
| Volver de Opciones | - | Clic derecho |

Se pueden repetir todas las intros, repetir la cinematica, comprobar los
archivos del disco y consultar los creditos/estado del port. En la
configuracion actual de Flycast, los puertos A/B tienen teclado y raton, no
mando; por eso tambien se admite el teclado.

Las tres peliculas se leen secuencialmente desde el CD con un anillo de
lectura anticipada de 512 KiB y un hilo de E/S; no se precargan enteras. El
hilo lee con `open`/`read` en bloques de 32 KiB (16 sectores por comando
GD-ROM) y tiene mas prioridad que el decodificador: con `fread` el buffer de
stdio partia cada bloque en lecturas pequenas, cada comando esperaba turno tras
una decodificacion y el CD entregaba menos de los ~102 KB/s de MSLOGO, con
bloqueos de 0,5-0,7 s que vaciaban la cola de audio y descartaban fotogramas.
El
reproductor mantiene el PVR y el driver AICA activos durante toda la secuencia,
decodifica el audio MP2 en los intervalos entre fotogramas y presenta el video
a 25 fps. El sondeo de AICA corre en un hilo independiente; su callback solo
extrae PCM ya decodificado de una cola protegida, nunca ejecuta el decodificador
MPEG. Al arrancar se preparan 12288 muestras estereo: 8192 para los dos
rellenos iniciales de KOS y 4096 de reserva. El conversor YUV y el lector de
texturas del PVR usan un paso de 320 pixeles para no enviar bloques vacios
hasta los 512 de la textura logica. Se cuentan los frames PCM que faltan antes del fin normal del audio.
Esta estrategia busca eliminar las pausas de carga y reinicializacion
entre intros.
El primer fotograma original se presenta antes de precargar el audio, no
despues: la preparacion conserva esa imagen en vez de dejar la pantalla negra.
El reloj de reproduccion sigue arrancando con el audio. Falta medir la mejora
de latencia en consola; no se ha recortado contenido adicional de los videos.

AGE2 empieza originalmente con 3,24 s de imagen negra. A peticion del usuario,
la conversion del tercer video corta sus primeros 75 fotogramas (3,00 s) y los
tres segundos correspondientes de audio; `blackdetect` mide ahora 0,32 s de
negro al comienzo del MPG. Los otros dos videos no cambian. Tras omitir
ESLOGO, el registro anterior midio 40 ms de preparacion de AGE2; aquellos
segundos negros no eran una espera de carga.

**Cadencia y salto (`src/player.c`, `src/movie_clock.c`):** los fotogramas se
decodifican por adelantado (hasta 5 en cola) en una cola de hasta 6 texturas YUV
del PVR. Cada uno se programa para un vblank concreto: se mide el periodo real
de refresco y el objetivo se calcula respecto al instante de arranque del audio,
de modo que el video no deriva del sonido. Los fotogramas que llegan tarde se
descartan en vez de retrasar los siguientes. A 59,94/60 Hz cada fotograma de
25 fps dura 2 o 3 vblanks (inherente a esa relacion); a 50 Hz serian
exactamente 2. El trabajo de relleno (audio MP2, decodificacion) solo se inicia
si cabe antes del siguiente vblank. Un hilo de entrada sondea el mando cada 8 ms,
asi que una pulsacion corta no se pierde aunque el bucle de reproduccion este
ocupado; el salto se aplica en la siguiente vuelta del bucle, como mucho tras la
tarea de relleno en curso. Los botones mantenidos desde el
arranque no saltan la primera pelicula y hay 150 ms de rebote entre saltos.
Al terminar cada pelicula se imprime por el puerto serie un resumen
(fotogramas presentados/descartados/tardios, coste medio y maximo de
decodificacion/subida/dibujo, refresco medido, paradas de disco, frames de audio
perdidos y latencia del salto) para afinar los umbrales. `make test-movie-clock`
valida en host la logica de cadencia. La continuidad del PCM encolado se valida
con `tests/media_test.c`. Compilando con `-DPLAYER_TRACE` se imprime cada 2 s
un desglose (decodificacion, espera al PVR, transferencia, mayor hueco entre
sondeos AICA, minimo de la cola PCM, paradas de disco). En Flycast (consola
serie activada) las tres intros se midieron asi: MSLOGO 338/338 fotogramas en
13,58 s, ESLOGO 428/428 en 17,17 s, sin tardios, descartes ni frames PCM
perdidos; decodificacion media 13-23 ms (max ~41 ms en AGE2) y espera al PVR
~0. Falta confirmarlo en una Dreamcast real.
El PSS de PS2 contiene MPEG-2 y audio privado Sony ADS que FFmpeg no identifica
automaticamente. `tools/pss-audio.c` extrae ese audio; FFmpeg convierte cada
video a MPEG-1, 320x240, 25 fps, con MP2 estereo a 44,1 kHz. Dreamcast usa
PL_MPEG para decodificarlo (`-O3`) y AICA para el audio PCM en streaming. El
conversor YUV del PowerVR transforma cada fotograma en textura y la GPU lo escala
a 640x480 (0,4 ms por fotograma frente a 20 ms en CPU). La calidad es
recodificada, no identica bit a bit.

**Firmware de audio:** el driver AICA de la revision instalada de KallistiOS
(9926b70) activa la FIQ del temporizador A del AICA; en el Flycast local sus
canales no arrancan (comprobado con una prueba minima: posicion siempre 0).
La intro, el menu y la partida usan el controlador compatible KOS `84a66f8`
(2024). Cada sesion lo instala despues de `snd_init()` y antes de reservar
canales. Antes solo lo instalaba la intro y el menu restauraba el driver
incompatible. Esta revision aun requiere una prueba de escucha.
Origen y hash: `third_party/kos_aica/SOURCE.txt`.

## Copia de entrada

*Age of Empires II: The Age of Kings*, PS2 **PAL SLES-50282 v2.00**:

| Archivo de la ISO | SHA-1 |
| --- | --- |
| `EN/AGE2_PS2.ELF` | `f478e19f2059d52899b691483ef5c7522e30e17c` |
| `ALL_DATA.BIN` | `b52712eb1e04da7fac9310a3469ef673dc2f98c5` |

Es la variante inglesa usada por
`samuelcaldas/aoe2-ps2-recomp`.
Los ejecutables de otros idiomas tienen hashes distintos.
Las intros proceden de `PPS_PAL/ESLOGO_2.PSS`, `MSLOGO_2.PSS` y `AGE2_2.PSS`.
Los fuentes no incluyen contenido del juego: ISO, videos, datos extraidos
y CDI privado quedan excluidos mediante `.gitignore`.
**No publiques el CDI ni los recursos extraidos de tu copia.**

## Compilar y generar el CDI

Requisitos: `7z`, `shasum`, FFmpeg con `ffprobe`, compilador C de host,
KallistiOS con toolchain `sh-elf`, `mkisofs` y `cdi4dc`.
Este Mac tiene el entorno de DCLLM en `~/dctools`.

```sh
bash build.sh
```

Opcionalmente, pasa la ruta de otra copia compatible como primer argumento.
La preparacion extrae y verifica los archivos, convierte **completos** los tres
videos y decodifica de nuevo todos sus fotogramas/audio con el lector del port.
Despues compila `aoe2dc.elf` y genera **`build/aoe2dc.cdi`**.
`DCTOOLS` selecciona otra instalacion del SDK; con `KOS_BASE` definido se usa
ese entorno de compilacion ya configurado.

El disco usa el esquema Audio/Data de DCLLM: `sh-elf-objcopy`, `scramble`,
`makeip`, `mkisofs -C 0,11702` y `cdi4dc`. No necesita Docker ni `mkdcdisc`.
Para recompilar codigo sin volver a convertir los videos, carga el entorno KOS:

```sh
source "$HOME/dctools/kos/environ.sh"
make
make disc
```

Abre de nuevo `build/aoe2dc.cdi` en Flycast: una sesion abierta con la version
anterior no se actualiza sola. La sustitucion del CDI es atomica para no
truncar el archivo que pueda tener abierto el emulador.

## Validacion y limites

- ELF SH-4 compilado con el toolchain de DCLLM; imagen CDI generada.
- CDI actualizado contrastando sus57152 sectores de datos contra el ISO y
  extrayendo/comparando1ST_READ.BIN, AGE2.ELF y ALL_DATA.BIN completos.
  Imagen134925975 bytes; boot442436 bytes. El ejecutable conserva la
  metadata original de edificios y la carga/enlace de comandos del recurso171.
  Los simbolos1EC350/26C360 y los despachos de tecnologias comprobados
  todavia se eliminan por GC: les faltan los callers de las clases/mundo.
  Esto no acredita una partida original ni una prueba nueva en Flycast.
- Regresiones del bloque original en `tests/ps2_app_runtime_test.cpp`:
  layout MSG, 13 entradas, tabla completa contra el ELF y ramas de la bomba
  de mensajes. No usan un constructor RGE_App simulado.
- Integracion ampliada a 506 unidades C/C++ enlazadas en SH-4. La prueba host
  `tests/decomp_hal_test.c` pasa tambien con AddressSanitizer/UndefinedBehaviorSanitizer:
  10 pantallas PS2, 10 fotogramas y 284119 pixeles no nulos, con comprobaciones
  ABI, SLP y entrada. La autocomprobacion SLP respeta el contrato booleano
  de los validadores y solo reubica las entradas marcadas. El recuento de
  unidades enlazadas no significa que todas sus funciones se hayan ejecutado
  ni demuestra gameplay; esta revision queda pendiente de probar en Flycast.
- Verificado en host (la demo sandbox que lo cubria se elimino): `tests/genie_data_test.c`
  comprueba unidades y graficos (por ejemplo, el arquero: 30 PV, alcance 4, 25
  de madera y 45 de oro). El movimiento, el combate y la carga de escenarios se
  cubren ahora con `make test-live-world` y `make test-campaign`.
- La autocomprobacion de entrada simula un raton que sigue suministrando
  estados: cada actualizacion consume solo uno, avanza el cursor una vez y
  no repite el evento de pulsacion mientras se mantiene el boton. Esta
  regresion fallo antes de corregir el adaptador y pasa despues, tambien
  con AddressSanitizer/UndefinedBehaviorSanitizer. El CDI esta regenerado;
  falta confirmar visualmente esta correccion en Flycast.
- Decodificadores SLP del PS2 corregidos: en `kind=3` cada fila ocupa
  `ceil(w/8)*4` bytes (PSMT4) y en `4.2k` los 16 bits bajos de `rec+4` son el
  desplazamiento de la tabla de contornos. Los 2671 fotogramas `4.2k` del disco
  la validan.
- Decodificacion completa con el codigo del port: **428, 338 y 2580
  fotogramas**, respectivamente. Audio no silencioso; en la intro recortada
  son 103,200 s de video y 103,184 s de audio.
- Pruebas de decodificacion en host con AddressSanitizer/UndefinedBehaviorSanitizer.
- Lectura del ELF y del indice de 1347 recursos probada en host; una captura
  del usuario confirma la version anterior de esa prueba en Flycast.
- Prueba anterior al recorte en Flycast con la consola serie
  (`-config config:Debug.SerialConsoleEnabled=yes`), igual que en DCLLM:
  Ensemble **428 fotogramas en 17 122 ms**, Microsoft **338 en 13 528 ms** y
  cinematica **2655 en 106 200 ms** (25 fps exactos), con el canal AICA
  reproduciendo y unos 176 KB/s de audio. Decodificacion de video ~5-24 ms por
  fotograma; presentacion 0,4 ms.
- Despues: `disc: ELF and resource index OK (1347 entries)` y `menu: shown`.
  Navegacion con el teclado de Flycast y repeticion de la cinematica
  registradas en la consola serie.
- Pendiente: consola Dreamcast real (los tiempos de Flycast son aproximados).

Para repetir las pruebas independientes de la consola:

```sh
source "$HOME/dctools/kos/environ.sh"
make test-runtime test-runtime-sanitize
make -j"$(sysctl -n hw.logicalcpu)" test-hal test-hal-sanitize \
  test-campaign test-campaign-sanitize test-group test-group-sanitize \
  test-tribe test-tribe-sanitize test-tribe-registration test-tribe-registration-sanitize \
  test-spatial-delete test-spatial-delete-sanitize test-terrain test-terrain-sanitize \
  test-action test-action-sanitize test-event test-event-sanitize \
  test-technology test-technology-sanitize test-live-world test-live-world-sanitize
make test-movie-clock
python3 tests/test_decomp_manifest.py
python3 build/actions_verify/verify_actions_update_mips.py build/disc/AGE2.ELF build/actions_verify/libps2_actions.dylib

cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  src/probe.c tests/probe_test.c -o build/probe_test
./build/probe_test build/disc/AGE2.ELF build/disc/ALL_DATA.BIN
cc -std=c11 -O2 -Wall -Wextra -Werror -pedantic \
  src/media.c src/media_reader.c tests/media_test.c -lm -o build/media_test
./build/media_test build/disc/MEDIA/ESLOGO.MPG 428
./build/media_test build/disc/MEDIA/MSLOGO.MPG 338
./build/media_test build/disc/MEDIA/AGE2.MPG 2580
```

Las pruebas nativas del motor comparten objetos por modo (normal/sanitizado),
con dependencias de cabeceras automaticas y compilacion paralela por fuente.
No se recompila el mismo motor completo por cada ejecutable de prueba.

Con el mismo entorno KOS, `python3 tools/decomp_manifest.py` recompila los
candidatos en SH-4 y host y comprueba el enlace completo del subconjunto
seleccionado. Guarda motivos de exclusion por fuente y errores de enlace en
`build/decomp_link_report.json`, incluso si falla el enlace. El informe no
demuestra equivalencia binaria ni cobertura funcional. El manifiesto de
compilacion solo se sustituye si pasan ambos enlaces.

La bateria de pruebas host/ASan/UBSan + `test_decomp_manifest.py` cubre hasta la
instanciacion en vivo de escenarios (`wallace_scn1`: 1647 objetos; `joan_scn1`:
2199 objetos), ordenes reales con `ps2_func_13A280`, desplazamiento por ticks,
dano/muerte de combate, niebla LOS (`ps2_func_1378C0`) y render host, junto con
`2700/2700` comprobaciones diferenciales bit a bit contra el binario MIPS R5900
`AGE2.ELF`. Queda por completar para el **Hito C** los triggers de campana,
IA `.per` en partida, audio AICA in-game, minimapa, menus de edificios y la
validacion interactiva sostenida en hardware real o emulador Flycast.

## Creditos

KallistiOS y sus contribuidores:
[licencia y atribucion](https://github.com/KallistiOS/KallistiOS/blob/master/doc/license/LICENSE.KOS).
PL_MPEG de Dominic Szablewski (MIT), revision
`c871f2be022ece7ef4f64230b4fb8e1fb9eb6023`, sin cambios.
El CDI incluye ambas licencias y los creditos de KallistiOS.

## Formatos del disco PS2 (investigados en este port)

- `ALL_DATA.BIN` concatena **tres** archivos DRS (`1.00tribe`) en los offsets
  0x0, 0x1405800 y 0x2cc4800; los offsets de cada uno son relativos a su
  cabecera. El segundo es el de interfaz: 111 entradas `bina` (definiciones de
  pantalla en texto y paletas JASC-PAL) y 210 imagenes de 8 bits sin comprimir.
- Los sprites `4.2k` del primer archivo usan los comandos de fila de SLP 2.0;
  la tabla de filas es de u16 o u32 segun su primer valor (2 o 4 por la altura).
  `tools/slp42k.py` decodifica sus **2671 fotogramas** sin errores.
- `tools/export_menu.py` exporta el cursor original a `UI/CURSOR.BIN` (menus)
  y todos sus fotogramas con la paleta del juego a `UI/CURSORS.BIN` (partida); los
  menus se componen en tiempo de ejecucion desde `ALL_DATA.BIN` y `AGE2.ELF`.
  `make AUTOTEST=1` crea un CDI que recorre los menus solo (16 pasos) y
  registra los tiempos por la consola serie.
- **Tabla maestra en `AGE2.ELF` (`0x3921d0`, offset `0x2923b0`):** 200 entradas de
  12 bytes que indexan los 45 721 sectores completos de `ALL_DATA.BIN`: 3 DRS,
  122 scripts IA `.per` tokenizados (`[4]`), 19 ficheros `.rms` tokenizados (`[5]`:
  14 mapas jugables + 3 `.inc`, `random_map.def` y `random.rmx`),
  5 campanas (`[7..11]`), 9 tablas Genie compartidas (`[163..171]`, 832,7 KB,
  con 426 tecnologias y 32 terrenos) y **14 tablas por civilizacion**
  (`[172..185]`, Gaia + 13 jugables, ~195 KB cada una).
- **Analisis de arquitectura y viabilidad:** ver
  `docs/architecture-ps2-to-dc.md`. `tools/alldata_catalog.py` verifica el
  catalogo completo y decodifica todos los lotes de terreno `4.1k` (21 entradas,
  169 fotogramas, 5239 filas sin errores); `tests/genie_data_test.c` valida el
  lector C11 (`src/genie_data.c`) integrado en el menu de opciones del CDI.
