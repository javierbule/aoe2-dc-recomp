# Analisis de arquitectura y viabilidad: PS2 (`AGE2.ELF`) hacia Dreamcast

Este documento recoge las mediciones reales sobre el binario de PS2
(`build/iso/AGE2.ELF`, variante PAL inglesa `SLES-50282` v2.00) y el archivo
maestro de recursos (`build/disc/ALL_DATA.BIN`), junto con la evaluacion tecnica
de como llevar el motor jugable a Sega Dreamcast (SH-4, 16 MiB RAM, 8 MiB VRAM,
2 MiB AICA Sound RAM).

---

## 1. Anatomia real de `AGE2.ELF` (PlayStation 2, Emotion Engine)

Medidas obtenidas directamente de las cabeceras ELF y analisis estatico de
instrucciones MIPS R5900 sobre `EN/AGE2_PS2.ELF` (`4,076,904` bytes):

| Segmento / Region | Rango virtual PS2 | Tamano | Funcion |
| :--- | :--- | :--- | :--- |
| `.text` (principal + init C++) | `0x00100000..0x0038a358` (+`0x4d6334..0x4d7140`) | **2.54 MiB** | ~10,629 funciones (~665,814 instrucciones) |
| `.rodata` + `.data` (`gp=0x4ea7c0`) | `0x0038a358..0x004e3020` | **1.35 MiB** | Tablas, vtables, cadenas y tabla maestra `ALL_DATA.BIN` |
| `.bss` estatico | `0x004e3020..0x017953a0` | **18.70 MiB** | 17.35 MiB en bloques >= 64 KB |
| **Total `PT_LOAD[0]`** | `0x00100000..0x017953a0` | **22.58 MiB** | Ocupacion estatica antes del heap dinamico |
| Heap dinamico | `0x017953a0..0x01d98000` | **6.01 MiB** | Tablas de partida, mapa, unidades e IA |
| Overlays `MWo3` (`*_CD.BIN`) | `0x01d98000` / `0x01ed7000` / `0x01f68000` | hasta **1.04 MiB** | `RMMMEMCD`, `LOBBY_CD`, `HIST_CD`, `SMENU_CD`, etc. |
| Buffer playfield software | `0x01f98c80` | **164 KB** | Framebuffer indexado 8-bit `640x262` en RDRAM |

### Perfil de instrucciones MIPS R5900 (`.text`)
- **62,522** instrucciones SIMD EE MMI de 128 bits (`op = 0x1c`)
- **68,515** operaciones MIPS de 64 bits (loads/stores/ALU de 64 bits)
- **17,062** instrucciones FPU (`COP1`)
- **70** instrucciones VU0 (`COP2`)

### Principales bloques estaticos de `.bss`
El `.bss` de PS2 asciende a **18.70 MiB** porque KCET dimensiono buffers fijos
para aprovechar los 32 MiB de RDRAM de PS2 sin fragmentacion:
- `0x01393240..0x01793240` (**4.00 MiB**): cache fija de sprites SLP (`SlpLoad`, `"SLP :: OVERFLOW!!!"`)
- `0x010c6fb8..0x01227830` (**1.38 MiB**)
- `0x0094796c..0x00a801d0` (**1.22 MiB**)
- `0x006f1b50..0x0081d120` (**1.17 MiB**)
- `0x0081d120..0x0092e820` (**1.07 MiB**)
- `0x00a97f10..0x00b6674c` (**826 KB**)
- `0x00b9b870..0x00c5b100` (**766 KB**)
- `0x00640008..0x006f1af0` (**711 KB**)

---

## 2. Tabla maestra descubierta dentro de `AGE2.ELF` -> `ALL_DATA.BIN`

`AGE2.ELF` contiene en `vaddr = 0x003921d0` (offset de archivo `0x002923b0`)
una tabla de **200 entradas** de 12 bytes (`<u32 size, u32 start_sector, u32 sector_count>`,
con sectores de 2048 bytes) que cubre el **100% de los 45,721 sectores**
(`93,636,608` bytes) de `ALL_DATA.BIN`:

| Indices | Contenido | Tamano | Detalle clave |
| :--- | :--- | :--- | :--- |
| `[0]` | DRS `graphics.drs` | 20.02 MiB | 1,347 sprites `4.2k` (unidades, edificios, efectos) |
| `[1]` | DRS `interfac.drs` | 24.74 MiB | 111 `bina` (pantallas + 26 paletas JASC) + 210 imagenes |
| `[2]` | DRS `terrain.drs` | 0.13 MiB | 21 lotes `4.1k` (baldosas isometricas `61x31`, `5,239` filas verificadas) |
| `[4]` | Pack IA `.per` tokenizado | 290.3 KB | **122 scripts IA** + tabla `per_str` (slots de 60 B) |
| `[5]` | Pack mapas `.rms` tokenizado | 36.1 KB | 19 ficheros: **14 mapas aleatorios** (`arabia.rms`..`team_islands.rms`) + `land_resources.inc`, `land_and_water_resources.inc`, `std_resources.inc`, `random_map.def`, `random.rmx` + `data_str` |
| `[7..11]` | Campanas (`1.00cam1..4, 8`) | 5.25 MiB | 5 campanas completas |
| `[12..162]` | Fondos, animaciones UI y 48 tablas de sombreado | ~33.6 MiB | Pantallas sin comprimir y LUTs de 64 KB |
| **`[163..171]`** | **9 tablas Genie compartidas pre-parseadas** | **832.7 KB** | Graficos, restricciones, **426 tecnologias** (`[165]`), efectos, colores, **32 terrenos** (`[168]`), bordes, sonidos (`[170]`), arbol/RMS |
| **`[172..185]`** | **14 tablas Genie por civilizacion** | **2.67 MiB** (total) | Gaia (223.5 KB, 720/750 unidades) + 13 civs (~193 KB c/u, 574-575/750 unidades) |

### Hallazgo critico: formato de terreno `4.1k` y tablas Genie pre-divididas
1. **Terrenos `4.1k` (`[2]`, IDs `15000..15024`):** Usan cabecera `"4.1k"`, `u32 frame_count` y registros de 16 bytes (`cmd_off`, `outline_off`, `w=61`, `h=31`, `hx`, `hy`), con el mismo bytecode de filas SLP 2.0 que `4.2k`. Todos los frames se decodifican en la geometria exacta de rombo isometrico `61x31`.
2. **Civilizaciones pre-divididas (`[172..185]`):** KCET separo la base de datos `empires2_x1` en tablas compartidas (`832.7 KB`) + 14 archivos independientes de civilizacion (`~195 KB` cada uno). Para una partida 1v1 (Gaia + 2 civilizaciones), la base de datos Genie completa ocupa solo **1.41 MiB** (`1,476,966` bytes) en RAM.

---

## 3. Restricciones comprobadas y alcance de la propuesta anterior

### Opcion A: Recompilacion estatica conservando el mapa de memoria — **NO CABE SIN CAMBIOS**
1. **Excede la RAM fisica antes de empezar:** `PT_LOAD[0]` exige **22.58 MiB** de memoria estatica frente a **16 MiB** totales de Main RAM en Dreamcast (sin contar stack, framebuffer ni driver de CD/KOS).
2. **Expansion de codigo en SH-4:** 665,814 instrucciones MIPS con 62,522 MMI (128-bit) y 68,515 ops de 64-bit generarian varios megabytes adicionales de codigo SH-4 emulado y registros sintéticos en memoria.
3. **Rasterizador software incompatible en CPU:** El motor de PS2 rasteriza por CPU un playfield de 8 bits de `640x262` en `0x1f98c80`; el SH-4 a 200 MHz no tiene el ancho de banda de RDRAM del Emotion Engine para replicar eso mas emulacion 64/128-bit a framerate estable.

Se consulta tambien
[aoe2-ps2-recomp, revision824f035cb2ff8f5820f78af8faf0bb7c39497c78](https://github.com/samuelcaldas/aoe2-ps2-recomp/tree/824f035cb2ff8f5820f78af8faf0bb7c39497c78):
su README declara que el bring-up de escritorio aun no alcanza un menu
verificado ni gameplay. Su ADR KCET y el analisis de puntos de dibujo
orientan la investigacion, no certifican ABI ni comportamiento en DC.
En particular, kt_gpu es despacho GS/presentacion, no una interfaz de
dibujo de unidades; se deben contrastar por separado los callers de
mapa, sprites y UI. No se importa el runtime PS2Recomp ni sus asignaciones
guest: la restriccion de memoria anterior sigue vigente.

Otra referencia es
[FreeAoE, revisionf5e46da59761868aa1814037f712f277c71b5bb3](https://github.com/sandsmark/freeaoe/tree/f5e46da59761868aa1814037f712f277c71b5bb3).
Su README describe escenarios, movimiento, ataque y construccion, pero
declara un motor nuevo, no una decompilacion. DataManager usa genieutils;
Sprite distingue frame, angulo, color de jugador, espejo y capas.
IRenderTarget separa destinos de dibujo, aunque Sprite depende de SFML.
Estos componentes orientan consultas sobre recursos y render, no prueban
equivalencia con las tablas/formato PS2. ActionMove implementa su propio
pathfinding y no sustituye la cadena original de ordenes. No se importa
codigo ni se cambia la simulacion: portar el motor completo C++20/SFML
seria otro proyecto y cualquier reutilizacion debe respetar GPLv3.

[OpenAoK, revision95cb8a059d960549a61e1e6eb0a0e0c96ebb9f6a](https://github.com/Zaydme/openaok/tree/95cb8a059d960549a61e1e6eb0a0e0c96ebb9f6a)
es otra reimplementacion, con nucleo MIT y componentes bajo otras licencias.
Publica builds de escritorio/movil/Switch y documenta economia, produccion,
IA, escenarios y victoria; no se ha ejecutado ni certificado aqui.
Su entrada es el CD PC de1999, no ALL_DATA.BIN de PS2. Usa C++20,
SDL2/FreeType/EnTT y simulacion fixed32.32 con operaciones intermedias128:
no es equivalente al codigo float32 del ELF ni un backend DC disponible.
Sirve como referencia funcional y de recursos; portar ese motor completo
seria una ruta distinta y no sustituye silenciosamente este port original.

### Opcion B anterior: motor nuevo compatible con los datos — **NO ES UN PORT DEL CODIGO**

La propuesta de escribir una simulacion nueva que lea tablas, sprites y mapas
del disco es una **reimplementacion**, no la migracion del motor original.
La demostracion que la implementaba (`src/world_sim.c`) se elimino del
proyecto: sus reglas de movimiento y combate no procedian del codigo de juego
original y no debian contarse como avance de portado.

Se retiran los presupuestos anteriores de una hipotetica partida 1v1: no
estaban medidos sobre un motor original ejecutandose en Dreamcast. Los
1.41 MiB de tablas del apartado 2 son bytes de entrada, no la ocupacion de
objetos Genie, punteros, caches, mapa, IA, audio y sistema en una partida.

Asignaciones de la antigua demostracion sandbox (eliminada), no de una partida original:

| Asignacion explicita en `dc_decomp_world_view` | Bytes |
| :--- | ---: |
| Framebuffer RGB565 `1024x448` en RAM | 917504 |
| Fondo RGB565 `1024x448` en RAM | 917504 |
| HUD indexado `640x448` en RAM | 286720 |
| Textura PVR RGB565 `1024x512` en VRAM | 1048576 |

No incluyen el codigo, KOS, framebuffers de video, tablas, sprites, cursores,
pila ni otras asignaciones. La cache actual limita cantidades de blobs y
fotogramas, **no** su presupuesto total en bytes. El mundo se compone por CPU
y se sube a una textura RGB565: no es todavia un renderer de mundo PAL8BPP
acelerado. PowerVR admite paletas, pero esa capacidad no prueba que este port
las use en el mundo ni que alcance 60 fps.

---

## 4. Historico de la demostracion compatible con datos (no port del motor)

1. **Fase 1 — Lector nativo Genie y diagnostico de memoria (completada en este hito):**
   - Parser C11 portable (`src/genie_data.c`) integrado en `aoe2dc.elf` que lee la tabla de 200 entradas de `AGE2.ELF`, valida las tablas compartidas `[163..171]`, terrenos `[168]`, tecnologias `[165]`, packs RMS/IA y las 14 civilizaciones `[172..185]` directamente desde `/cd/`, junto con lectura real de RAM/VRAM libres en Dreamcast.
2. **Fase 2 — Renderizador isometrico PowerVR (`4.1k` + `4.2k`):**
   - Subir paletas de `ALL_DATA.BIN` a `PVR_PAL_ARGB1555` / `ARGB8888`, decodificar lotes `4.1k` y sprites `4.2k` a texturas `PAL8BPP` twiddled bajo cache LRU, y renderizar un mapa isometrico navegable a 60 fps con cursor/seleccion.
3. **Fase 3 — Simulacion propia con metadatos Genie:**
   - Instanciacion de unidades/edificios desde las tablas de civilizacion `[172..185]`, recoleccion, movimiento/pathfinding por rejilla y combate basico alimentado por los atributos reales del disco.
   - **Avance:** `src/genie_data.c` lee los registros de unidad de las 14 civilizaciones (sin bytes sobrantes) y la tabla grafica `[163]` (5024 graficos con SLP, fotogramas, angulos, espejo y deltas). La simulacion propia inicial (`world_sim.c`) y su sandbox se eliminaron: las partidas usan solo el motor portado (`ps2_live_world` y modulos `ps2_*`).
   - **Combate:** lo resuelven `ps2_combat.c` y las acciones de ataque portadas; el parser conserva hasta cuatro clases de ataque/armadura. `make test-live-world` cubre ordenes de movimiento y ataque con datos reales.
   - **Contorno de seleccion:** el constructor `184340` inicia el modo 2; la ruta `31EEC0 -> 1D1150 -> 264450 -> 264A70 -> 264AD0` genera una huella al suelo, no la caja 3D estimada que usaba el port. `ps2_object_selection_geometry` usa `+94/+98/+9C`, la proyeccion `1D0350` y la rama circular `1F1800` de ocho/doce vertices; las pruebas comparan coordenadas y payload HP capturados ejecutando el ELF. `dc_live_play.c` consume los indices de paleta reales (normal FF blanco, bit2 F1 verde, bit4/1+8 F3 amarillo) y separa sprites/deltas por las capas 11 del contorno y 30 de la barra HP 24x2. Se elimina el ajuste por tamano/altura del sprite; la opacidad se cuenta una vez al decodificar cada frame en cache. El viewport usa ya la proyeccion global `1D0350` (`30*(x+y)`, `15*(y-x-z)`, elevacion 15); antes estaba girado 90 grados y las unidades parecian caminar de lado. El circulo del aldeano es el original (`obstruction_kind` 5). El doble clic porta `30C000`: mismo master id o interface kind 3, en pantalla, hasta 40 objetos; el intervalo de 500 ms / 4 px es un supuesto. No se anuncia paridad pixel a pixel del rasterizado PS2.
   - **Menus originales:** `src/menu_layout.c` modela main1 (`func_002569A0`), Campanas (`func_00254BB0`) y cam1..cam8 (`func_002553E4`/`func_002561F0`) con rectangulos, cadenas, fotogramas y foco inicial del ELF; `src/ps2_ui.c` lee cadenas, fuentes y tablas de banderas (0x484D20/0x485020). El numero de banderas es `func_00342B60` (desbloqueados + 1), salvo cam8, que siempre crea 7; sus fotogramas dependen de `func_00342CD0`. `src/dc_kcet_hal.c` compone todas las pantallas desde un estado residente con cache de recursos. No existe fila ni menu Dreamcast: solo las pantallas originales. `tests/menu_layout_test.c` verifica rutas, foco, etiquetas, fotogramas y zonas de clic con el ELF real.
   - **Ajustes de partida:** Random Map, Regicide y Death Match abren el lobby `scr3_1` desde Single Player. El panel resumen abre una reconstruccion parcial del popup `scr3_2` (sin 55004): usa el fondo, iconos SLP de fila y cadenas originales, y recrea las filas de dificultad, jugadores, mapa/tamano, recursos, poblacion, mapa revelado, edad, victoria y limites de tiempo/score. Cancel y B restauran los valores previos; OK los conserva. Faltan los desplegables originales. El clic de tabla abre la clase `0x900` (`0x380280`, "MP Setup Civ Screen", titulo `Civilization Setting`, mismo `scr3_2`): filas cada 33 px desde y=139, civilizacion en x=245, color en x=423, equipo en x=507, icono Technology Tree (158,397) y OK/Cancel (235/372,397). Esta portado con civilizacion, 8 colores y equipos -/1..4 (valores guardados, aun no simulados); Technology Tree no esta portado. En partida de un jugador el original solo ofrece "Computer" como tipo de slot, y la bandera `+0x991` que decide la entrada "Random" no esta resuelta. Los valores RMS ya usados (modo, mapa, tamano, cantidad de jugadores y civilizaciones) siguen alimentando la sesion. Los nuevos valores restantes se almacenan, pero todavia no se aplican a la simulacion ni al final de partida. Crater Lake y Migration no se ofrecen con IA, conforme a la validacion nativa y su cadena `0x09CF`. Saved Game sigue sin portar.
   - **Bloqueo de arranque con raton:** `func_0036D700` drena paquetes hasta que `func_00135118` devuelve cero. El adaptador Maple devolvia uno mientras hubiera raton conectado, dejando el programa en un bucle infinito antes del primer fotograma. El HAL entrega ahora un solo estado por actualizacion y despues cero, conserva los botones mantenidos y calcula sus flancos. `decomp_hal_test` ejercita la regresion mediante la autocomprobacion de entrada: fallo antes del cambio y pasa despues con y sin ASan/UBSan. Se muestra la etapa de carga y se presenta el mapa antes de sondear la entrada. CDI recompilado; comprobacion visual en Flycast todavia pendiente.
4. **Fase 4 — Mapas aleatorios (`.rms`), campanas, IA y audio `DATA.CAT`:**
   - Los `.rms` tokenizados (`[5]`) y reglas `.per` (`[4]`) se leen en host; el generador de mapas es aproximado. Los controles portados de ajustes ya se conectan a `ps2_rms_generate_session`, pero aun no reproducen toda la logica original del generador ni la pantalla completa de opciones.
   - `DATA.CAT` original se incorpora al CDI con verificacion SHA-1. `src/ps2_audio.c` decodifica efectos `IECS`/`SdDt` y voces en 12 bancos; reproduce las ocho secuencias KDT1 con instrumentos originales. Aunque el ELF pide `0x5000`, `SOUNDCD 0x49C` encola el candidato que avanza en `0x1C0` con cada vblank y evita las cuatro ultimas pistas. RMS usa ese recorrido con el reloj SH4, sin consumir el RNG del mapa y conservando el historial entre partidas; tutorial/campanas usan la misma rotacion, porque SOUNDCD sustituye todo cue >= `0x5000`, y entre pistas se esperan 551 vblanks.
   - El menu principal pide `0x3004` (`BGM_open`); `0x3005` (`BGM_town`) pertenece al lobby no portado. Los descriptores corresponden al `country=1` original (`0x100B`). Los cues `0x3000..0x3055` usan dos voces: chunks conjuntos de `0x5000` bytes, `0x2800` por voz y dos mitades iguales del ultimo resto. El port mantiene predictores independientes, entrega PCM16 intercalado e inicia AICA en estereo; la cola y el prellenado cuentan frames por canal. `0x3000` recorre A una vez y B en bucle: 2,4114/35,5733 s nominales. `0x3004` tiene 2692256 frames por canal, 61,0489 s, no la duracion mono doble que se habia atribuido al original. `0x3200..0x3202` conserva mono y LOOP_START/END+REPEAT. El menu mantiene su repeticion de extent anterior, sin atribuirla a un reinicio EE aun no recuperado.
   - Las regresiones comparan todo el PCM del menu durante dos vueltas y A/B/B con separacion independiente de canales, incluidos restos y predictores. Audio/RMS pasan ASan/UBSan y la compilacion SH4. Sigue pendiente validar la salida audible del nuevo estereo: Flycast no permitio automatizar la prueba por la proteccion de interaccion del escritorio. Las mediciones anteriores de deficit cero no prueban esta version.
   - Los bosques RMS usan los masters de E[168]/`random_map.def`: FOREST_TREE 411 (no OAKTREE 349), palmas 351, pinos 350 y bambu 348. Se comparte la seleccion de heading flag4 de `263A30` al crear objetos RMS, sin modificar poses guardadas de campanas. El render usa `2621E0` para respetar variantes no espejadas. Las pruebas contrastan Arabia/Baltic con la tabla real y comprueban diversidad en el mundo vivo; no convierten el generador RMS aproximado en una reproduccion completa.
   - El overlay del menu usa `0x40fe`/`0x40ff` para foco/activacion. `25D060` resuelve los IDs de muestra Genie `5000..6499` con la tabla de palabras de `AGE2.ELF` (offset `0x3855e0`), incluidos alias y nulos. `SOUNDCD.IRX` descarta los 364 cues inferiores a `0x1000`; no se sustituyen por otros sonidos.
---

## 5. Compilacion y enlace: alcance medido

`tools/decomp_audit.py` clasifica texto; sus etiquetas C11/C++/ASM no
demuestran que un archivo compile ni que su implementacion sea correcta.
El informe actual procede de ejecutar `tools/decomp_manifest.py` con los
compiladores SH-4 y host sobre los cambios locales descritos abajo:

| Estado final por archivo fuente | Cantidad |
| :--- | ---: |
| Seleccionado y enlace completo comprobado en SH-4 y host | 506 |
| Primer fallo de compilacion en SH-4 | 97 |
| Primer fallo de compilacion en host, tras compilar en SH-4 | 31 |
| Dependencias pendientes despues de la seleccion | 577 |
| Definiciones fuertes duplicadas | 15 |
| Solapamiento con runtime o sin definiciones propias | 3 |
| Excluido por filtro preventivo ASM/MMIO | 728 |
| Fuera del alcance actual del escaneo | 38 |
| **Total de fuentes inventariadas** | **1995** |

El filtro ASM/MMIO es textual, no prueba que cada fuente excluida carezca
de una variante portable. Los diagnosticos por archivo estan en
`build/decomp_link_report.json`; el subconjunto no se presenta como maximo
posible ni como porcentaje de portado.

En el binario actual (`aoe2dc.elf`) se compilan y enlazan **506 unidades C/C++**
del decomp, enumeradas en `decomp_units.mk`, con el compilador C++ SH-4 ya
disponible. La integracion ejecuta `func_00185230` sobre un adaptador de UI
nativo, no sobre una instancia original de partida, a traves de
`src/dc_kcet_hal.c`. `src/ps2_abi_bridge.cpp` adapta simbolos CodeWarrior.
Los fuentes upstream todavia contienen stubs debiles e implementaciones
incompletas: seleccionarlos para el enlace no los convierte en codigo
original completamente verificado.
Persisten avisos upstream en host sobre conversiones de punteros y
expresiones de layout; superar estas pruebas no los declara corregidos.

La prueba host pasa con y sin AddressSanitizer/UndefinedBehaviorSanitizer:
10 pantallas PS2, 10 fotogramas, 284119 pixeles no nulos y comprobaciones de
ABI, SLP y entrada. Esto verifica los caminos ejercitados por la prueba, no
todas las funciones de las 506 unidades ni una partida jugable. La revision
actual compila para SH-4 y genera CDI; su ejecucion en Flycast y consola real
queda pendiente.

---

## 6. Port del codigo original: bloque contrastado con SLES-50282

### Fuente y criterio de aceptacion

- Decompilado de partida: commit `505de76dfcb1f3a2eab081a4370d517cb16025ee`.
  Hay cambios locales de port en `include/game_window.h`,
  `src/app/tribe_app.cpp` y `src/app/screen_manager.cpp`; no son el commit
  upstream sin modificar.
- Binario de contraste: `build/disc/AGE2.ELF`, SHA-1
  `f478e19f2059d52899b691483ef5c7522e30e17c`.
- Se desensamblaron las regiones siguientes con Rabbitizer 1.16.2 en modo
  R5900. Las direcciones se convirtieron a offsets mediante `PT_LOAD`, no
  suponiendo que direccion virtual y offset de archivo coinciden.
- Compilar/enlazar no certifica matching MIPS, equivalencia de todo el motor,
  disponibilidad de los servicios llamados ni ejecucion en Dreamcast.

| Bloque original | Ruta utilizada | Resultado y limite |
| :--- | :--- | :--- |
| `0x00185160`, 208 bytes | `render_manager_input_translate.cpp`, a traves de `func_185160` | Clasificador original de pulsacion/liberacion; ya no se sustituye por `return 1`. |
| `0x00391C30`, 156 bytes | `src/ps2_app_data.cpp` | Tabla completa y tipada de 13 entradas. El extractor generico solo reservaba 64 bytes; faltaban entradas leidas por el clasificador. |
| `0x00185230`, 428 bytes | `src/app/tribe_app.cpp` | Bucle corregido a partir del MIPS y de `render_manager_loop.cpp`, otra implementacion del mismo simbolo que no era la seleccionada por el enlace. |
| Campos de `MSG` | `include/game_window.h` | 28 bytes y `lParam` en `+12`, tambien en host LP64; antes `long` alteraba el layout. |
| `0x00188140`, 8 bytes | `func_188140` del HAL | Lectura real del byte `self+0x9B8`, no exito constante. |
| `0x00388010` | Adaptador del HAL | Solo se respeta la salida sin notificacion cuando el contador `D_004E8F20 <= 0`. Si hay una notificacion pendiente, el backend GS no esta portado y se registra error; no se presenta como implementacion completa. |

Huellas SHA-256 de las regiones originales, para identificar la evidencia
sin distribuir codigo binario del juego:

```text
00185160+D0  23aa81a7246b51fc6934a0961c44b6341a5ee86618e771bcf0294e2655ba9896
00185230+1AC 552781069ca18af2d4a3e88eda64b441e19e6f8f2ee06745aefb6c92e35f2426
00188140+8   e0e028cb7dd6f40ca64258d98be23ca2be34b71aad3248eaef399745e6607f30
00391C30+9C  ba99d6ebedd0a92199bf05114b6c79a98f4375db82cc797d3728be899762c2a4
```

La validacion final extrajo tambien la tabla del ELF SH-4 enlazado:
sus 156 bytes coinciden con el ELF PS2 y con la huella anterior, no solo
con la tabla compilada para host.

### Comportamiento preservado del bucle

1. Inicializa `self+0x1C` a cero y el `MSG` vacio de origen.
2. Consulta la cola **antes** de procesar un mensaje. La version anterior
   procesaba primero el mensaje vacio y podia producir un fotograma fantasma.
3. Trata `WM_QUIT` segun `D_004E89C4`, incluida la continuacion de una salida.
4. Invoca el slot CodeWarrior `+0xA8`: devolver cero omite ese mensaje, no
   termina el bucle.
5. Clasifica los mensajes con la tabla original; conserva el puntero activo
   `D_004E89C8`, suprime pulsaciones incompatibles y reconoce la liberacion
   correspondiente, con las mismas condiciones sobre `wParam`.
6. Traduce y despacha solo en las ramas originales. Invoca el slot `+0xAC`
   al terminar el drenaje, tambien si salio por `WM_QUIT`.

Cada llamada virtual recarga la vtable de `self`, como los `lw` de
`0x00185294` y `0x001853AC`; no se conserva una tabla anterior si un
callback la cambia. La regresion con una o dos entradas fallo antes de
corregir esa captura y comprueba tanto la siguiente pretraduccion como
la llamada idle final.

El puntero activo tiene anchura **nativa**; no puede usarse un BSS generico
de cuatro bytes en un host de 64 bits. `src/ps2_app_data.cpp` es propietario
de estas definiciones y el extractor las excluye para no generar copias
truncadas o de tipo incorrecto.

### Cadena de campanas y escenarios (`src/ps2_campaign.c`)

Port en C de las funciones siguientes, desensambladas del mismo ELF. Los
nombres `ps2_func_XXXXXX` conservan la direccion original; las desviaciones
llevan el comentario `DC:` en el codigo.

| Original | Funcion |
| :--- | :--- |
| `0x0021BC30` | Lector de recursos: LBA `inicio + offset>>11`, lectura directa (modo raw o alineada) o rebote por el area `0x1E98000` en bloques de `0x100000`. |
| `0x00219FB0`, `0x0021A040`, `0x0021A0A0`, `0x0021A0F0`, `0x0021A100`, `0x0021A4E0`, `0x0021A500` | Dos ficheros en memoria (`0xC5C2A0`): abrir, cerrar, leer con limite y banderas. |
| `0x00226D40`, `0x00226BF0` | Lectura/cierre del motor sobre esos ficheros, con contadores `gp`. |
| `0x00188C20`, `0x00188CF0`, `0x00188DB0`, `0x00188DC0`, `0x00188DD0` | Informacion de campana: contenedores `[7..11]` segun `D_391CF0`, cabecera `"1.00"`, entradas de 72 bytes en `D_567CA0`, apertura de un escenario. |
| `0x00342820` ... `0x00342D20` | Registro de progreso: iniciar, enlazar, re-enlazar, seleccionar (`342AB0`), lista desbloqueada (`342B60`), completar (`342C30`), consultar y abrir. |
| `0x003322F0` | Puerta de version: lee 4 bytes y acepta `"1.14"`..`"1.19"` (tabla `0x4D1E20`). |

Desviaciones documentadas:

- `func_12C388` reintenta la lectura de CD indefinidamente y suma 50000 al
  LBA; el port lee `ALL_DATA.BIN` por LBA relativo y devuelve error.
- `D_567CA0` reserva 5 x `0x1B0` bytes, pero `cam8` (7 escenarios, 504
  bytes) desborda 72 bytes en el original; el port da almacenamiento real
  a ese exceso.
- Se acotan accesos que el original no comprueba (slots, `status[7]`,
  nombre de 12 bytes, area de rebote de `0x168000` bytes).
- La rama de overlay IOP de `0x226BF0` (`gp-0x745C == 1`) no se usa en este
  camino y no esta portada.

**Lectura del mundo (vt+0x50 = TRIBE `func_314710`) portada** en
`src/ps2_scenario.c`: cabecera, id siguiente, objeto escenario
(`func_304460`), mapa (`func_1CB4D0`, inicializacion de casillas de 0x1C
bytes de `func_1C98A0`, clasificacion de pendientes de `func_1CFCD0`,
reproyeccion de `func_1C9FA0` e invalidacion de `func_1C9E00`), datos de
jugador 1 (vt+0x68 = `func_2DDA20`), unidades (registros de 29 bytes),
datos de jugador 2 (vt+0x70
= `func_2036A0`, diplomacia, `func_315560` victoria) y disparadores
(`func_3033E0`, `func_3027D0`, `func_301760`, `func_300CC0`). Los 31
escenarios se consumen exactamente hasta EOF. **No portado** (marcado en el
codigo): efectos de `func_1C98A0` sobre gestores del motor, callbacks de
visibilidad/objetos de `func_1CF3E0`, conexion del actualizador de terreno
`func_1CF9B0` a los gestores reales,
inicializadores de clase y fabricas restantes llamadas desde vt+0x64 (`0x2DCC30`),
IA (`func_2D3310`), post-proceso
(`func_23A090`...), `func_185060` y el ciclo de partida. La interfaz llama a
`ps2_campaign_try_scenario` (enlace DC) y muestra
`"<escenario> v1.18 OK WxH Nu Tt"` (mapa, unidades, disparadores).
Con un perfil nuevo `func_342B60` solo devuelve el primer
escenario de cada campana, como el original. Tutorial busca `"cam8"`
igual que `func_00258A80`.

El camino de geometria de `func_1CF3E0` se porta para sus tres banderas a
cero y mapa recien cargado, sin objetos. No altera las alturas del fichero.
`ps2_scn_map_to_screen` porta `func_1CAFB0` con bandera cero, incluida la
interpolacion de los 17 tipos de pendiente, truncado de cada desplazamiento
y limite superior `dimension - 0.005f` (`D_4E28C0`). Son estructuras nativas:
no se interpretan las tablas de punteros PS2 como punteros del host LP64.
Las formulas se contrastaron localmente contra las instrucciones MIPS del
ELF: 6561 vecindarios de alturas y 3332 proyecciones fraccionarias coinciden.
Esto verifica estas rutinas, no el renderizado ni una partida completa.

`src/ps2_object.c` porta la seleccion y despacho de `func_2DCC30`: los 19 ids
filtrados, fabrica del master (vt+0x34), ramas de estado vt+0x7C/+0x80,
orientacion vt+0xC4 o byte +0x35 y la llamada de edificios a
`func_26EAB0(10000)`. Esta ultima conserva la recursion en los cuatro hijos,
el progreso, los puntos de vida y la llamada vt+0x70 con estado 2.
Su rama con bandera `0x800` depende de `func_26E9C0` y `func_271220`:
devuelve error explicito; no se omiten esos efectos ni se simula exito.
La carga del escenario sigue guardando registros, no instancias de
`ps2_object_t`. Los tests usan dobles de las fabricas y metodos para verificar
el despacho. Una comprobacion
local de 105 combinaciones contra MIPS verifica tambien el orden de llamadas
y los campos modificados, pero no ejecuta las fabricas originales.

Los pools nativos portan `func_366F90`, `func_367230` y `func_367470`:
3800 slots normales, 3000 de tipo 10, 200 de tipo 60 y 500 de tipo 25.
Solo el tipo 10 pasa al pool normal cuando agota su pool dedicado.
Los huecos normales liberados se buscan desde el indice cero; si no hay
huecos pendientes, se avanza el contador de slots nuevos. El reset conserva
los objetos y sus vtables, solo limpia el byte `+0x38` y los contadores.
La liberacion llama a vt+0x14 con argumento 1 para slots especiales;
un tipo 10 alojado en el pool normal usa vt+0x398 y sus contadores.
Los callbacks de destruccion todavia no estan portados. En DC, liberar
punteros ajenos o slots ya libres produce un error sin tocar los contadores.
La comprobacion local de 42 estados completos de pools contra MIPS incluye
agotamiento, reutilizacion, desbordamiento de tipo 10 y orden de liberacion;
los metodos de destruccion son dobles de prueba.

Las entradas de fabrica `func_1C2DC0` (tipo 20) y `func_2D5E60` (tipo 80)
comparan los dos enteros de 16 bits de la lista del jugador (`func_1EBA00`),
reservan en el pool y llaman a vt+0x0C con master, propietario, argumento 1
y coordenadas. Se verifican localmente 20 llamadas contra MIPS, incluidos
limites con signo, pool agotado y huecos reciclados. El inicializador es un
doble, no el cuerpo original. En DC, si falta vt+0x0C se diagnostica el error
y se deshace esa reserva antes de devolver NULL. Las clases completas
siguen pendientes: `func_367740` despacha tipos 10/20/30/40/50/70/80 a
`func_263700`/`func_151A80`/`func_1DBEA0`/`func_139A10`/`func_194C60`/
`func_272C20`/`func_26B360`, con registro, graficos y gestores del mundo.
No se sustituyen por `calloc` ni se conecta una fabrica incompleta a la UI.

El constructor base `func_263A30` depende del registro mundial de ids.
`ps2_object_registry_t` porta su tabla de 10.000 punteros nativos
(capacidad fijada por `func_32E8C0` en `0x32E8E0`), busqueda `func_332E60`
y seleccion `func_332EA0`. La seleccion no inserta ni reserva un objeto:
empieza en el cursor, salta entradas ocupadas y vuelve al indice cero.
El modo forzado devuelve el id indicado, aunque este ocupado, sin mover
el cursor ni sobrescribir esa entrada. Coinciden contra MIPS 2330 casos,
incluidos 32 casos forzados y vueltas sobre la tabla de 10.000 entradas.
Desviacion de seguridad DC: una tabla llena da error explicito y -1,
conservando el avance del cursor; el original devuelve capacidad como id,
que esta fuera de rango. `ps2_object_registry_init` inicializa solo esta
subestructura, no es un constructor RGE/TRIBE.
Las listas densas de jugador portan `func_1EBA00` (llena, comparacion con
signo), `func_1EBAA0` (anadir sin escribir el indice del objeto) y
`func_1EBB10` (retirar e intercambiar con el ultimo). Un indice valido
prevalece sobre el puntero; en otro caso se busca el objeto. El bloqueo
suprime solo la retirada. Se conservan las diferencias de escritura del
indice entre retirar por indice y por busqueda; 630 estados coinciden con MIPS.

Las listas de membresia TRIBE requieren tambien `func_1ECAE0` y
`func_1ECA30`. Se portan con nodos nativos objeto/siguiente/anterior:
insercion en cabeza y retirada por nodo suministrado o primer payload
coincidente, incluidos duplicados y NULL. Solo se libera el nodo.
El contador conserva los 16 bits del ELF, sin rechazar un valor negativo
producido por desbordamiento. Coinciden 390 estados MIPS; en esa comprobacion
solo se sustituyen las llamadas PS2 de asignacion/liberacion, no los cuerpos
de lista. C usa su asignador real y pasa ASan/UBSan.
Desviacion de seguridad DC: un nodo suministrado ajeno a una lista no vacia
se diagnostica sin liberarlo ni modificar ninguna lista. El nodo suministrado
se valida recorriendo la lista; el ELF lo acepta sin comprobar pertenencia.

`func_207AB0`/`func_207C30` actualizan ambos juegos de estadisticas:
750 ids, 100 clases y dos agregados por lugar de entrenamiento.
Se resuelven alias y alternativas de edificio en el orden del ELF.
La supresion de clases/agregados usa el edificio seleccionado antes de
resolver su alternativa; una clase invalida no deshace el incremento por id.
Los contadores conservan el desbordamiento de 16 bits. Coinciden 672
estados MIPS, incluidos valores iniciales 32767/-32768.

El alta/baja base RGE `func_2077B0`/`func_207890` actualiza ambos juegos,
escoge lista `+0x80` si bandera 1, `+0x8C` si bandera 4 o `+0x74` en otro
caso, y llama al mundo por vt+0x98/+0x9C. `func_332F60`/`func_333000`
portan esas entradas RGE; `func_264120` retira el objeto por los metodos
virtuales del propietario, selecciona otro id y lo registra de nuevo.
Las vtables nativas representan solo estas interfaces, no un mundo/jugador
completo. `ps2_object_registry_init` instala los metodos RGE del registro;
el propietario debe proporcionar sus metodos reales, no una sustitucion
RGE silenciosa para un jugador TRIBE.

Se conserva el orden de insercion antes de reasignar una colision forzada:
la retirada reentrante puede limpiar el slot recien escrito. El contador
mundial tambien aumenta en reemplazos y disminuye en ids validos vacios,
como el ELF, con aritmetica de 32 bits. No se convierte en un recuento de
punteros distintos. Coinciden 768 estados completos contra MIPS, usando
cuerpos RGE reales, sin dobles de llamadas virtuales: tres listas,
indices movidos, ids forzados/fuera de capacidad, bloqueo y limites de 32 bits.
Las entradas nativas invalidas y los servicios ausentes producen error;
un fallo puede llegar despues de modificar contadores/listas, no es una
transaccion ni una inicializacion de partida completada.

Los overrides TRIBE de jugador vt+0x110/+0x114
(`func_2E14C0`/`func_2E15D0`) tambien estan portados, con IA y listas
especiales; su contraste compuesto se detalla en la seccion de registro AI.
Falta construir las clases y enlazar su estado real, no los cuerpos de
estos overrides. No se usan callbacks vacios como sustitutos.

Los cuerpos base `263700`/`263A30` ya estan portados como interfaces
prestadas, sin instalar una clase parcial. El reset escribe solo los
campos originales y conserva tipo de pool/otros payloads; enabled se
prueba con los32 bits, no solo el byte. La inicializacion asigna
propietario/master, limpia los campos base, calcula flags1/4, aplica
almacenamiento/recursos reales, selecciona id y solo despues limpia
lista de sprites y fija posicion. Llama al vt+4C real, borra grafico
previo, aplica RNG original para flag4/angles y conserva el clamp
angles-1 cuando random32767 produce angles. Sigue vt+44 real, alta
del propietario vt+110, sonido de creacion solo para propietario
actual y limpieza `26A420`. No hay rollback de efectos anteriores.
El id que produce master+30 se lee del archivo y se contrasta con un
binding identidad sonoro en los8183 masters; no se inventa una muestra.
`151A80` llama al reset base desactivado; enabled0 conserva f68.
`151BB0` ejecuta la inicializacion base, borra f68, retira flag1
mediante baja/re-alta RGE y crea la lista por vt+2D0 si falta.
`2641D0` asigna almacenamiento propio y `1820D0` fija headNULL y
propietario prestado. El segundo vt+4C vuelve a dar de alta el
grafico de reposo con los pools originales; no es una lista simulada.
Su limpieza requiere `1824A0` antes de liberar el almacenamiento.
`1E3710` borra6C..84/flag40/C4, llama al vt+1EC real, reinicia cache
y vectores9C/A8 y libera B4/B8/BC mediante los pools de rutas reales.
No usa frees opacos ni elimina los efectos anteriores a un error.
`1DBEA0` preserva el orden original de resets base/derivado y el
enabled completo. `1DC180` llama a reset y151BB0, aplica RNG para
flag2/angles>=2 y calcula `(TAU/angles)*entero` con los redondeos
separados. No aplica el clamp discreto de263A30; normaliza una sola
vez con comparacion estricta y refresca vt+2E8 incluso sin grafico.
La limpieza con payloads vivos coincide ademas en56 snapshots completos
de objeto/buffer/pools de rutas/bitmaps/lista del mundo y asignaciones:
vt+1EC `1DED60`/`369AA0`, pools0/20/29/30/50/70/255, alias B4/B8,
hija liberada antes de B8 y gate world31; sin sustituir sus callees.
`139A10` borra C8 antes del padre desactivado; enabled0 conserva C5/CC.
`139C80` ejecuta1DC180, borra C5 y obtiene CC por el vt+324 real.
`194C60` conserva el mismo encadenamiento de constructores desactivados.
`194E90` borra los9 punteros D0/C6/F4/C7/F8 antes del padre; solo
despues borra FC/flag80. No se adelantan esos resets a un fallo.
Coinciden944 snapshots completos de objeto, jugador, registro10000,
recursos, mapa/tiles, ocupacion, obstrucciones/pool/celdas, RNG,
listas y pools completos de sprites/acciones y eventos sonoros ordenados.
Se ejecutan cuerpos RGE y targets graficos reales; el adaptador nativo
`367EE0` selecciona los mismos `266D20`/`1DCFE0`/`197E40` originales
de vt+44 para tipos10/20/25/30/40/50. Incluye vida-/0/+, tipo25,
enabled0/1/256/-256, campos preservados, angles0/1/2/7/8/255, NaN/Inf,
sonido genuinamente ausente o recurso del fixture, disabled y
propietario actual/distinto. Solo las fronteras de memoria/plataforma
y `25D2D0`/`25D060` se sustituyen para observar eventos; no acredita
carga de muestras ni playback DC. Native/ASan/UBSan/HAL/SH-4 correctos.
Los cuerpos de tipo70 `272C20`/`272E80` estan implementados sobre vistas
prestadas. Conservan el padre194C60/194E90, los resets100..124 y el gate
enabled completo; el inicializador usa el vt+374 real276D50, copia
master148 como bits, actualiza272A90 y convierte recurso65 mediante el
SDK original. Los costes signed/modo1 se envian por vt+7C a98/164, salvo
master.type80. Coinciden1024 snapshots MIPS compuestos completos:
objeto, jugador, registro10000, recursos200, tiles/ocupacion/obstrucciones,
graficos/sprites, listas4200, estados1260, puntos/rutas, heap, audio
observado y RNG. Incluye clases0..63, jugador0/1, NaN senalizador en148,
costes signed y modos completos, enabled0/1/256/-256 y limpieza real.
Native/ASan/UBSan/HAL/SH-4 correctos. El fixture RGE no sustituye al
jugador TRIBE ni acredita una clase instalada o playback DC.
El cuerpo de inicializacion de edificios `26BA70` reutiliza `272E80`,
los virtuales originales de estado/grafico/acciones y los servicios
`207C30`, `26E560`, `270A20`, `26E940`, `30FF80` y `1ECD00`. Sus vistas
de overlap, vecinos y terreno son prestadas; el byte diferido de pintura
apunta al objeto actual. Una prueba nativa recorre clase51 con pool80,
mapa regional, registry y tres listas independientes. Faltan la
comparacion MIPS de sus demas ramas. El constructor `26B360` tambien
conserva sus resets y llamadas originales: `272C20` con enabled=0,
`26BA70` con enabled distinto de cero, y `1ECBF0` sobre el word real de
visibilidad cuando permite registrar huella. Hay una segunda prueba
nativa/sanitizada para la rama disabled con huella y flag8000. Ni estas
pruebas ni los cuerpos aislados instalan una vtable completa o acreditan
jugabilidad.
La rama completa `26B360` con enabled=0 ahora coincide en1024 casos MIPS,
958 words por snapshot:91 campos escalares, presencia de32 punteros,
capacidad/count y los200 records de huellas, mas32 words del plano de
visibilidad compartido. Se ejecutan los padres originales y el virtual
`1DED60` de la tabla real `4DC2D0`; no se sustituye motor ni SDK.
Ocho shards de128 casos verifican854 llamadas a `1ECBF0`,257 inserciones,
767 no-inserciones y1708 conversiones `123350`, con extremos signed16
de clase, propietario distinto, duplicados, capacidad agotada y la
referencia alternativa a F4 para master.type>=50/C6>0.
La comprobacion del codigo original tambien corrigio `26BA70`: sus
fabricas usan s3/s2 (master/owner de entrada), mientras las condiciones
posteriores a estado, grafico, vecinos, terreno, obstruccion y fabrica
recargan self. Una prueba con sustitucion de master y propietario fallo
antes de la correccion y pasa despues, junto con el rechazo diagnosticado
de child id=-2 (solo -1 es el sentinel de omision).
El fixture enabled sigue usando el setter RGE `268200`. La tabla real
de edificios selecciona `26C600` en vt+70, que llama a `273970`; esos
cuerpos aun no estan portados. Las pruebas de capacidades no acreditan
esa transicion ni una clase de edificios original instalada.

El cuerpo base de cambio de propietario `267530` esta implementado sin
instalarlo como sustituto del override `26DE90`. Conserva el lookup por
master.id (entrada NULL: no-op), captura/escala HP antes de transferir,
quita/concede recursos, retira/anade registro, selecciona standing/dying
o standing como fallback y conserva el skip de grafico NULL. El setter
se ejecuta antes de asignar master/owner nuevos; el evento523 usa el
virtual actual y el numero completo del propietario destino.
Cinco pruebas nativas/sanitizadas verifican no-op, recursos, registros,
HP, graficos standing/dying, retirada de seleccion, state2/LOS cero y
transferencia positiva de visibilidad en los nueve tiles de un mapa3x3
usando las tablas originales. El diferencial del cuerpo completo tiene
896 casos disjuntos en ocho shards de112, snapshots de30.667 words:
91 escalares, presencia de32 punteros, identidad de owner/master/grafico,
metadata y10.000 huecos del registro, listas de ambos propietarios,
contadores y200 recursos por jugador; seleccion/cache/40 slots; metadata
y los dos buffers completos de40.000 bytes de visibilidad, words reales
del plano compartido y bytes f09 de tiles. Estados0/1/2/3/7, flags0/1/4/5,
HP origen positivo1/20/32767, HP destino signed16 con extremos y cero,
HP actual finito incluido -0, standing/dying/fallback y grafico
destino NULL. Son452 transferencias,444 no-op y228 cambios de grafico.
Las256 pruebas adicionales de seleccion/state2 y128 de LOS positiva
amplian los512 casos iniciales; las repeticiones no se cuentan otra vez.
Conteos exactos: `267530`=896; `2077B0`/`1EBAA0`/`332F60`=1348;
`207890`/`1EBB10`/`333000`=452; `207AB0`/`207C30`=1800; `204160`=904;
`2634A0`=456; `2673D0`=228; `2643C0`/`264290`/`196AD0`=452;
`205F70`/`206010`=96; `268A60`/`268C30`/`147FC0`=130;
`137AA0`/`137EA0`=68; `123350`=532.
Maximo2419 instrucciones por caso, sin hooks de motor ni SDK. La LOS
positiva usa las tablas ELF sin modificar y los row pointers reales de
counts y visibilidad. Los tiles ya estan explorados: no acredita las
notificaciones de nueva exploracion ni vision aliada.

La cancelacion de objetivo `14BCE0`, dependencia de `1950D0`, tambien
esta completa: conserva historia/coords si f44[3]==-1; para cualquier
otro signed16 (incluido -2) copia id/kind a f60 y pone id/kind/coords=-1.
Una prueba nativa cubre el objetivo negativo y la segunda cancelacion
sin efectos. Coincide en256 casos MIPS,512 llamadas por repeticion,
13 words del paquete nativo y preservacion del estado MIPS completo
de384 bytes, sin hooks. El virtual de comportamiento usado por1950D0
y la cadena de cancelacion de ordenes siguen pendientes.

Con los objetos de produccion finales se han repetido896 cambios de
propietario y1024 edificios disabled: todos PASS; la segunda familia
mantiene958 words y257 inserciones/767 no-inserciones.
Native/ASan/UBSan, espacial, SH4 estricto y ELF correctos. El override
26DE90 llama al padre274970 (su rama de clase1 necesita13AB90); no se
sustituye por267530. Siguen pendientes esos cuerpos, las transiciones
26C600/273970, una clase instalada y la jugabilidad original.
`266430` (vt+34 de dano compartido) escoge la ultima entrada con
umbral estrictamente menor para el porcentaje nuevo y el antiguo
(`100-1233E0(100*hp/mhp)` byte); modo2 usa vt+4C y al retirar restaura
standing salvo que la nueva tambien sea modo2; modos0/1 usan `182610`
orden0x5A y `1827B0`, el modo1 con dos offsets RNG y `1D0350`.
Diferencial: 1024 casos/14.336 pasos en ocho shards, max1735
instrucciones, pools/listas/tiles/f34/RNG identicos; solo memset y
la frontera vt+4C registrada.
`2E00D0` devuelve0 sin master o tipo<0x46; clases0x31/0x34/0x27/0x1B/3
comparan `207DB0`>=200 y el resto atributo11 > trunc(atributo32) o100
con app+0x9BC. `150F50` cancela una vez el objetivo ante 0x1FA con
value0==f44[2] y f44[0]==-1 (0x262 solo con f44[2] 0x262/0x268),
guarda f138, reduce la cola a f35 y la limpia con id -1. Destruccion:
`26E710` pone flag0x200 y llama `26E750` (26A540, deseleccion, reembolso
por fraccion no construida via owner vt+7C, hp=0, vt+7C propio y owner
vt+158); `2742C0`/`2796E0` son no-op para sus clases y si no usan
flag0x200/vt+80 o `267E60`. `2E1870` sin IA es no-op; la ruta IA se
diagnostica. Diferenciales: 4096+4096+3072 casos en ocho shards; el
emulador satura x/0 a +-FLT_MAX como el EE.
`274970` (vt+58 tipo70): fD0[i][5]=numero nuevo (solo id>=0); clase1
llama `13AB90` (vtB8, `267530`, vt310(0)); sin master destino devuelve1.
Si no: `205F70` si f36&1, `2643C0`, vt114/vt110, vtF8/vtF4 en estado2,
`272A90` -1/+1, hp=nuevo.hp*hp/viejo.hp, vt4C standing, `264290`,
`150F50` con timestamp del registro, vt168(0x20B) y, si pool 0x46 supera
`2E00D0`, vt358 y aviso global 0xDAC8. Diferencial: 3072 casos, max3654.
vt+B8 del tipo70 `1950D0` llama a la base RGE `13AA40` (vacia fCC con
`138D10` salvo que `1397A0`, vt+34 de la accion cabeza, sea no cero) y, con
slot de comportamiento, vt+5C(0) y `14BCE0`; la vt+B8 recibe la vista de
cambio de dueno (prueba nativa).
La vt+B8 de edificios `270EF0` ignora los masters 0x32/0xC7/0x114; si no,
`1950D0` y, con accion cabeza en f12C (`139860`), `1397A0`+`138D10`; sin
ella cancela la produccion `270530`: por cada entrada {id,count} de f150
reembolsa count veces `2E04D0` (costes del master tipo>=0x46 con modo) y
llama owner vt+7C(0x50, count*-`2E6C60`, 0); investigacion f154!=-1 avisa
game vt+44(0x7D, numero, f154); limpia f157/f158, `138D10`(f14C), f159++ y
`26FF60` libera f150. f150 es ahora un array nativo malloc. Diferencial:
4096 casos en ocho shards, max1000 instrucciones.
El CDI restringido permanece intacto.
El registro de huellas de edificios `1ECBD0` inicializa owner/capacidad200/
count sin limpiar sus arrays. `1ECBF0` omite propietario distinto,
duplicados y capacidad agotada; guarda objeto, celda, primer word e id,
o referencia al campo F4 para tipo>=50/C6>0. `1ECD00` busca el objeto,
intercambia con la ultima entrada si procede y borra todos los campos
del slot liberado. Coinciden406 operaciones y snapshots completos de
las200 entradas contra los cuerpos originales. Es una vista de servicio
prestada: aun falta conectarla al `26B360`/`26BA70` completo y a la
representacion real del mundo.
`26E940` retira la obstruccion solo con construction==0 y flag800
desactivado; despues recarga el propietario y elimina la huella.
`26E9C0` borra primero flag800, filtra clases51/54 y parent130/clase39,
registra la celda del plano de VISIBILIDAD, inserta la obstruccion y
recarga owner/world+18 para object+C0 despues de sus callbacks.
No se captura el reloj ni el registro del propietario en una vista previa.
Coinciden802 snapshots completos contra MIPS con los `1ECBF0`/`1ECD00`/
`1EDA80`/`1EDF20` reales: planos separados, listas200, pools, backing,
flags, NaN, signed-zero y reloj signed. Un callback `1ECFC0` original
cambia world+18 durante la insercion y se verifica su valor posterior.
Native/ASan/UBSan/HAL/SH-4 correctos; no instala una clase tipo80 parcial.
Las pruebas nativas cubren ademas el cambio de propietario en el callback:
la retirada usa la lista del nuevo owner y el alta toma su reloj posterior.
La busqueda espacial `1D1100` conserva el primer match de clase signed16
contra un argumento full-word, sin filtrar owner/estado. Un tile vacio
no desreferencia su buffer stale. Coinciden3012 snapshots MIPS de
tile/lista/pools/objetos/masters sin mutaciones.
`334F00` compara costes regionales por clasificacion <=0, no por valor;
NaN y los positivos pertenecen al otro grupo. Coinciden248 snapshots,
con conteos full-word y arrays compartidos. El comparador no genera ni
cachea regiones por si solo; la cadena completa se describe a continuacion.
El pool generico de trabajo `1D81C0` configura solo size/count/clear;
`1D81E0` mantiene los chunks enlazados, la reserva original de payload4x
y la capacidad original de la pila de punteros. Extrae en LIFO y solo
borra el elemento devuelto si el low-byte clear es distinto de cero.
`1D8340` conserva retornos duplicados; la frontera nativa diagnostica
punteros ajenos y desbordamiento de pila, sin ampliar su capacidad
arbitrariamente. `1D8160` libera arrays/chunks en el orden original,
preserva los campos del descriptor y lo elimina solo si el low-half
signed de mode es positivo.
`333F40`/`333EC0` forman la FIFO real sobre ese pool: el alta no borra
next por su cuenta y la retirada vacia no lee otros argumentos.
Coinciden2622 snapshots completos de pool/chunks/pila/payload/FIFO
contra los cuerpos MIPS y callees reales, con las trazas completas de
malloc/free y sus tamanos, ajustados solo por punteros nativos.
Solo alloc/free/memcpy/memset son fronteras de plataforma. Incluye
511 nodos activos, reuso, clear0/1/256/257 y slots no inicializados
con el mismo patron en ambos ejecutables. Native/ASan/UBSan/HAL/SH-4
correctos. No sustituye a `334220` ni instala regiones.

El relleno `334B30` usa esa FIFO/pool reales, en orden
izquierda/arriba/derecha/abajo. Solo visita etiquetasFF cuyo coste tenga
la clasificacion recibida y NO marca el origen por su cuenta.
`334520` reinicia los255 flags, conserva los bucles de filas WIDTH y
columnas HEIGHT (no se corrigen por intuicion), reinicia ids al llegar
a255 y solo publica region_count al terminar. La vista nativa presta
mapa, etiquetas, costes y pool; no es el constructor/cache regional.
Label255, referencias ausentes y accesos fuera del backing se diagnostican.
Ante error se conservan las escrituras y se debe descartar la generacion
y destruir el pool, que sigue poseyendo los nodos pendientes.
Coinciden69 snapshots completos de registro/40000 etiquetas/flags/conteo/
terreno y207 estados compuestos de pool/FIFO/heap, incluidas todas las
reservas y sus bytes sin inicializar. Cubren NaN/sNaN, infinitos, signed
zero, islas, wrap255 y lecturas rectangulares: un caso4x9 alcanza en el
MIPS una lectura de terreno fuera del buffer; el nativo devuelve error
con el mismo estado parcial, en vez de intercambiar las dimensiones.

`334710` consulta la matriz con ids low-byte y conteo full-word; acepta
id==count y conserva el producto de32 bits con wrapping. `334A30` busca
el primer vecino comun y escribe solo el puente dirigido correspondiente,
sin borrar nada si no lo hay. `334990` conserva el limite WIDTH en ambos
ejes y escribe la adyacencia del id vecino sin filtrarlo contra count.
La vista presta el conteo real y buffers con sus extensiones; las matrices
pueden compartir backing y aliasar etiquetas/conteo. Las fronteras nativas
diagnostican accesos fuera del almacenamiento proporcionado, no amplian
ni separan las matrices de9216 bytes originales. Coinciden284 consultas,
69 puentes compuestos (con la consulta MIPS real) y272 marcas, sin hooks.
`334770` conserva los borrados exactos de9216 bytes, el orden TL/T/TR/L/C/R/
BL/B/BR y las busquedas de puente dirigidas. La vista de etiquetas toma
ahora prestados los flags: deben apuntar al offset18432 del backing comun,
y el conteo del grafo al region_count real. No se usan dos matrices
independientes. La extension nativa termina antes del primer puntero PS2
original ECE8 (offset18692 desdeA3E4); cruzar esa metadata se diagnostica,
en vez de modificar direcciones PS2 como si fuesen punteros nativos.
Coinciden16 registros/buffers completos contra el MIPS compuesto con sus
callees reales, solo con memset como frontera de plataforma. Incluye un
mapa200x200 de97 regiones donde un puente altera efectivamente el flag96
a traves del backing compartido; el test C reproduce esa escritura bajo
ASan/UBSan. Los69 snapshots de relleno vuelven a coincidir tras cambiar
flags a referencia prestada.

El owner nativo de `334430`-clear/`334220` contiene los255 conteos,
40000 etiquetas,32 costes y el backing comun de matrices/flags. Sus
referencias permanecen inmoviles y solo se presta el mapa. El constructor
ejecuta el pool/FIFO temporal original de256 nodos por chunk y lo libera
al terminar o fallar; no persiste un puntero temporal. Coinciden20 registros
originales completos de60684 bytes y60 snapshots de heap/pool, incluidos
costes bit a bit, filas, reservas/liberaciones y estados sin inicializar.

`3357B0`/`335920`/`335960` usan un banco nativo compartido de16 registros,
equivalente a los970944 bytes originales enF999A0. Las caches prestan
el MISMO banco: el slot fisico de una puede sobrescribir o invalidar
referencias de otra. Un hit compatible conserva los costes antiguos;
la limpieza preserva referencias stale y puede producir un hit real de
conteo0 sobre un registro borrado. El miss17 se diagnostica, sin ampliar
capacidad. Los indices de consulta son full-word; el output del alta
es signed-short y no puede aliasar metadata de cache/banco nativos.
`333FE0`, invocado por la infraestructura estatica `3359F0`, es destructor:
mode0 no inicializa el registro. El banco cero corresponde al BSS, no a
un constructor supuesto. La prueba inicial compara27 estados completos
de dos caches/banco y29 de heap/pool.

`269E50`/`269F30`/`269FF0` prestan las referencias reales de owner/world/map
mediante una vista explicita, sin callbacks de consulta ni mundo sustituto.
Solo f60==-1 genera/busca; los otros indices usan `335920` sin leer master
ni bancos de costes. `269E50` devuelve0 para coordenadas negativas ANTES
de leer el objeto. `269FF0` convierte x y despues y con `123350` y consulta
sin esa puerta. `334FC0` lee el byte crudo, sin filtrar region_count y
permitiendo cruzar filas dentro del backing real. Accesos fuera de fila/
backing nativos se diagnostican con-1; no se convierten en un0 ordinario
ni revierten escrituras previas de cache/f60. Coinciden25 snapshots completos.

`1D0F00` compara master+08 signed16 con un id full-word y solo filtra
state si el flag full-word es distinto de cero; state usa su low-byte.
Exactamente -1 en cualquiera de las coordenadas del objetivo selecciona
el primer match. <=-1 solo suprime el filtro regional; NaN no lo suprime.
El camino general calcula distancias float32 con productos redondeados
separadamente, conserva el primer empate y reproduce comparaciones
unordered, en vez de usar una distancia aproximada o fusion FMA del host.
Las consultas de cada candidato se hacen a traves del MISMO objeto de
referencia, no del candidato. La consulta del objetivo precede incluso
a la lectura del count de un tile vacio. Coinciden1260 snapshots completos
de tile/lista/objetos/masters/cache/banco/heap con los cuerpos MIPS reales;
el total compuesto alcanza1327 estados de banco/cache y1329 de heap/pool.
El modelo de contraste usa redondeo IEEE float32, no emula flags de
excepcion del FPU EE.

`26E230` conserva la tabla original de ocho vecinos U/D/L/R/UL/UR/DL/DR,
la conversion full-word seguida de signed16 y el wrapping de los pasos.
Busca primero el id exacto; solo un miss permite las alternativas
id117/clase39. El propietario se comprueba DESPUES: un primer match
extranjero bloquea un candidato propio posterior. `26E560` comprueba
primero graphic!=NULL, omite refresh/orientacion en clase39 y usa el
vt+2E8 real en las demas. Conserva las cinco orientaciones y la propagacion
para cualquier argumento full-word no cero, sin deduplicar vecinos.
Cada llamada resuelve owner->registry->map y su sidecar nativo prestado,
tambien en la recursion posterior a refresh; no se captura el mundo antiguo.
Coinciden1030 busquedas completas,1031 estados de orientacion/propagacion
y2586 despachos ordenados reales de `26EE70`/`1DCF10`/`26A680`, sin sustituir
sus cuerpos ni `123350`/`1233E0`. Cubren las256 mascaras, bordes y wrap16.
Una prueba C adicional redirige owner/world durante refresh y exige usar
el mapa nuevo al propagar. Native/ASan/UBSan/HAL/SH-4 correctos.
Estos servicios no instalan clase tipo80, mundo ni callers de gameplay;
sin caller activo pueden desaparecer con `--gc-sections`.
El siguiente inicializador `26B360`/`26BA70` depende de la limpieza
de solapamientos `30FF80` (NO es una cola de eventos) y los cambios de
terreno `270A20`/`270BA0`. La limpieza usa `1D09C0` y el destructor vt+08
en modo editor, o vt+7C fuera de el; no son el destructor vt+14 ni una
simple retirada por puntero. El cambio de terreno lee master+4C/+50,
no los tamanos master+20/+24, y llama al actualizador `1CF9B0`.
Estas dependencias ya estan portadas, sin callbacks vacios ni omisiones
para activar una clase de edificio parcial. El inicializador y los metodos
restantes de su clase siguen pendientes; la tabla de edificio4DC2D0 exige
vt+70=26C600, vt+7C=26C360 y vt+324=273320, no los metodos base RGE.

Se han portado completos dos prerrequisitos de `1CF9B0`:
`1D1CC0` cambia el payload del nodo activo (tile -> datos de overlay),
lo retira de head/tail y lo devuelve a la free-list LIFO de su f04.
Conserva las17 listas originales en map+9048/908C/90D0 mediante punteros
nativos y sidecars para tile+10; no interpreta punteros PS2 como host.
`1D00C0` resuelve el alias una sola vez, usa prioridades signed-word y
marca solo bit0 de f0B. El primer vecino de mayor prioridad termina la
busqueda inmediatamente, no al acabar la fila. Si un VECINO tiene overlay,
el original vuelve a llamar a `1D1CC0` con el tile CENTRAL: se conserva
ese argumento, sin corregirlo por intuicion. Coinciden680 estados completos
de listas/mapa/payloads y7054 compuestos de prioridad, incluidos los6561
patrones de vecinos, alias ciclicos, empates, extremos signed, bordes y
mapas rectangulares/200x200. Los cuerpos MIPS se ejecutan sin dobles.
La consulta `1CF350`, prerrequisito de `1CDF30`, coincide en6152 estados
completos de solo lectura: coords truncadas a signed16, acceso fisico que
puede cruzar fila y corte rawterrain>=33 antes de leer metadatos. Un flag
enabled no cero acepta el id crudo; con flag cero solo un alias negativo
lo sustituye por0. NO sigue el alias, ni valida su destino positivo.
Los tests C cubren tambien las listas ausentes/ciclicas con diagnostico,
la parada antes de columnas posteriores y los slots PS2 opacos preservados.
Native/ASan/UBSan/HAL/SH-4 correctos. Las vistas prestan nodos, payloads,
metadatos y mapa reales; no crean pools de overlay ni instalan renderer,
clase de mapa o callers de gameplay.

`ps2_terrain.c` ya porta `1CDF30`, `1CF9B0`, `270A20`, `270BA0` y el
validador completo `1C7860`. Coinciden18300 snapshots ELF/C en ocho procesos
independientes:10877 de1C7860,432 de1CDF30,1605 de1CF9B0 y2693 de cada
wrapper. Se conserva la retirada de poblacion anterior, exclusiones
inclusivas, chunks de densidad, reutilizacion de coordenadas y orden RNG.
Las notificaciones de poblacion despachan creacion/retirada reales y el
vt+3C real; el override de edificios2D6290 NO equivale a1C7860. La rama
owner=NULL es la ausencia de poblacion original y no exige esas tablas.
La actualizacion conserva el clip signed16 (cero no significa early exit),
el alias enabled de un salto, la expansion de un tile, overlays/priority
y dirty rectangle originales. Las escrituras previas sobreviven errores.
270BA0 usa master4C/50, epsilon0.001, exclusion id109 y whitelist terreno27;
270A20 usa1378C0 real, modo de juego, flags del mapa actual y object15A
prestado para la pintura diferida. No se instala ninguna vtable o clase.
Native/ASan/UBSan, HAL y SH-4 integrados pasan.

El constructor de datos `25DBF0`, usado por la asignacion de overlays en
`1D1BFC`, traslada el descriptor real sin inventar pixeles: crea el registro
de20 bytes con blob y cabecera, empaqueta los bytes0/2 de cada word de f14
y resta el low16 de la longitud de cabecera a cada low16 de f18. Conserva
los bits previos de flags salvo1..4, los huecos SIN inicializar, las cuentas
de fila signed y el wrapping word de la asignacion. Filas negativas pueden
tener bucles vacios y una asignacion valida; no se reinterpretan como unsigned.
Coinciden808 estados completos de registro/heap/tablas/descriptor/asignacion,
incluidos los256 flags previos, padding par/impar, el cruce65535 de longitud
de cabecera,65536 filas reales y asignaciones word que envuelven a24/27 bytes.
Solo se sustituye el allocator SDK `116F40`, con el mismo prefillA7 para
contrastar tambien todos los huecos; el cuerpo del constructor es original.
El limite nativo comprueba los bytes realmente escritos antes de asignar.
`ps2_bitmap_owned_release` es SOLO un helper de lifetime para la salida sin
modificar del constructor, no el destructor original `25DE30`: rechaza
frames auxiliares u otros flags de allocator en vez de fingir su limpieza.
No se han instalado clase, factories ni renderer; falta la cadena completa
de gestion/actualizacion de overlays. Native/ASan/UBSan/HAL/SH-4 correctos.

`314DC0`/`314EA0` ordenan y recortan rectangulos inclusivos con outputs
word/signed-short y limites siempre word. Conservan alias, orden de
escritura y ordenacion previa al retorno0 por falta de interseccion.
Coinciden10240 snapshots de backing y guardas, incluidos los256 patrones
de alias. La limpieza/marcado de huellas reutiliza el helper word;
sus512 snapshots MIPS completos vuelven a coincidir tras la extraccion.
Las listas enlazadas de jugador usan ahora tambien `1EC970` (borra
solo count/head) y `1EC9E0` (libera cada nodo desde head, sin liberar
su objeto). Se contrastaron el orden de liberacion, la limpieza vacia
y los campos preservados contra el MIPS original. Los registros TRIBE
que emplean estas listas todavia no estan instalados.
Siguen pendientes los inicializadores de tipo80, clases completas,
jugadores/mundo TRIBE y conexion a la sesion original.

El pool de listas de acciones `366760` construye4200 entradas mediante
el366850 original: solo borra kind, preservando owner/head.
La vista nativa omite vptr PS2, no instala una clase parcial.
`366880` busca el primer tag cero; cualquier otro byte ocupa el slot.
`3668C0`/`366980` escriben kind1/2 ANTES del vt+28 `366930`;
este llama al `138A40`/`27F880` real, owner prestado y headNULL.
`139D40`/`273320` usan ese pool global y `36A840` selecciona
base/TRIBE en el limite pool69/70. Coinciden108 snapshots completos
de los4200 slots: preservacion/reset, primer hueco/reuso/ultimo slot,
agotamiento, tag255 y tipos0/29/69/70/255. Se ejecuta tambien el
constructor vectorial1003B0 real, sin sustituir metodos.
El original139C80 retorna1 incluso con CCNULL por agotamiento; el
adaptador nativo conserva CCNULL y los efectos anteriores pero
diagnostica y retorna-1. No finge una accion creada ni hace rollback.
El vaciado y la limpieza de acciones ya estan portados en `ps2_action.c`:
139580 retira la cabeza antes de liberar su payload1000-slot con366AF0,
llama al verdadero vt+68, libera solo action del nodo con138B50 y recarga
la cabeza/owner antes del vt+24 siguiente si owner.state<3.
138D10 repite ese cuerpo;138AB0 limpia owner/head, sin borrar kind.
139E10 vacia CC y llama al267DD0 real. Se preserva next del nodo liberado.
13B820 recarga sus metodos entre vt+5C/vt+60, libera kind de la lista hija
con3669F0 y ejecuta el138AB0 heredado real de la tabla4DF570+2C.
13BF50/13C010 retiran la referencia buscando el id almacenado en el mundo,
no desreferenciando el antiguo puntero; recargan el campo tras el callback.
Los contadores RGE269030/269060 saturan el incremento en250, pero no
recortan bytes ya mayores; el decremento puede reactivar flag1 con vidaNaN,
porque el original comprueba !(hp<0), no hp>=0.
Coinciden1264 casos MIPS compuestos en ocho shards disjuntos, sin hooks,
con objetivos reales, listas anidadas y todos los bytes/payloads ajenos
preservados. Los metodos prestados de la fixture son los RGE reales;
13BD20 es su genuino vt+24 vacio, no un sustituto de derivados.
Los nodos ajenos y los punteros one-past de los pools se diagnostican:
no se reproduce la busqueda sin limite de138B50 ni la escritura one-past
permitida por los limites inclusivos originales.
Siguen pendientes los constructores/destructores completos de clases,
metodos derivados y ejecucion de acciones; no hay ordenes ni combate instalados.

Los overrides de almacen de edificio vt+384=26C1F0 y vt+388=26C2D0 tambien
estan portados. Cada iteracion recarga master/owner, acepta modos>=4 e ids
no negativos y usa el vt+7C real con modo word0. La retirada ademas resta
el recurso transportado si su id es4 y luego llama al verdadero vt+90,
268F40 (compartido por las tablas RGE y edificio), con id-1/cantidad0.
Coinciden768 casos MIPS adicionales sin hooks, con204160 real, incluidos
modo255, ids omitidos y float32/NaN. Las pruebas nativas cubren el error
del setter despues de contabilizar recursos, conservando los efectos previos.
No se instala una clase de edificio parcial.

El cuerpo de retirada de edificio26C360 conserva el orden original:
solo con state==2 llama al vt+384 actual; despues139E10, retirada
1ECD00 del footprint del propietario recargado y borrado del flag8000.
Coinciden360 composiciones MIPS en cuatro shards disjuntos, sin hooks,
con listas de acciones vivas, almacen real204160, footprint ausente,
primero/intermedio/ultimo y duplicado. La prueba presta expresamente
el setter RGE268200 en ambos lados del contraste: no acredita26C600
ni instala esa frontera prestada como clase80. Los tests nativos
comprueban el error de cola posterior a descontar recursos y que
state!=2 no necesita el vt+384.

La consulta densa1EC350 necesaria para26C600 compara el id signed16
del master con la peticion word completa, filtra state por low8 y solo
usa como sentinel una coordenada exactamente-1. Retiene el primero en
empates; una comparacion unordered/NaN reemplaza al anterior.
Usa269E50/123350 y los registros regionales reales, sin confundir la
lista signed16 del jugador con el limite250 de una celda del mapa.
Coinciden1470 casos disjuntos y1702 snapshots completos en cuatro
procesos, incluidas listas300 y el llenado/reciclaje del cache compartido.
Solo se sustituyen las fronteras de memoria del SDK
(alloc/free/memcpy/memset); no hay hooks de consultas ni de regiones.
No se construye el jugador ni se conecta esta consulta a una partida.

Los eventos27B6B0/27B700/27B950 usan vistas de los36 registros reales
del propietario en `ps2_event.c`. Coinciden13501 snapshots sin hooks:
592 de allocator,6429 de insercion y6480 de poda, en cuatro shards disjuntos.
El allocator usa timestamp+08==0, no gate+04. Solo kind11 llama27B950:
el salto para kind12 en27B7C4 apunta a27B7EC y omite la poda.
Se conservan la conversion unsigned original, la seleccion entre los tres
primeros kind11, comparaciones estrictas/NaN y la reutilizacion con reloj0.
Las listas invalidas/ciclicas se diagnostican, no se reparan silenciosamente.
No se ha construido el propietario ni conectado esos eventos a una partida.

El modulo `ps2_technology.c` conserva el control2D3430/2D34A0,
costes/prerrequisitos2D3880/2D42A0 y la cadena real
2D2E40 -> 1AED60 -> 1AEAE0. No hay callback general apply_effect.
El primer pase ejecuta el opcode102 (deshabilitar investigacion)
antes de cualquier opcode del pase base. Se conservan las ramas
originales de opcode desconocido, sin convertirlas en errores nuevos.
Los cuerpos2D4990/2D4A30/2E05F0,204290/1C8490 y204090/2E2950
implementan deshabilitado/restauracion, disponibilidad y recursos.
Se han portado los doce metodos master1C6D60/6E40/6F60,
1C2F10/2F50/2F90,1C58B0/58F0/5930 y1C27C0/2810/2870,
incluidas sus herencias reales, atributos low8 y aritmetica float/short.
2786F0/278870/278900/278EE0/278FA0 conservan la contabilidad
de unidades adjuntas, ataques y los filtros originales de clase/proyectil.
Son campos prestados vivos, no clones de master ni clases parciales.
Los opcodes0/4/5 ejecutan ahora los selectores/wrappers reales
204EA0/205160/205420 y2E3DE0/2E3F00/2E4020, sin callbacks de atributos.
Se anaden los metodos de objetos267750/2678A0/2679A0,
273810/273840/273870 y26E1E0, y doce metodos master:
1C3B70/3CB0/3F00,1C4EF0/4F60/4FD0,
2D76C0/7860/7A20 y2D5A60/5AB0/5B10.
Coinciden34073 casos MIPS disjuntos en cuatro shards, sin hooks.
Faltan el opcode3,2E4140/2056E0 y la clonacion derivada; la base completa
1C6C20 ya esta portada. Solo queda
la frontera explicita upgrade. Las dependencias ausentes fallan en su
punto original, incluso despues de status=3; no se deshacen efectos
previos ni se simula exito.
El atributo1 con tile y state2 atraviesa los servicios reales de vision.
La revelacion rectangular no vacia desde efectos tiene prueba nativa;
no se acredita aqui la integracion MIPS de retirada/circulos activos.
La poblacion408 se contrasto sin otros jugadores activos; las ramas
de notificacion de cheats101..103 y LOS compartida de setter50/183
tienen pruebas nativas, no una acreditacion diferencial completa.
Los targets test-technology/test-technology-sanitize comparten objetos
con las regresiones integradas; el modulo tambien se compila para SH4/HAL.
No se construye el propietario ni se ejecutan tecnologias de una partida.

El contador por clase `272A90`, prerrequisito del tipo70, suma float32
directamente en owner.resources37/40 segun la lista original de clases.
No llama a vt+7C ni a204160; clases no incluidas no leen al propietario.
Coinciden9324 snapshots completos de objeto/master/jugador/200recursos:
todos los bytes de clase y extremos signed-short, importes negativos,
ceros signed, perdida de precision y NaN/Inf, con vt+7C ausente.

`ps2_behavior` porta el estado comun `1460C0`/`146140`/`146320` sin
instalar una vptr PS2 ni inventar clases. Los campos no interpretados
se preservan. `1460C0` reinicia solo el subestado de rutas y la vista
del buffer inline; no es un memset del objeto ni libera payload previo.
`146140` conserva el tag2B, estrecha count a byte para sus tres
capacidades y reserva los buffers de24/20 bytes. El primero queda
sin inicializar; el segundo se borra y recibe id=-1 por entrada.
Inicializa owner/posicion y realiza tres draws del RNG original.
`146320` libera ambos buffers propios, llama al1FC810 real para el
nodo164 y devuelve173 puntos contiguos mediante145D50;174 no es heap.
Reinicia solo los campos originales y tolera una segunda limpieza.
El pool800 de puntos conserva payload al liberar un bit;145DE0 si
borra payload/bitmap completos. Coinciden328 snapshots completos de
estado, registros inicializados, pools de puntos/rutas y heap vivo.
El corpus usa1FDE40 y el runtime1004E0/1002A0 reales para las cabeceras
de arrays PS2; el buffer nativo no necesita esa cookie.

Los temporizadores `14BE20`/`14BE80` coinciden en108 snapshots de
estado/RNG: multiplicacion unsigned con wrap32, desplazamiento logico
y modulo, no aritmetica float.14BE80 sube period a1000 antes del draw.
14BE20 dibuja primero y luego el original falla con BREAK si
period>>1 es cero; el adaptador diagnostica despues del draw sin
sobrescribir140. Los casos de divisor cero se prueban nativamente.
Los errores nativos conservan los efectos anteriores, sin rollback.

El pool `2C2C20`/`2C2C80`/`2C2D20`/`2C2DC0` conserva1260 slots,
cursor signed, cabeza libre y contador32 con wrap. Son referencias
prestadas a estados comunes, no once clases construidas por slot.
2C2C20 borra tags/counters y el pool de puntos, preservando links y
payload vivo; no debe usarse como destructor.2C2C80 reinicia counters
antes de limpiar solo los tags no cero, y borra todos los links.
2C2D20 usa primero la cabeza libre, luego el cursor; tag0 es valido.
2C2DC0 llama al vt+0C original146320 y devuelve el slot a la cabeza;
no agrega deduplicacion a la liberacion repetida del original.
Coinciden122 snapshots de los1260 estados, prefijos originales,
links/counters y pools. El fixture MIPS se construye realmente con
2C2E20 y usa su vtable autentica, sin doblar metodos de limpieza.

Se portan tambien los once inicializadores
`2CA9B0`/`2C4610`/`2C7FC0`/`2C3800`/`2C3FD0`/`2C6040`/
`2C9DF0`/`2C8610`/`2C9810`/`2C72E0`/`2C7B60` y su dispatcher
`2C3040`. Se comparten listas de datos verificadas y el inicializador
comun, conservando el orden, duplicados y consumo RNG originales.
Kind3 guarda x/y/z como bits, cambia144 a4000, vuelve a sortear y
ajusta2E para clase59. Kind4 reinicia su word local y vuelve a sortear
con6000. Kind5 cambia144 a500 SIN volver a sortear140.
Kind6/7 conservan las ramas del202B10 real (word player+00),
clases51/54/47, ids279/542/527/528 y base546; kind7 usa tambien
el byte master160 y agrega la entrada39 solo para player+00==1.
Kind9 selecciona su lista alternativa para clase2. Tags>=11 son un
no-op sin consultar owner ni consumir RNG. Coinciden1842 snapshots
completos de estado, prefijo original, payload local, registros,
RNG e inputs externos, ejecutando entradas directas y dispatcher MIPS.
El byte160 y el word signed158 se obtienen en sus posiciones reales del
lector2D7050 y se propagan a las vistas nativas; no se deducen de clase
ni de f15C. Ambos se contrastan con los8183 masters del archivo.
Tambien se conservan el float148 y los tres costes12C/12E/130,
incluido el modo de un byte. El lector original sobrescribe el segundo
coste con id2/importe100/modo1 en los mismos veinte ids cuyo tiempo
pasa a164; se aplica despues de copiar los datos raw, sin modificar
la vista Genie/sandbox. Los8183 masters coinciden con esos efectos.

La fabrica `276D50` libera C8 con2C2DC0 antes de seleccionar, asigna
con2C2D20 y ejecuta el vt+08 pooled real2C3040 con count2.
Clases51/54 e ids35/422/548/550/588/36/279/280/542 tienen prioridad
kind6. Las clases58/34/33/32/31/30/29/16/15/14/11/8/7/5/1 no reciben
comportamiento. Para49/52/39/27/3, kind8 si clase52 o master158>=0;
si no, kind0. Resto:20->10,19/2->9,21->2,10->4,59/9->3,
53/43/18->5,4->1 y default->7. Los locales kind3(+20..28) y kind4(+34)
son independientes y sobreviven al reciclaje/cambio de subtipo.
Coinciden3270 snapshots completos de objeto,1260 slots/estados, payloads,
registros, pools de puntos/rutas, heap y RNG, con liberacion/asignacion
y ambos metodos virtuales originales, sin doblar esas llamadas.
Se prueban C8 fresco/reemplazado, prioridades, limites signed, ausencia
genuina, agotamiento y reutilizacion aun con cursor1260.
El adaptador diagnostica agotamiento como-1 con C8NULL, en vez de
simular exito; si falla un inicializador conserva el slot parcial en C8.
Native/ASan/UBSan/HAL/SH-4 correctos. Siguen ausentes los constructores
de interfaces completas, metodos de ejecucion, inicializadores80 y
conexion al mundo. No se instala una clase parcial. El enlazado SH-4
usa `--gc-sections` y elimina servicios sin llamadas activas; estas
pruebas no acreditan su ejecucion en el CDI ni jugabilidad.

El buffer vectorial original `1DEDB0` conserva count y copia sus elementos
al crecer, inicializando el resto con ceros positivos. Solicitudes<=0 o
capacidad suficiente retornan0 sin tocarlo; no se usa realloc.
`1DED60` libera y borra puntero/count/capacity; `369AA0` omite pool<30.
Coinciden240 snapshots completos, incluido payload signed-zero/Inf/NaN,
crecimiento, no-op y contabilidad de asignaciones. Los arrays nativos
usan malloc/free sin la cookie de16 bytes del runtime C++ PS2.

`ps2_path` porta los tres pools originales, no un algoritmo de rutas:
768 pares de vectores,960 cadenas y960 nodos, con bitmaps separados.
`1FCB60` limpia solo bitmaps/contador e inicializa ids de cadena; no
destruye payloads vivos ni limpia todos los campos. Las fabricas
`1FC3B0`/`1FC4F0`/`1FC6C0` comparten el `1FC8C0` completo con count1,
primer bit libre; el nodo recibe los masks originales6 de492920/24/28.
El helper conserva la busqueda de spans contiguos y los retornos
distintos-1/-2; count<=1, incluidos cero y negativos, asigna un bit.
Coinciden3424 bitmaps completos/guards/retornos, con los256 masks de
un byte, fragmentacion, cruces, ultimo bit y spans insuficientes.
`145D00` reutiliza ese helper sobre100 bytes y devuelve puntos
contiguos prestados, sin borrar payload:135 snapshots completos
del pool800, incluyendo counts799/800/801 y negativos/cero.
`1FC460` solo borra el bit del par. `1FC610`/`1FC810` borran el bit
ANTES del destructor, conservando el no-op de entradas ya libres.
`1FCD90` retira la referencia y libera la cadena hija recursivamente;
`1FD370` respeta world+31 y decrementa el byte signed con wrap.
Si el contador resultante sigue positivo conserva tambien la referencia
en la cadena; solo el caso<=0 llama a `333660` y la borra.
`333500`/`333660` insertan/retiran en la lista real con sentinel prestado,
actualizan count/id con wrap32 y usan `1FC6C0`/`1FC810`, respectivamente.
`1FDFC0` libera el array vectorial y la asignacion+1C reales, limpiando
solo los campos originales. Coinciden114 snapshots completos de todos
los pools/bitmaps/lista del mundo y asignaciones vivas: huecos7/8/127,
ultimo slot, agotamiento, cadenas recursivas, referencias0/1/2/3/127/
128/129/255, gates y wrap de ids/contadores. Se ejecuta el runtime
original1004E0/1002A0 para los arrays; solo se sustituyen alloc/free
de plataforma. Native/ASan/UBSan/HAL/SH-4 correctos. No instala mundo
ni clases, y no acredita busqueda de rutas.

`1FDE40` reserva arrays propios de vectores stride12, copia f20
elementos leido como signed-byte e inicializa el resto con ceros
positivos. Count<=0/capacidad signed-byte suficiente son no-ops;
f20 negativo copia cero entradas. La capacidad resultante se trunca
a byte: no se limita artificialmente a127 y una capacidad>=128 puede
provocar otra asignacion al solicitar menos. f20 siempre se preserva.
Coinciden747 snapshots completos de pools/bitmaps/arrays/heap contra
el1FDE40 y el runtime1004E0/1002A0 reales, con128/255/256/257,
no-op, liberacion final y bits float32, incluido NaN senalizador.
Los errores nativos de tamano desbordado o copia fuera del destino
se diagnostican sin modificar el buffer previo. El estado comun usa
esta asignacion real en sus pruebas de limpieza compuestas.

Otros dos prerrequisitos de ese inicializador estan portados:
`func_264220` pone tipo transportado -1/cantidad 0 y conserva el ultimo
almacenamiento modo 0 cuyo id no sea -1 (otros ids negativos no se filtran).
`func_264290` recorre los tres almacenamientos, aplica modos 1/2 con id
no negativo y cantidad float por propietario vt+0x7C, con argumento modo 0.
Cada iteracion recarga master/propietario, como el ELF; no exige propietario
si ningun almacenamiento debe aplicarse.

El destructor base `func_2637C0` llama a `func_2643C0` solamente cuando
el estado del objeto es menor que 3. Este ultimo cuerpo ya esta portado:
relee master y propietario en cada una de las tres iteraciones, devuelve
solo los almacenamientos de modo 2 con id no negativo y pasa la cantidad
negada y modo 0 a vt+0x7C. Sus 2500 estados de recursos, contabilidad e
inputs coinciden con el MIPS usando el metodo RGE original, sin callbacks
simulados. El destructor base ya lo compone con los demas servicios,
pero ningun flujo de partida ejecuta esta cadena todavia.
La tabla de metodos base en `AGE2.ELF` (`0x4DBFF0`) confirma
vt+0x08=`0x2639D0` (wrapper que puede liberar memoria) y
vt+0x14=`0x2637C0` (cuerpo base). `func_1D09C0` invoca vt+0x08;
el metodo vt+0x14 y el reciclado nativo no lo sustituyen.
El predicado completo `func_268500`, usado por `func_2685C0`
durante la desconexion de hijos, se ha contrastado para sus cuatro
estados de punteros: si existe `+0x1C` retorna 0 incluso con `+0x20`
no nulo; en caso contrario retorna si hay cabeza en `+0x20`.
La vtable base selecciona vt+0xE8=`0x268940`, que a su vez llama
vt+0xF0 sobre el enlace `+0x1C`. Ya estan portados los cuerpos completos
`268980` (anexar/copiar x-y sin tocar z), `2689C0` (desenlazar),
`268940` (despacho al padre) y `2685C0` (vaciar recargando la cabeza).
Coinciden 198/594/561/198 snapshots completos, incluidos bits de
NaN senalizador y cero negativo, con vt+E8/F0 originales sin sustituciones.
Solo las pruebas instalan esos dos metodos reales; no se publica una clase
parcial en el juego.
Las consultas completas `268530`/`268590` anaden1650 snapshots MIPS/C
sin hooks, conservando todos los bytes de objetos/cadenas y guardas.
La primera cuenta solo si `268500` lo permite; la segunda recorre `f20`
incluso con padre y compara el indice completo, no un signed16.
Se conserva el contrato original de cadenas aciclicas; no instala clases.

Otros prerrequisitos completos de la destruccion:

- `1EE720` retira la cadena `object+54` con `1EE780`/`1F24A0` reales.
  Captura `next` antes de que el retorno LIFO lo sobreescriba y limpia
  la cabeza solo al terminar; no toca `object+50`. Sus 36 snapshots
  comparan todas las celdas, el backing, los 20000 registros y el pool,
  con cadenas inversas, registros ajenos conservados y wrap del contador.
- `205F70`/`206010` retiran seleccion: escaneo por numero de entradas
  no nulas, indice truncado a signed16, byte `+36` entero a cero,
  desplazamiento, invalidacion del cache global y busqueda inversa
  del primario desde el indice original. Coinciden 850/6800 snapshots
  completos sin simular llamadas; los huecos no se compactan previamente.
- `316010`/`317410` eliminan referencias pendientes de cualquiera de
  los dos campos de objeto. Guardan el siguiente nodo antes de liberarlo,
  preservan payloads ajenos y envuelven el contador signed32. Coinciden
  612/558 snapshots con orden exacto de liberacion; solo el free SDK
  se sustituye por el de host. No ejecutan ordenes ni crean la lista.
- `328230`/`328300` agregan/retiran ids por categoria en buffers prestados.
  Conservan duplicados, argumentos word, coordenadas floor/low-byte,
  swap-last de ambos words opacos y el registro final obsoleto. Coinciden
  192/1176 snapshots, sin hooks y con `123350` original en el productor.
  Otros dos estados con contador/registro compartidos verifican la
  recarga posterior a las escrituras y el wrap signed32; una regresion
  nativa detecta el uso incorrecto del contador capturado.
  El indice no es una clase de jugador ni un renderer de visibilidad.

Los 11 cuerpos nuevos suman 11777 snapshots diferenciales. Siguen sin
callers activos en el ELF Dreamcast y no agregan jugabilidad.

Los diez cuerpos de sprites requeridos por los ghosts estan portados:
`1820F0`, `182550`, `1835F0`, `183F00`, `183600`, `183F10`, `182D20`,
`182E00`, `268470` y `2684B0`. Coinciden 1152 snapshots completos de los
10000 nodos, 4000 sprites estaticos, 6000 animados, listas, tiles, RNG y
liberaciones. La copia usa las fabricas originales y fusiona duplicados;
el getter toma la primera coincidencia y el setter actualiza todas.
Los frames se truncan a byte, sin limitarse al numero de fotogramas.
`182550` restaura la cadena fuente incluso si falla y devuelve la copia
parcial para su limpieza; el output no puede aliasar `self->head`.
`1820F0` interpreta el modo como signed16 y solo libera la lista si es
positivo. No borra el propietario ni libera la lista si falla la limpieza.

El teardown vt+74 `267EB0`, el registro `268070`, el setter `268200`
y los cuerpos `267DD0`/`267E60` ya estan implementados sin saltarse la
fabrica del master243. Usan `1C48C0`, `1A9F40`, `1AA370` y `1AA8A0`
reales, con pools tipo25, inicializacion heredada, listas RGE, sprites,
seleccion, indice y huellas portados. El mundo presta sus vistas reales
de inicializacion y ocupacion; el jugador presta seleccion, indice y
color. Los campos ghost son sidecars nativos, no punteros PS2 truncados.
Los metodos de estado ahora devuelven status nativo y sus callers
propagan errores; no se instala una vtable parcial.

La fabrica distingue una lista/pool lleno (status1, output NULL) de un
error nativo (status-1). Si el inicializador ya se ejecuto, conserva el
objeto parcialmente inicializado en el pool; no lo recicla sin destructor.
El constructor conserva la rama alternativa del grafico de edificios,
el frame, color, id/propietario truncado y mascaras cruzadas de ghosts.
La supresion temporal de sonido gp-73B4 se representa mediante una copia
local deshabilitada de las vistas prestadas durante la reconstruccion:
su unico lector original es `25F6E0`, y no se modifica el banco ni se
instala un backend ficticio. Una prueba compuesta usa el recurso sonoro,
la espacializacion y el selector reales y comprueba la ausencia de
playback al reconstruir y su disponibilidad posterior.
Los bytes master03/90/91 estan contrastados en los8183 registros de
14 civilizaciones;76/78 se leen de sus posiciones serializadas84/90.
Coinciden764 llamadas MIPS de los nueve cuerpos sobre466 fixtures
distintos, repartidos en ocho procesos con union exacta y sin solapamientos:
1A9F40=14,1AA370=2,1AA8A0=216,1C48C0=8,267EB0=108,268070=108,
268200=252,267DD0=28 y267E60=28. Las llamadas adicionales comprueban
idempotencia o componen registro/retirada. Se ejecutan los callees
originales; solo se adaptan alloc/free/memset SDK de plataforma.
76/78 coinciden con los8183 masters de14 civilizaciones y sus bytes
serializados84/90. La clase5 aplica76=1/78=20, como1C6618..1C6624;
31/33 no aplican ese override. Native/ASan/UBSan/HAL/SH-4 pasan.
Estos servicios aun no tienen callers de partida.

La cadena de grupos en `ps2_group.c` incluye `333B30`, `1C0440`,
`1B5EE0`, `1B6A10`, `1B0AE0`, `1B64E0`, `1B5E50`, `1B6830` y
`1B8910`. Coinciden4824 casos MIPS en ocho procesos independientes:
sentinels, duplicados, clasificacion real, desplazamientos de registros40,
recuento por master y workspace original compartido. El51er master
distinto se agrega al scratch antes de cortar y solo se copian50 slots.
El adaptador vt+23C relee la vtable del objeto y propaga fallos.
`1520A0` es el no-op REAL de la tabla base, no un fallback de derivados.

`2637C0` y `2639D0` ya estan implementados y probados de forma compuesta
con los cuerpos reales de registro RGE, sprites, seleccion, grupos y
ocupacion. `2082A0` decrementa el contador signed16 sin clamp, con wrap.
Se retira el propietario antes de consultar el mundo global para retirar
la ocupacion/grupo; una regresion detecta cambiar ese orden. El wrapper
instala la vtable base suministrada y solo libera `self` malloc-compatible
si signed16(mode)>0. No libera un slot de pool ni sustituye un wrapper
derivado. Los fallos no revierten efectos previos ni liberan `self`.
El contraste compuesto de `1D09C0` pasa2882 casos en ocho shards disjuntos,
incluidas1131 ejecuciones reales de2639D0/2637C0/267EB0. Se comparan
objetos antes de su free SDK real, listas RGE, pools/retornos LIFO, sprites,
grupos y seleccion. El original2638F8 salta sobre la puesta aNULL de
`self->tile` cuando tile.f0F!=0; se corrigio esa diferencia detectada por
384 casos, que ahora pasan. El borrado indexado captura count/bucket/buffer
antes de vt+08; no vuelve a retirar la casilla desde el destructor,
resetea f0F y aplica swap-last, shrink y retorno al pool en orden original.
NULL payload es valido; los indices negativos con ocupacion son errores
nativos diagnosticados, no accesos anteriores al buffer como el original.

`30FF80` tambien esta implementado de extremo a extremo con esos callees.
Coinciden894 casos MIPS en ocho shards disjuntos: lookup player/master
signed16, ausencia de master, tamanos cero/NaN, cuadrado de busqueda de4
casillas (no el tamano del master), filtros f40/clases39/52/27/15, vida<=1
(NaN no cumple), diferencias float32 y comparaciones estrictas de ambos
ejes. El modo de aplicacion es word:263 no es7; fuerza65536 no es cero.
Se relee el binding de modo en cada candidato. El borrado forzado revisita
el slot intercambiado; la otra rama invoca vt+7C real y recarga el count.
Las vistas nativas exigen que el mapa espacial prestado conserve identidad.
Errores de payload, metodos o bindings no se ocultan ni revierten efectos.

Otros48 casos MIPS prueban2639D0 directamente con f0F=0/1/A7, modos1/65537,
estados2/7 y servicios reales de seleccion, sprites y grupos. Dieciseis
ejecutan la retirada espacial1D0B40 completa con f0F=0. Native/ASan/UBSan,
HAL y SH-4 pasan, incluida la regresion de dos objetos heap intercambiados.
Las vtables derivadas, clases TRIBE y mundo/bucle de partida siguen pendientes.

La entrada RGE de recursos `func_204160` esta portada sin llamadas simuladas:
comprueba el id, suma float32 y, si el campo `+0x00` es no nulo para ids 0..3,
actualiza los campos `+0x4C`/`+0x5C` y limita `+0x4C` segun el recurso actual.
Se preservan el orden y las comparaciones de las instrucciones, no un
`clamp` generico. Coinciden bit a bit 4096 casos float32 finitos, incluidos
cantidades negativas, indices omitidos, coeficientes y redondeo.
La pareja de objeto coincide con 1500 estados MIPS adicionales usando
el metodo RGE real. Los nodos, recursos y metodos de propietario siguen
siendo interfaces nativas, no layouts PS2 reinterpretados.

El override TRIBE vt+0x7C `func_2E2A00` y `func_3330A0` estan portados en
`ps2_tribe.c`: agregan estadisticas166..169, tratan49/50/183, recomputan
diplomacia/mascaras y notifican a la aplicacion por vt+0x44. Coinciden1544
casos MIPS en ocho shards disjuntos, con204160/3330A0 reales; las unicas
fronteras son metodos de aplicacion/panel, con trazas ordenadas completas.
Se conserva el modo word antes del test low-byte, los cruces de100
(incluidos NaN), el recalculo ANTERIOR al cambio de recurso50/183 y la
recarga de la aplicacion tras refrescar el primer panel.
El adaptador `ps2_tribe_add_resource` usa una vista prestada explicita y
diagnostica su ausencia; no se asigna RGE como si fuera TRIBE ni se publica
una vtable parcial. El constructor de clase sigue pendiente.

El registro AI en ese mismo modulo incluye ahora los overrides completos
2E14C0/2E15D0 y sus verdaderos metodos AI vt+48=2A5EA0 y vt+4C=2A5F10.
Se ejecutan las cadenas BuildAI/ConAI, TacticalAI2B0D70/2B14C0,
InfAI29A690/29A960, busquedas de MainAI, recursos y grupos, ademas de
283F70/284310/285480/297AE0/29DA50/144AC0/144B70.
Coinciden13324 casos MIPS compuestos sobre76 cuerpos originales, en ocho
shards disjuntos; los unicos hooks son asignacion/liberacion SDK.
Las listas, sentinels, backpointers y arrays son vistas prestadas explicitas;
no se construye una AI ficticia. La retirada144B70 conserva su
barrido/desplazamiento por limit, no count. TacticalAI.f980 debe apuntar
al mismo campo strategic_numbers[74]; las vistas no pueden guardar copias
inconexas. Los metodos virtuales de objetos se enlazan a su implementacion
real, incluidos1392B0/144D00 (orden) y13B360/26A9E0 (posicion).
La vista ps2_tribe_player_registration_view_t sigue pendiente de enlazar al
jugador real construido por el mundo: no se instala una clase/vtable parcial
ni hay un wrapper que anuncie registro TRIBE omitiendo AI.

El puente de metadatos `ps2_object_master_table_load` conecta ahora
`genie_parse_civ_units` con entradas `ps2_object_master_t` y su tabla de
punteros nativos. Se verifico la ruta real de lectura:
`func_32F1F0` -> `func_2DBAB0`/`func_1EB2B0` ->
`func_1EB430` -> `func_2DBB50`/`func_1EB540` -> master vt+0x0C.
La tabla de tipo 20 en `0x4D8F90` selecciona `func_1C2B50`, la de tipo 25
en `0x4D9080` selecciona `func_1C4690` y ambas comparten la fabrica
`func_1C2DC0`; la de tipo 80 en `0x4DDB20` selecciona `func_2D52A0`.
No se dedujeron los campos nuevos de los nombres de los saltos del parser:
se ejecutaron los lectores originales sobre los bytes de las 14 entradas.

Se conservan id `+0x08`, alias `+0x0A`, clase `+0x0E`, vida `+0x3E`,
`f77`, los tres almacenamientos `+0x5A/+0x60/+0x70`, tiempo/local
`+0x13E/+0x140` y los campos de edificio `+0x172/+0x178/+0x1A0`.
Del lector de edificios `2D54D0` se retienen tambien la referencia
serializada de grafico16C, el signed-short170, 1A2/1B0 y los cuatro
ids178 con sus cuatro pares float32 en180/190. El puente copia los
arrays float como bits, sin calcular posiciones ni cargar el grafico.
El consumidor de alternativas sigue usando solo178[0], aunque los
otros tres ids esten presentes. Todos estos campos coinciden en la
comparacion de8183 masters; no implementan26B360/26BA70 ni sus hijos.
Tambien se retienen los shorts174/176, byte1B1 y el id sonoro que
2D54D0 resuelve a168. El segundo short entre174 y176 sigue siendo
el temporal descartado por el original; no se dedujo168 de esa zona.
El id sonoro168 procede del segundo short posterior a1A2, leido
en sp+7A y resuelto por la tabla de sonidos. Se conserva como id,
no como un puntero cargado. Los cuatro campos nuevos coinciden
contra los lectores completos de los8183 masters en14 civilizaciones,
con2646 recursos float32 y EOF exacto en cada entrada.
El lector base `1C5E50` conserva ahora el byte40 y los floats4C/50
(offsets serializados46/62/66), sin consumir bytes adicionales.
4C/50 se usan en el rectangulo de pintado de270BA0, no son los tamanos
de solapamiento20/24. El contraste detecto que el final de `1C5E50`
fuerza byte40=0 para clases5/31/33, junto al override de altura0.01:
el puente nativo reproduce ambos; el registro Genie sigue siendo crudo.
Los nuevos campos coinciden en los8183 masters. El test C comprueba
el byte0xA5, los bits sNaN0x7F800001/signed-zero0x80000000 y el override
de clase33. Native/ASan/UBSan/HAL/SH-4 y las regresiones compuestas de
regiones/vecinos son correctos tras ampliar el ABI nativo del master.
El tiempo incluye la sobrescritura a 164 de `func_2D7050`
(`0x2D728C..0x2D73A4`); el registro Genie serializado no se modifica.
Las 8183 definiciones coinciden con MIPS, incluidos esos ajustes y los
float32 de almacenamiento, y cada entrada termina exactamente en EOF.
En esa comprobacion se sustituyen solo lectura y asignacion de memoria;
los graficos/sonidos tienen referencias de identidad para contrastar
los ids serializados, sin cargar esos recursos. App+0x404 es nulo
(sin enlace a tareas). No se verifica con ello la inicializacion visual,
de IA ni todos los campos de las clases master.

Se retienen ademas `master+58` (selector de efectos por terreno) y, para
tipos30+, `B4/B6/B8` (id de master de rastro, modo y separacion).
Sus lecturas son las de `1C5E50`/`1C5340`, sin cambiar bytes consumidos;
los enteros y bits float32 tambien coinciden en las8183 definiciones.
Esto no resuelve los recursos graficos ni emite rastros todavia.

La representacion base ya conserva todos los campos de0xA4, incluidos
padding original y registros de dano completos, sin una imagen espejo.
1C6C20 conserva la identidad destino, los bits float32, las mutaciones
del origen y el alias de+7C/+80. Coinciden2880 copias y8183 bases cargadas
con sus cuerpos MIPS completos:11063 casos en cuatro shards disjuntos,
sin hooks de motor; la unica frontera SDK sustituida es calloc1143F8.
Las referencias de graficos/sonidos enlazadas son objetos tipados reales,
no ids reinterpretados; los bancos ausentes las dejan explicitamente NULL.
Las tablas de metodos completas siguen sin enlazar y no se instala una
clase parcial. Las copias20/25/30 estan tambien completas:1C2ED0,
1C49E0 y1C5850, con tamanos originales0xA8/0xA8/0xC8. Preservan los
campos excluidos por cada cuerpo original, referencias cargadas reales
o NULL y el dano compartido de la base. Se comparan origen/destino y
todas las paginas mapeadas no-stack, incluidos alias, NaN y guardas:
28850 casos disjuntos en cuatro shards, sin hooks de motor; solo
calloc1143F8 sustituido en la frontera SDK. Se repiten11063 casos de
base y34073 de tecnologias con el ABI actual. Native/ASan/UBSan y
compilacion SH4 correctos.

La familia40 esta completa como DATOS hasta0xE4:1C2740 y1C22B0,
incluidos los punteros prestados C8/DC/E0, padding y campos no copiados.
El recurso171 contiene750 slots,720 listas y942 comandos kind1 completos.
Se portan su inicializacion, lectura de57 bytes y76 bytes de datos en
memoria, referencias reales, recarga y ownership; no su ejecucion.
2CC1A0 pone count0 aun sin array: el salto2CC1B8 va a2CC224, no al epilogo.
Se corrigio el cuerpo y una regresion lo comprueba con counts negativos.

Coinciden28360 casos nuevos en cuatro shards disjuntos, sin hooks de motor
(solo SDK malloc/calloc/free). Se verifican6040 prefijos40 completos por
modo de referencias, sintetizados de las definiciones50+ originales:
no existen registros40 independientes en el archivo. Las73986 regresiones
de tecnologias/base/20/25/30 se repiten con el ABI actual, incluido Player.
Native/ASan/UBSan/SH4 y la integracion campaign/HAL/all/disc pasan.
Los spans32F9D4..32FA98 y32EFB8..32F040 verifican los bucles originales de
creacion/liberacion del banco; no se anuncian como constructor/destructor
del mundo completo. Las tablas de clase de listas siguen NULL en nativo;
la identidad4DE740 del ELF se verifica aparte, sin instalar una clase parcial.
Las copias50+, upgrade/opcode3, constructores y clases completas siguen pendientes.

La sesion nativa posee ahora el banco171 y enlaza las listas por master.id.
Los graficos de comandos/masters apuntan al banco grafico cargado, no a ids
reinterpretados; sonidos sin banco permanecen NULL. La vida de los owners
es civilizaciones, comandos y despues graficos. La carga valida fallos de
recurso y los tests Native/ASan/UBSan conservan un comando y sus referencias
tras cerrar el transporte y abrir otras sesiones. Esta adaptacion de vida
de recursos NO es una inicializacion del mundo ni ejecucion de ordenes.

La tabla conserva sus propios registros y punteros: requiere zero-init
antes de la primera carga y no debe moverse tras cargarla. Posee por
separado todos los registros de dano (5928 en las14 civilizaciones),
independientemente del flag41 o los alias de cada master. Los clones
no pueden sobrevivir al release ni a una recarga correcta de esta tabla.
La vista Genie de esos registros presta bytes del archivo, por lo que
el consumidor HAL conserva su blob mientras mantiene las unidades.
Un error diagnosticado deja intacta la tabla anterior; las
lecturas truncadas o con bytes sobrantes se rechazan. Los slots ausentes
son NULL; solo se instalan las fabricas verificadas de tipos 20/25 y 80.
Los demas tipos siguen sin fabrica y no se proporcionan inicializadores
vacios. Este puente aun no construye civilizaciones/jugadores completos
ni se ha conectado al mundo de partida.

`genie_parse_civ_info` comparte ahora la lectura de cabecera con el parser
de unidades y conserva nombre, recursos, arbol, bonificacion de equipo,
iconos y mascara de presencia. La carga `ps2_object_civ_load` posee esos
recursos y la tabla master en memoria nativa estable. Las 14 cabeceras y
sus 2646 valores de recurso coinciden bit a bit con los constructores MIPS
`func_1EB2B0`/`func_2DBAB0` (formato de datos 11.5).

`ps2_object_civ_load_archive` selecciona la entrada `172 + indice`, como
`func_32F1F0`, usando la fuente de sectores instalada. La adaptacion nativa
lee en un buffer privado redondeado a sectores con `raw=1`: `raw=0` usa
el staging compartido como rebote y corromperia un escenario abierto.
Se validan indice, extension y desbordamiento del redondeo, y se liberan
los buffers en todos los errores. Los tests cargan las 14 civilizaciones
con un fichero de staging abierto y comprueban tanto contenido como
posicion; ASan/UBSan cubren tambien las escrituras hasta el fin de sector.
El parser deja intactas las salidas ante cabeceras truncadas o capacidad
de recursos insuficiente. No se asignan estos recursos compartidos a
jugadores activos: su construccion y copia de masters siguen pendientes.

La seleccion del menu usa ahora `ps2_campaign_session_load`, una conexion
DC de vida util (NO un constructor de mundo). Conserva el `ps2_scn_world_t`
leido por la cadena original en su direccion original, incluidos los
autopunteros del escenario/timeline, y posee civilizaciones unicas, toda
la metadata grafica y los bancos de terreno; toma prestadas las tablas
LOS decodificadas del ELF.
La region de datos residente de la UI empieza ahora en38CEE0 para incluir
las tablas LOS adyacentes, sin otro lector ELF ni una formula circular nueva.

Los bancos de terreno se leen del recurso169: sus tres words de descriptor
coinciden con los del original `3929BC`, segun los segmentos reales del
ELF. `32F3E0` establece20 bancos de32 entradas, lee dos cabeceras de80 bytes
y, por cada token de costes no nulo, lee128 bytes de costes y512 bytes de
efectos. El token de efectos no condiciona esa asignacion. El parser
conserva ambos tokens y todos los bits float, incluidos sNaN; cada efecto
conserva cuatro words signed. El recurso real ocupa12960 bytes.
El puente `ps2_object_terrain_tables_load` posee buffers y referencias
internas en almacenamiento inmovil; rechaza truncado, trailing y efectos
PS2 sin banco de costes, en lugar de instalar direcciones originales.
Cuatro snapshots del cuerpo MIPS completo, con solo las fronteras de
calloc/open/read/close adaptadas, contrastan memoria mundial no alterada,
cabeceras, contenido de23 bancos (20 reales y3 dispersos) y secuencia de
lecturas/reservas. Los tests nativos verifican tambien limpieza ante fallo
de carga y persistencia de datos tras otros escenarios/shutdown.
No se ejecuta con ello el constructor del mundo ni su cache regional.

Esta integracion detecto un nombre incorrecto del parser: el byte
serializado por2036A0 en `player+C58` NO es la civilizacion. Se conserva
ahora como `fC58`, sin cambiar bytes ni layout. La civilizacion va enC59:
el setup2FCF04 toma el id de23A450 (`scenario+1970`) con indice de slot
cero-based. Para los slots identidad del lector nativo, el jugador1 usa
el indice0. Solo se enlazan slots activos (`scenario+19B0`, getter23A490);
Gaia usa el indice0 del archivo, como el jugador0 original.
No se ejecuta con ello el setup completo ni su seleccion aleatoria:
ids negativos/fuera de0..13 se diagnostican, no se cambian por britanicos.
Las primeras misiones cargan French, Saracens, Mongols, Germans y Celts,
respectivamente, ademas de las otras civilizaciones activas y Gaia.

El menu retiene la sesion al aceptar repetidamente el mismo escenario sin
releer el archivo. Al aceptar una sesion valida, publica
`DC_REQUEST_PLAY_SCENARIO`, libera sus buffers graficos y la entrega a
`dc_live_play_run`; no la degrada al sandbox fijo. Errores de
civilizacion/graficos/terreno no dejan una sesion anterior presentada como
nueva; el mensaje muestra el fallo y permite reintentar.
Las pruebas cargan las cinco primeras misiones, comprueban el enlace
contra los ids del escenario, deduplicacion, direccion de autopunteros y
vida util tras posteriores lecturas/shutdown del transporte. Ejercitan
fallos de assets y el camino aceptar/repetir/volver/reintentar del HAL.

La funcion de banderas `func_26AD30` de la decompilacion tampoco se puede
usar tal cual: el MIPS `0x26AD30..0x26AD5C` recibe tres argumentos
(objeto, mascara, habilitar); su cuerpo upstream solo recibe dos.
Las entradas nativas `ps2_func_26AD20`, `ps2_func_26AD30` y
`ps2_func_26AD60` ya preservan la consulta normalizada, activacion
condicional y borrado. Coinciden con 240 secuencias MIPS, incluidos
reutilizacion de banderas, mascaras de 32 bits y habilitar `0x100`:
el original comprueba el argumento completo, no solo el byte bajo.
Esto no modifica el cuerpo upstream incompatible ni instala todavia
el inicializador de clase.
La limpieza final del constructor, `func_26A420`, tambien esta portada:
pone `+0x5C` a cero, libera la asignacion nativa de `+0x58` y pone
`+0x5E` a cero. La disposicion de sus elementos sigue sin traducir y el
puntero no se trata como una palabra PS2. Coinciden 32 secuencias MIPS,
incluido un segundo reset sin doble liberacion; solo el `delete` PS2
se sustituye en la comprobacion, mientras el cuerpo nativo libera memoria
real. No es el destructor completo de un objeto.

`func_26A540` tambien conserva el cambio original de bandera 1. Compara
primero el byte bajo de habilitar con la consulta normalizada; despues
comprueba el argumento completo. Al habilitar pone los bits 2/1 sin
reclasificar listas. Al deshabilitar con bit 2 borra ambos bits sin
notificaciones; sin bit 2, llama primero al propietario vt+0x114, cambia
la bandera y recarga propietario/banderas para vt+0x110, guardando el
nuevo indice del jugador. No selecciona un nuevo id. Coinciden 504
transiciones contra los cuerpos RGE MIPS reales, con las tres listas,
contadores y registro mundial, incluidos argumentos 0x100/0x101 y
negativos. Los servicios ausentes fallan diagnosticados; una baja ya
ejecutada no se revierte si falta el metodo de alta.

La tabla de objeto generico `0x4DF610` resuelve vt+0x44 a `func_367EE0`
y vt+0x4C a `func_367FA0`. Para tipos de pool menores que 30 seleccionan
`func_266D20` (posicion) y `func_2673D0` (grafico). Las listas de sprites,
invalidacion de mapa, membresia de casillas y vision descritas mas abajo
ya tienen sus servicios nativos contrastados; no completan esas clases.
La posicion sigue necesitando el gestor de obstrucciones instalado en una
clase completa y el contexto real de mundo/camara; sus altas/bajas jerarquicas
ya estan contrastadas como servicios. El cambio de grafico necesita su cadena audiovisual
completa. No se sustituyen por setters que omitan esos efectos.

Otro prerrequisito del constructor ya esta conectado al HAL: la cadena
aleatoria `func_1AAB30` -> `func_119868`. El estado inicial es 1, leido
del entorno libc del ELF (`[0x38C2B4] + 0x58`), y la actualizacion es
aritmetica uint32 `estado * 0x41C64E6D + 0x3039`. El SDK devuelve los
31 bits bajos y el metodo de juego su resto modulo 32768, no los bits
altos del generador ni la secuencia de `rand()` de KOS/host.
`func_119858` y `func_1AAB70` conservan todos los bits de la semilla;
sus alias con ceros iniciales comparten el mismo estado nativo.
Se reprodujo primero el fallo de secuencia del HAL anterior. Ahora
coinciden 33537 extracciones con los cuerpos MIPS originales, sin
sustituir llamadas aleatorias, con semillas limite y secuencias
intercaladas de ambas interfaces. El test del HAL comprueba tambien que
no se modifica el estado de `rand()` del sistema. Esto no completa los
demas servicios del constructor ni inicia una partida.

El generador se comparte ahora mediante `src/ps2_random.c`: el HAL conserva
sus entradas SDK/de juego y los sprites llaman al mismo estado, no a otra
copia ni al `rand()` del sistema. Una prueba intercalada HAL/sprite/SDK
comprueba esa propiedad tambien en el ejecutable enlazado completo.

`src/ps2_math.c` comparte las conversiones SDK `func_123350`/`func_1233E0`.
No son instrucciones `cvt.w.s`: el SDK decodifica los bits de float32 con
aritmetica entera mediante `func_122A50`. Truncan hacia cero, convierten
NaN/subnormales a cero y saturan los desbordamientos segun signo y destino;
el destino unsigned devuelve cero para negativos. Coinciden 26144
conversiones con los tres cuerpos originales, incluidos todos los
exponentes, limites signed/unsigned, infinitos y NaN raw quiet/signaling.
El comparador ya no sustituye las llamadas a esas conversiones. El puente
C++ conserva sus entradas signed, delegando en el mismo modulo; la
orientacion de objetos reutiliza la entrada unsigned. No se reemplaza
con ellas la instruccion `cvt.w.s` usada por la animacion.

`src/ps2_sprite.c` aporta interfaces nativas, no layouts PS2:

- `func_2634A0` comprueba la capa propia si no hay deltas o su buffer es
  nulo; con deltas comprueba solo las capas de los hijos inmediatos, sin
  recursion ni incluir la capa propia. `func_183740` devuelve 0 para un
  sprite sin grafico. Coinciden 129 consultas MIPS. Los limites/punteros
  nativos invalidos se diagnostican sin convertirlos en una respuesta 0.
- `func_183780` inicializa todos los campos originales de un sprite
  animado y preserva su byte activo, que pertenece al pool. Usa el minimo
  float32 `0.001f` (`0x3A83126F`) y solo consume azar si el flag 0x04 del
  grafico esta activo y su duracion original es <= 0. Conserva incluso
  el caso original que elige frame == cantidad de frames; no lo limita
  artificialmente a cantidad - 1. Coinciden 1800 inicializaciones con
  MIPS, incluidos cero con signo, NaN/Inf y comprobacion del siguiente
  valor aleatorio, sin sustituir el RNG.
- `func_1839D0` actualiza los campos temporales reales: velocidad anterior
  en los bits de `f14`, intervalo ajustado por velocidad, acumulador,
  frame anterior, avance de palabra truncada a signed16, vuelta,
  pausa de repeticion y parada por flag 0x08. Conserva los wraps de
  frame y no cambia su avance por un contador sin limite. Mantiene
  separados los productos/restas float32 para no introducir FMA.
  Coinciden 3072 snapshots de secuencias con las instrucciones originales
  en el modelo float32 del host, incluidos cambios de velocidad,
  deltas negativos, pausas, one-shot y pasos mayores que signed16.
  Se diagnostican intervalo cero, conversion fuera del modelo finito
  y el bucle original no terminante con cero frames; el fallo puede
  ocurrir tras mutaciones parciales, sin rollback. No dibuja ni emite
  sonido: esas operaciones pertenecen a otros metodos.
- `func_1841B0` solo borra activo en las 6000 entradas; `func_184210`
  busca la primera libre y llama al inicializador real; `func_183920`
  libera el byte activo. Coinciden 13 snapshots completos del pool,
  incluidos agotamiento, ultimo slot, reutilizacion y reset. No son las
  listas de sprites ni el ciclo de animacion/renderizado.
- `func_2621E0` calcula el indice de frame y su resultado de espejo
  original a partir de direccion, frames, angulos y umbral de espejo.
  No normaliza direcciones ni limita indices. Conserva el wrap de
  palabra de 32 bits sin overflow con signo en C; en el caso especial
  de dos angulos devuelve la direccion, no un booleano. Coinciden con
  MIPS 6352 casos de limites y 20608 direcciones de los graficos reales.
  La interfaz nativa publica por separado el status y ambos resultados.
- `func_183150` reinicia completamente el pool de 10000 nodos y enlaza
  su cadena libre. `func_1831B0` extrae la cabeza sin borrar el payload;
  `func_183210` devuelve nodos LIFO y acepta NULL. Se contrastan 14
  snapshots completos y 10004 intentos de asignacion con MIPS
  (solo memset/printf sustituidos), incluidos agotamiento y payload
  conservado. Este reset, a diferencia del pool de sprites animados,
  si borra todos los nodos. No destruye los sprites referenciados. El llamador
  debe conservar el pool en su direccion y devolver cada nodo una vez;
  los punteros ajenos al pool se rechazan con diagnostico.
- `func_1827B0` retira la primera coincidencia por grafico, o decrementa
  su byte de referencias extra y termina sin invalidar/liberar.
  `func_182890` guarda el siguiente nodo antes de actualizar la animacion
  real y retira nodos flag-1 al completar la vuelta, ignorando referencias
  extra en esa retirada automatica. Los metodos estaticos `183450` y
  `183670` son realmente no-op y retorno cero en el original; no son
  callbacks inventados. La liberacion `183380`/`183920` borra activo,
  conserva el resto del sprite y devuelve el nodo por `183210`.
  La consulta de capa/deltas y `26A460` invalidan el mapa real cuando
  corresponde; sin propietario no se invalida. Coinciden 480 snapshots
  de listas, nodos, sprites y tiles con todos esos cuerpos originales,
  sin sustituir animacion, consultas, SDK o invalidacion.
  Se conserva incluso el cursor original: no avanza tras un superviviente
  flag-1. Una retirada posterior puede desenlazar ese superviviente sin
  liberarlo; no se cambia por un algoritmo generico de listas.
  El pool antes global es un argumento nativo explicito. No instala
  un constructor de objetos; las referencias
  son prestadas. Se diagnostican nodos/cadenas nativos invalidos y errores
  de los servicios llamados, que pueden dejar mutaciones parciales.
- `func_1824A0` limpia todos los nodos alcanzables, guardando el siguiente
  antes de devolver cada nodo al pool. Ignora flags/referencias extra y
  conserva el propietario; solo borra la cabeza al terminar, como MIPS.
  No recupera nodos que ya quedaron fuera de la cadena. `func_1825D0`
  ejecuta esa limpieza y adopta una cadena disjunta del mismo pool,
  sin clonar nodos/sprites ni liberar el almacenamiento de la lista.
  Coinciden otros 200 snapshots con los cuerpos originales, incluidas
  listas vacias, referencias 255, propietarios nulos, preservacion de
  sprites de la cadena entrante y el orden LIFO de los nodos devueltos.
- `183240` inicializa el sprite estatico preservando activo; comparte ese
  cuerpo con `183780`. Solo la rama estatica con play_sound ejecuta el
  `261ED0` real con intervalo0->1, propietario/direccion recibidos y
  niveles0/0. `184070` borra solo activo en4000 slots y `1840D0` toma
  el primero libre. `263450` elige ese pool o el de6000 animados por
  graphic.flags1; la rama animada no emite ese sonido inicial.
  Los pools/recursos son vistas prestadas explicitas, no globals ficticios.
- `182610` invalida antes de buscar duplicados; la coincidencia aumenta
  extra_refs con wrap byte sin cambiar offsets/prioridad. El alta inserta
  por orden ascendente de byte bajo, antes de los iguales, usa la fabrica
  real y escribe offsets signed-low16 por `183390`. Los nodos reutilizados
  preservan extra_refs: no se reinicia ese byte que MIPS deja intacto.
  Coinciden180 snapshots completos de4000 estaticos,6000 animados,10000
  nodos,lista,mapa y RNG: reset/reuso, agotamiento estatico/de nodos,
  prioridades iguales/fuera de byte, offsets fuera de short, duplicados
  y dirtying previo. Se ejecuta el despacho sonoro real sobre graficos
  genuinamente sin sonido; no acredita playback de muestras.
  Errores de servicios o asignacion se diagnostican sin rollback; se
  devuelve el nodo al pool si falla la fabrica, como la rama original.
  Native/ASan/UBSan/HAL/SH-4 correctos. No hay renderer/clase instalada.
- `2673D0` conserva el grafico previo, resuelve NULL mediante el id de
  reposo del master y ejecuta retirada/alta reales o invalidacion sin
  lista. Solo cambia si el grafico resuelto difiere; despues borra heading.
  `1DC9D0` ejecuta ademas el vt+2E8 real. `1DCF10` transforma f7C con
  los float32 originales PI/4 y TAU, max(angles,8), suma negativa una
  sola vez y conversion SDK unsigned. `26EE70` omite solo clase27.
  `26A680` escribe primero el byte de direccion y notifica la lista
  por su target real `182E90`: `183610` despacha sonido estatico0->1;
  el target animado `183F60` es un no-op original, no un backend vacio.
  `279060` compara antes del fallback; flag100 retira de la lista el
  grafico indexado por master+15C, limpia el flag y restaura heading
  despues de `1DC9D0`. Ese word opaco se carga por la lectura original
  `2D7050` (+15C no es el grafico de construccion +16C), contrastado
  en los8183 masters de las14 civilizaciones. `367FA0` selecciona
  `2673D0` para pool<30, `1DC9D0` para pool<70 y `279060` para el resto.
  Coinciden1568 snapshots
  completos de objeto,4000 estaticos,6000 animados,10000 nodos,lista,
  mapa y RNG, con callees reales; igualdad, fallback/ausencia,
  referencias/auxiliares, ambos vt+2E8, clase27, angles0/1/2/8/16/255
  y angulos continuos negativos/NaN/Inf, incluidos los limites de
  despacho pool20/29/30/69/70/80/255. Los recursos del corpus son
  genuinamente sin sonido. No acredita muestras, playback o renderer.
  Native/ASan/UBSan/HAL/SH-4 correctos; no instala clases parciales.

El productor de esas vistas es `ps2_graphic_table_load`/`_load_archive`,
basado en el lector real `func_261920` y el enlace `func_261E20`, entrada
163 de ALL_DATA. Las 5024 vistas y los 10828 enlaces delta coinciden con
los cuerpos MIPS, recorriendo la entrada hasta EOF; en esa comprobacion
solo se sustituyen lectura/memset y los lookups de sonido estan vacios.
Se retienen duracion, multiplicador de velocidad, pausa de repeticion,
flags, capas, espejo, angulos y cantidad de frames (bytes originales),
con todos los deltas y los enlaces -1 hacia el propio grafico.
No se inicializan con ello las clases SLP/sonido ni sus recursos.

Para no duplicar el parser ni heredar el limite de cuatro deltas de
`genie_graphic_t.deltas`, `genie_visit_graphics` visita cada registro
completo junto con su span de deltas serializados. Ese span solo se toma
prestado durante el callback. La vista del sandbox sigue conservando
sus cuatro deltas, sin cambiar su comportamiento. El loader nativo
posee tablas/buffers independientes y estables; rechaza truncamiento,
bytes sobrantes e ids negativos distintos de -1. Las referencias a
slots positivos ausentes permanecen nulas, como la tabla original.
Los conteos que no caben en los campos byte del lector original se
rechazan explicitamente, en lugar de desincronizar el stream.

La lectura privada comun se extrae a `ps2_campaign_load_resource`: tanto
graficos como civilizaciones reutilizan el transporte `raw=1` con buffer
redondeado a sectores y liberacion por el llamador. El tamano publicado
es el logico, no el padding. Las pruebas cargan graficos/civilizaciones
con un fichero de staging abierto y conservan sus bytes y posicion.
Se comprueban tambien propiedad tras liberar el input, tablas con cinco
deltas (sin truncamiento), autorreferencias y errores con ASan/UBSan.
Estas clases/vistas todavia no se conectan al inicializador RGE completo
ni son un reemplazo de las notificaciones TRIBE.

El comparador diferencial es un interprete reducido de las instrucciones
originales, con shims declarados por prueba, no una PS2 fisica ni un
emulador completo de la FPU EE. Su aritmetica flotante usa conversiones
float32 del host: no certifica todos los detalles de redondeo, valores
especiales o denormales del hardware PS2. Las comprobaciones enteras de
frames y pools no dependen de esa limitacion. La animacion por tiempo
`func_1839D0` se contrasta solo en ese modelo, con conversion `cvt.w.s`
truncada hacia cero dentro del rango signed32; no certifica identidad
bit a bit frente a la FPU EE fisica.

La invalidacion de mapa `func_1C9E00` ya normaliza los extremos del
rectangulo inclusivo, descarta regiones exteriores, recorta al mapa
y escribe solo `tile+7=0xCC` y `tile+A=byte(flag)`. La reconstruccion
geometrica reutiliza ahora esa funcion para marcar el mapa completo,
en lugar de duplicar solo ese caso. `func_1C9F00` reinicia exclusivamente
los cinco bytes originales +7/+8/+9/+A/+E. Coinciden con MIPS 21609
rectangulos y tres resets completos, incluidos limites signed32, mapas
no cuadrados y todos los bytes que no deben alterarse. Se conserva
el limite nativo existente de 200x200 y se diagnostican mapas invalidos.
`func_3675D0` conserva la altura visual del master, salvo master nulo o
tipo-80 con flag-0x800, que devuelven cero. `func_26A460` calcula los
extremos x/y con las conversiones SDK reales, resta uno al extremo
inferior x y la altura truncada mas uno al inferior y, y llama a
`func_1C9E00` con flag cero. Conserva el wrap de palabra en esas restas
sin overflow signed en C; la coordenada z del objeto no participa.
Coinciden 225 alturas y 224 mapas completos con las instrucciones
originales, incluyendo limites signed32 y aritmetica float32 del modelo.
El parser retiene ahora las tres dimensiones; los 8183 masters coinciden
tambien en esos campos con sus lectores reales. Se aplica el ajuste
postlectura de `func_1C5E50`: altura `0.01f` para clases 5/31/33.
La vista nativa de registro del propietario toma prestado el mapa que
perteneceria a world+0x3C. Sigue sin ser una clase mundo ni construir una
partida; quien la conecte debe mantener vivos mapa, propietario y master.

El lector retiene tambien `master+0x02`, contrastado en los 8183 masters.
`267380` aplica ese modo a la elevacion del objeto: cero reemplaza z,
uno solo permite elevarlo y el resto conserva el valor anterior.
`1DD650` usa ese cuerpo y los metodos de flags originales: activa 0x20
si z coincide con la elevacion pedida, lo borra si no coincide y lo borra
siempre cuando no hay tile actual. `367F60` despacha al cuerpo base
para tipos menores de 30, y al derivado para el resto.
Coinciden 37632 snapshots de objeto completo y retorno con las instrucciones
reales y sus callees de flags, incluidos el umbral 29/30, presencia de tile,
modos 0/1/2/255, limites float32, ceros con signo, subnormales y NaN/Inf,
en el modelo de comparaciones del host, no una certificacion de FPU EE.
Las entradas nativas separan status y resultado y diagnostican
objeto/master/output nulos. El tile es prestado: estas funciones no lo
registran ni lo cambian, y no instalan el movimiento incompleto.

`26A700` porta la espacializacion original del sonido, no un proyector de
sprites ni un reproductor. La vista nativa lleva campos reales prestados:
mundo de`game+404`, origen de camara`C6C/C70`, escala
del mundo del propietario`A4`, altura del viewport y bytes`map+8ECD/8ECE`.
El objeto conserva ahora la coordenada original`+2A` como screen_y.
El cuerpo nativo`186010` selecciona realmente por indice/count/array de
jugadores; no recibe un resultado preseleccionado ni elige uno por defecto.
El count PS2 no positivo corresponde a cero entradas en los bounds de la
vista nativa. Un array nativo ausente con indice valido se diagnostica como
error, no como jugador inexistente. No se construye con ello la camara/mundo.

La ausencia genuina de jugador o de su vista de visibilidad retorna0 SIN
modificar los dos outputs. Coordenadas SDK fuera del mapa o visibilidad
filtrada escriben en cambio panoramica0/atenuacion-5000. Se consulta la
visibilidad del jugador de CAMARA, no del propietario del objeto. Visible
0F siempre permite continuar; 80 exige`8ECE==0`; desconocido0 exige
ademas`8ECD!=0`. Se conserva el orden de las operaciones float32, las
conversiones SDK, el clamp de pan a[-1000,1000], su correccion de atenuacion
y el wrap de palabra signed32. El retorno final exige atenuacion>=-4999:
las muestras normales-4998 y-5001 quedan a lados distintos. Si los dos
outputs comparten direccion se mantienen incluso las recargas/escrituras
del original, en lugar de calcular ambos resultados en temporales aislados.

Coinciden1406 snapshots completos de retorno/outputs/guardas/objeto/jugadores/
mundo/camara/visibilidad/mapa/plano global, ejecutando`186010`, `1378C0` y
SDK MIPS completos, sin call doubles. Se cubren indices/counts con signo,
mundo/jugador/visibilidad ausentes, propietario distinto del observador,
gates de bytes0/1/2/255, limites del mapa, clamps/umbrales exactos, NaN/Inf,
alturas signed32 no cero, wrap y alias de outputs. El checker codifica el
overflow float32 como IEEE del host; NO emula ni certifica los flags de
excepcion de la FPU PS2. Un viewport nativo cero se diagnostica antes de
dividir, solo si esa rama se alcanza. Native/ASan/UBSan/HAL/SH-4 y corpus
diferencial completo frescos pasan. La aritmetica se comparte ahora con
`2617B0` y `261ED0` llama a este cuerpo real de espacializacion de objetos.
El selector `25F6E0` tambien esta portado; siguen pendientes sus backends
`25D2D0`/`25D060` y las clases audiovisuales completas, sin callbacks vacios.

### Movimiento base y almacenamiento de efectos

`266D20` ya esta portado como servicio nativo completo; no esta instalado
en una clase ni en un mundo de partida. La vista explicita referencia la
ocupacion global real y el gestor de obstrucciones, ademas de los limites
flotantes y escalas del mapa del propietario. El gate `object+1C` retorna
altura0 sin leer esos servicios; no es el array de hijos de un edificio.
El clipping conserva epsilon0.001 y NaN hacia el limite superior. Al cambiar
de casilla retira/anade ocupacion, retira vision con el tile previo aun
instalado, cambia posicion/tile y revela si state2. No interpreta un miss
ordinario de retirada ni el cap250 de alta como errores.

La altura visual decide la actualizacion de obstrucciones; se aplica el
setter original vt+48 y se devuelve la altura del terreno, que puede diferir
de la z conservada en modo2. Se comparten las17 pendientes originales con
la proyeccion anterior, manteniendo el orden float32; el default de movimiento
es plano, sin relajar el rechazo de pendientes invalidas de `1CAFB0`.
Las proyecciones son relativas al tile, con wrap signed16 en `28/2A/2C/2E`,
no posiciones absolutas con los offsets de pantalla de la casilla.

Coinciden1160 snapshots de retorno/objeto/tiles/ocupacion/obstrucciones y
las1365 cabeceras jerarquicas. Los metodos de elevacion/vision y los pools
ejecutan sus cuerpos reales, no callbacks de sustitucion. La comparacion
de movimiento usa LOS0; las pruebas nativas ejercitan LOS positiva con
descubrimiento y retirada reales. Native/ASan/UBSan/HAL/SH-4 correctos.
No se certifican excepciones de FPU EE ni pathfinding/ordenes.

Las consultas `1DEA80` y `2796A0` necesarias para el movimiento derivado
ya leen el speed `master+A4` real y el multiplicador `graphic+1C`.
Sin grafico o con multiplicador <=0 se conserva el speed del master;
NaN no cumple ese test y entra en la multiplicacion. `2796A0` retorna0
cuando el short `object+124` es positivo, sin leer master/grafico.
Las tablas originales que usan `1DCFE0`/`197E40` seleccionan `1DEA80`;
las TRIBE verificadas seleccionan `2796A0`, incluido `26F9E0`.
No se instala una vtable a partir de ese hallazgo.
El speed serializado tambien se compara con el lector MIPS real en los
masters de tipos20+, sin cambiar consumo de bytes del parser.
Coinciden3904 resultados de velocidad bit a bit y todos los3920 snapshots
de entradas/guardas. Hay16 productos adicionales con dos operandos NaN
de payload distinto donde host compilado e interprete IEEE eligen payloads
distintos: solo coincide la categoria NaN, NO sus bits. No se cambia el
motor para imponer una eleccion IEEE que tampoco certifica la FPU EE.

`1DCFE0` conserva los rastros por master de modos1/2 y su grafico de
reposo real, el count signed-low16, la interpolacion desde la posicion
previa y el acumulador original: cuando count<=0 suma otra vez el
acumulador anterior, no solo la distancia. Los productos de distancia y
consumo se redondean por separado para evitar FMA adicional del compilador
host; una regresion nativa reproduce la diferencia sin esa proteccion.
El id serializado de reposo `master+10` se contrasta con un lookup de
identidad en los8183 masters; no se inventa un recurso cargado.
La consulta vt+114 real decide el clamp de huella0.01; tambien Y usa
map.width, no height. Sigue el `266D20` real y el despacho por terreno:
entrada/salida flag20, cambio de terreno y cadence signed32 de la misma
casilla. Se conserva incluso que una salida se gatee con f00 pero emita
el grafico f04. La cache conserva orden x/z/y y timestamp del propietario.

`197E40` captura las coordenadas truncadas previas, llama a `1DCFE0` y,
solo con id>=0 y cambio de tile truncado, escribe los bytes6/7 de los
nueve punteros `object+D0`. Sus otros bytes y punteros se preservan;
siguen siendo registros opacos, sin atribuirles clases no verificadas.
`26F9E0` retira la huella previa, ejecuta `197E40` y marca la nueva mediante
`1CA430`/`1CA180`/`1CA7F0` reales, incluidos el clear original limitado
a la columna izquierda y la deduplicacion de regiones. Guarda el id y
radio en C6/C7 como bytes bajos. El puntero130 es solo un gate opaco:
no se interpreta ni se omite su test antes/despues del movimiento.
`367EE0` conserva los umbrales de tipo <30/<50/<80/>=80.
Coinciden3072 snapshots compuestos de retorno/objeto/efectos/ocupacion/
obstrucciones/tiles/metadata y registros de puntos, con punteros D0
NULL/aliased e ids negativos/cero/positivos. Se ejecutan los callees
reales; LOS0 y graficos genuinamente sin sonido en este fixture.
Native/ASan/UBSan/HAL/SH-4 correctos. La raiz cuadrada/ACC del comparador
usa float32 IEEE del host, no una certificacion hardware de FPU EE.
Las vistas siguen prestadas, sin instalar clases ni un mundo de partida.

`ps2_sprite.c` porta tambien el almacen de efectos que requiere `1DCFE0`,
separado de la lista de sprites animados. `260950` inicializa el gestor y
`260A20` crece en chunks de100 records, zero completo y cadena libre99..0.
`261340` retira la primera coincidencia del tile anterior y reinserta al
principio incluso dentro del mismo tile. Usa la tabla original `4CB600`,
eleva z solo por debajo del terreno y guarda las proyecciones como palabras
de32 con extension de signo de los16 bits bajos. Las cabeceras por tile
son sidecars: no se escriben punteros LP64 sobre el campo PS2 `tile+18`.
Coinciden864 snapshots completos de gestor/200 efectos/mapa/tiles/cadenas.

`260FD0` conserva el setter de posicion sin clipping propio; `260ED0`
porta la retirada de tile, bucket y lista activa y el push LIFO, conservando
payload y enlaces obsoletos. `2611E0` conserva el test unsigned elapsed>1000,
los60 buckets y las vueltas pendientes en `effect+10`; `2612C0` sincroniza
timestamp y limpia activos/buckets sin reiniciar cursor ni contador.
Coinciden528 snapshots completos con los callees MIPS reales, incluidos
wrap del timestamp, cursor59->0, retirada head/middle/tail, doble retirada
y clear vacio. Los ciclos/miembros ajenos y un clear que no avanzaria se
diagnostican; no se sustituye el reloj MMIO por un cero constante.
El helper nativo de vida libera chunks, no el mapa prestado; sus referencias
externas/cabeceras de tile deben descartarse antes.

La metadata grafica conserva ahora el id de sonido principal, el byte
`graphic+38` y los tres pares frame/id de cada direccion. Se copian desde
el span completo del visitante, con almacenamiento propio; no sobreviven
punteros al buffer serializado liberado. Coinciden3219 eventos contra
`261920`, usando un lookup de identidad en el fixture para comprobar cada
id enlazado y cada short de frame, no un reproductor ficticio.
Las5024 metadata graficas y10828 enlaces delta siguen coincidiendo.
No son muestras ni clases sonoras cargadas.

`ps2_sound.c` porta el selector ponderado `25F6E0`: gate global, scan inverso,
ticket unsigned con producto wrap32 y `DIVU`, pesos signed16, comodines solo
en los registros y muestra unsigned16. Conserva incluso peso0 con ticket0.
Pan/atenuacion pasan por shifts aritmeticos4/6 sin clamps nuevos.
Coinciden3375 snapshots de entradas completas y llamadas ordenadas a niveles/
reproduccion. `25D2D0` y `25D060` son fronteras de plataforma explicitas,
no implementaciones AICA; si realmente se selecciona una muestra y falta
backend, se diagnostica el error, sin fingir reproduccion.

`261ED0` conserva el sonido principal, la normalizacion signed-low16 de
frames/direccion y los tres eventos por angulo. Un frame negativo termina
el scan, no solo omite ese evento. Conserva los intervalos forward/wrap y
la asimetria original sin objeto: los eventos forward usan niveles0/0;
los de wrap usan los argumentos recibidos. Con objeto ejecuta `26A700`,
incluso antes de comprobar una muestra direccional ausente.
Coinciden3240 snapshots completos y eventos ordenados contra MIPS.
La tabla prestada contiene recursos sonoros realmente cargados o ausencias
reales; sus IDs graficos no se convierten en recursos ficticios.

`2617B0` conserva el gate flag8 y la espacializacion desde el mundo del
gestor, el viewport global y `screen_y` signed32. No anade tests de vision
de objetos; si es audible llama al `261ED0` real con frames0->1.
Coinciden1440 snapshots completos, con NaN/Inf, wrap y umbrales exactos.
La aritmetica comun conserva los outputs aliased de `26A700`; sus1406
casos previos siguen pasando tras extraer el helper compartido.

`260AB0` porta el control completo de emision: clamps a width-1/height-1,
crecimiento real, pop libre/push activo, proyeccion, lifetime automatico,
fase aleatoria y buckets. El random procede del mundo global real, no
necesariamente del mundo del gestor; contador100->0, overflow signed y
timestamp wrap se preservan. Tambien conserva la resta unica de60 del
indice de bucket: si aun queda fuera0..59, el nativo diagnostica en lugar
de escribir fuera del gestor. No sustituye ese comportamiento por modulo.
Coinciden1424 snapshots de retorno/gestor/dos chunks/cadenas y audio
ordenado, creciendo mas alla de100 efectos y ejecutando todos esos callees.
La comparacion ejecuta ademas `2261C0` original sobre palabras MMIO de
fixture, incluido overflow/acknowledgement; el nativo observa su frontera
de reloj, no instala ni certifica todavia un backend Dreamcast equivalente.
Los probes de audio solo observan las dos fronteras de plataforma finales.
No se han cargado archivos de muestras ni producido sonido real.

Quedan pendientes la carga de recursos/reproduccion, el backend de reloj
de la rama real-time y los constructores/clases completos que instalan
estos servicios. Los servicios nativos diagnostican dependencias ausentes en las
ramas que las requieren, y pueden fallar tras mutaciones parciales, sin
rollback ni callbacks vacios. No se instala una vtable parcial ni una partida.

`src/ps2_spatial.c` porta el almacenamiento espacial que necesita el
movimiento, sin cambiar el stride de 28 bytes de los tiles:

- `1D0430` prepara la tabla de 251 buckets y los cuatro pools de anchura
  2/4/12/250 punteros. Sus chunks crecen en area>>3, area>>5, 32 y 16
  buffers, respectivamente. `1D07D0` amplia las dos tablas de descriptores
  desde ocho entradas, de cuatro en cuatro; `1D08E0` asigna los chunks
  sin borrar sus payloads.
- `1D0DC0` prioriza la cadena libre LIFO sobre los slots todavia no usados.
  `1D0EC0` guarda el enlace libre en el primer slot; conserva los demas.
  Se mantienen cursores, cantidades disponibles/totales y estadisticas,
  no se sustituyen por un vector o lista genericos.
- `1D0CB0` permite duplicados y punteros NULL, cambia de bucket solo al
  superar su anchura y omite altas al llegar a 250. `1D0B40` retira la
  primera coincidencia, coloca el ultimo elemento en su hueco y reduce
  el bucket cuando corresponde. La ultima retirada devuelve el buffer
  sin borrar su puntero ya obsoleto; solo el count determina su validez.

Coinciden 775 snapshots con los cuerpos MIPS, incluida la inicializacion
real, crecimiento de tablas mas alla de ocho/doce chunks, todos los saltos
de bucket, orden de elementos, enlaces libres, payloads escritos que deben
conservarse, limite, misses y liberacion completa. Solo se sustituyen
malloc/free/memcpy/memset. Se normalizan las direcciones entre los slots
PS2 de cuatro bytes y los punteros nativos; no se comparan payloads nunca
inicializados.

`ps2_map_objects_create` posee tablas/chunks y un sidecar por tile, pero
toma prestados mapa, tiles y actores. El count sigue siendo `tile+0x0D`;
el slot PS2 opaco `tile+0x14` no recibe punteros del host. Solo puede haber
una vista gestora por mapa, que debe permanecer vivo y estable en forma.
Requiere un mapa vacio de 1..200 por eje y area >=32; los menores
producirian chunks originales de tamano cero y se diagnostican, no se
inventan reservas minimas. Cada buffer se devuelve una sola vez a su
bucket; se rechazan punteros ajenos, buckets y counts invalidos.
`ps2_map_objects_release` es un wrapper nativo: ademas de liberar los
pools como `1D06A0`, borra los counts prestados, sin destruir actores.
No se ha instalado un movimiento, destructor de actores ni constructor
de mundo parcial con estas funciones.

`src/ps2_visibility.c` porta las entradas completas `1374E0`, `1377A0`,
`1378C0` y `138320`, no la niebla simplificada del sandbox:

- Inicializa los 40000 bytes originales de contadores a 0xFF, conserva
  ancho/alto/area y genera ambas mascaras y sus inversas con los shifts
  de palabra originales (incluida la seleccion por los cinco bits bajos
  del numero de jugador). La vista y su buffer deben permanecer inmoviles.
- La consulta usa las mascaras vivas `player+C24/C28` sobre la palabra
  compartida de cada tile, no sus contadores privados. La visibilidad
  tiene prioridad: devuelve 0x0F visible, 0x80 explorado o cero desconocido.
- La retirada rectangular recorta los limites sin normalizarlos: un
  rectangulo invertido no se convierte en otra region. Aplica la bajada
  de byte exacta: 0 queda en 0, 0xFF queda en 0xFF, 1 pasa a 0, y el
  resto decrece (incluido 0xFE a 0xFD). Solo al resultar cero borra el
  bit visible propio y, si el flag de jugador actual no es cero, escribe
  `tile+9=0x80`. No borra exploracion ni bits de otros jugadores.
- El reset borra todo el buffer solo si estaba activo, deja nulos los
  enlaces de counts/owner/map y conserva world, dimensiones, estadisticas,
  mascaras y el plano compartido. No libera esas referencias prestadas.

Coinciden 7613 snapshots completos y 2646 consultas con los cuerpos MIPS,
con solo memset sustituido. Incluyen mapas 1x1 a 200x200, las 256 entradas
posibles de count, limites signed32, endpoints invertidos, gates de palabra
completa, prioridad de mascaras, cola intacta del buffer, bits ajenos y un
segundo reset inactivo. Los punteros/filas PS2 se normalizan para la vista
nativa plana; no se copian palabras PS2 como punteros del host.

La metadata circular se decodifica de los bytes originales del ELF
`38CEE0..38FAF4`, con las tablas de punteros `38FA40`/`38FAA0`.
`ps2_los_tables_load` toma esa region exacta, resuelve los punteros PS2,
valida limites, spans y terminadores, y posee una copia nativa de ambas
tablas de 21 radios. No calcula una formula de circulo ni usa las tablas
sentinela de las pruebas HAL. Se conservan las 904 ternas, incluidos los
42 terminadores `y=999`; los spans tienen como maximo 41 filas y offsets
de -20 a 20. La copia sigue funcionando tras borrar/liberar el input.
Se diagnostican regiones truncadas, punteros invalidos, listas vacias,
offsets invalidos y ausencia de un terminador acotado.

`137A40` conserva el clamp de radio 0..20 y la seleccion de la segunda
tabla por cualquier modo de palabra no cero. `137EA0` porta la retirada
circular completa: limita radios superiores a 20, recorre los spans
originales, recorta por mapa y reutiliza la misma bajada de count y bits
que la retirada rectangular. Los radios negativos de retirada, que en
MIPS leerian antes de la tabla, se diagnostican; no se confunden con el
clamp inferior del getter. Las sumas de coordenadas usan int64 nativo
para evitar overflow de C; los limites signed32 tambien se contrastan
con las instrucciones originales. No hay ninguna notificacion sustituida.

Coinciden los 904 registros y 45 selecciones de puntero contra los datos
y el getter MIPS, y 2208 snapshots completos de retirada circular:
mapa 3x2 y geometria sin recortar en 48x48, ambos modos/radios 0..20,
cap superior, centros dentro/fuera/bordes/limites signed32, contadores,
cola completa, bits ajenos y gates de palabra completa. No se sustituyen
llamadas de estos cuerpos.

La cadena de objetos `268C30`/`26DA20`/`368AB0` tambien esta portada completa
como entradas nativas, sin instalar todavia una vtable parcial:

- Recibe el jugador explicito original, no presupone `object->owner`.
  Jugador NULL o rango resuelto no positivo omiten la operacion.
  Rango -1 convierte el LOS del master mediante el SDK original. Los
  8183 masters contrastados incluyen ahora ese campo `master+0x1C`.
- Solo el byte bajo de rectangle decide la rama; master112 la fuerza
  circular. La rama rectangular exige ambos tamanos positivos segun
  las comparaciones originales, convierte los cuatro limites con SDK
  y resta el epsilon float32 original `0x3C23D70A` (0.01f) a los superiores.
- El override usa flag0x4000 y la paridad de la conversion de
  size_x+size_y: fuerza modo circular 1 solo si esa conversion es par.
  El dispatcher elige base para tipos menores de 80 y override para
  el resto. No se reduce el modo a un byte.
- El marcado de tiles depende de la igualdad entre el numero int32 del
  jugador y el jugador actual int16 del mundo. La vista del jugador,
  las tablas y el contexto compartido son referencias prestadas, no
  constructores ni almacenamiento poseido por el actor.

Coinciden otros 1671 snapshots completos de objeto/master/jugador/contexto,
contadores, tiles y palabras, ejecutando los cuerpos reales de SDK, flags,
circulos y rectangulos sin callbacks de prueba. Incluyen excepciones,
paridad, umbral de tipo, limites, gates, omisiones, NaN/Inf y distinciones
de anchura/signo. Las operaciones flotantes siguen el modelo float32 del
host del checker, no una certificacion de toda la FPU fisica EE.

Las colas originales de coordenadas `player+BB0/BC4` tambien tienen sus
servicios completos `2083D0`/`2082B0`/`208380`/`208480`/`2084A0`:
capacidad inicial explicita, calloc de pares int32, duplicacion exacta,
memcpy del almacenamiento previo, coordenadas signed32 sin filtro,
duplicados y contador de altas independiente que se toma y borra con
wrap de palabra. El clear conserva el buffer y payload salvo que `f0C`
sea no cero; entonces asigna ocho slots cero y borra el flag completo.
El batch es prestado, no transfiere propiedad. Cada cola debe inicializarse
antes de usarse y liberarse al terminar su propietario. El wrapper nativo
de `208420` libera el buffer y borra la vista, pero no borra el jugador
contenedor. Capacidad cero, estados invalidos y overflow se diagnostican,
no se sustituyen por un tamano supuesto; OOM conserva la cola anterior.
Coinciden 252 snapshots completos de escalares y payload reservado,
incluidas secuencias de crecimiento, clear, delta y liberacion; solo
calloc/memcpy/free se sustituyen en MIPS.

`1384C0` es la exploracion permanente rectangular completa, no el alta
de visibilidad `138040`. Solo cambia count 0xFF a cero, incrementa el
total explorado con wrap, conserva bits ajenos y agrega coordenadas a la
cola real del propietario. Si hay jugador actual, consulta sus nueve
palabras originales `C00..C20`: exactamente valor 1 en la relacion con
el propietario agrega tambien a su cola aliada `BC4`. El jugador actual
-1 evita esa consulta; se usan referencias prestadas al array original
de jugadores, con bounds nativos, no una alianza booleana inventada.
El marcado opcional es `tile+9=0x80`, no visible 0x0F. Se conservan el
recorte y endpoints invertidos, los demas counts y la cola completa.
Se validan las dos colas necesarias antes de la primera alta; errores
de asignacion abortan explicitamente, sin exito falso ni rollback
inventado de altas anteriores.

Coinciden otros 480 snapshots completos de mapas, palabras, estadisticas,
jugadores/contexto y las cuatro colas, ejecutando `1384C0` y los cuerpos
reales de append/crecimiento. Incluyen relaciones 0/1/256/-1, jugador
actual propio/ajeno/ausente, extremos signed32, counts 0/1/249/250/254/255,
limites invertidos, gates completos, wrap y liberacion final sin buffers
MIPS pendientes. No se reemplaza una notificacion AI por un callback vacio:
esta entrada no llama a la AI, a diferencia de `137AA0`.

Tambien estan portadas completas las consultas de terreno `1CA560` y
`1CA670`. Ambas siguen los enlaces de `tile+0x0B/0x0C` con la tabla real
de 16 offsets signed de `392020`. La primera encuentra un ancla ordinaria
o de tag0x40; la segunda exige tag0x40 y un indice no cero a la tabla
prestada original `map+8ED8`. Los cuatro bytes signed de cada entrada
se restan/suman en el orden original, sin recortar ni normalizar limites.
Los misses mantienen las salidas inicializadas a x/y, incluso en enlaces
que terminan fuera del mapa. Se conserva tambien el orden de escritura
de outputs que comparten almacenamiento. No se modifica ningun tile ni
la tabla de regiones.

Coinciden 10826 snapshots de outputs, tiles, regiones y mapa contra los
cuerpos MIPS sin sustituir llamadas: todos los nibbles, IDs 0..255,
bytes signed, tags ordinarios/ancla/no soportados, limites signed32 y
una cadena aciclica que visita los 576 tiles de un mapa 24x24.
El checker ejecuta ahora tambien la instruccion LB original con su
extension de signo. Los ciclos malformados, que colgarian MIPS, se
diagnostican tras un numero de visitas acotado al area; hay regresiones
nativas para ese error y para metadata ausente, sin simular que MIPS
terminaria esos ciclos. Las vistas nativas de mapa/tile no cambian de
layout. Esto no instala la tabla `8ED8` en el mundo activo.

Su productor original `1CA7F0` y su append `1CAC00` estan portados
completos. El constructor original inicializa count0/capacidad128 y
pone a cero dos tablas estaticas de 512 bytes en `938AC0/938CC0`
mediante `117CAC` (memset, no un asignador). La vista nativa contiene
las 128 entradas y los 128 punteros con su ciclo de vida explicito;
no representa un constructor completo de mapa.

El productor ordena endpoints sin recortarlos, descarta rectangulos sin
interseccion y de 1x1 y deduplica las cuatro diferencias como bytes
empaquetados, incluso si anclas distintas por 256 tendrian puntos distintos.
Cada entrada nueva asigna tambien el record original de puntos: contador
y capacidad signed16, cuatro esquinas en su orden real y los dos bucles de
paso dos. No se suprime esa lista auxiliar solo porque la consulta de
vision lea unicamente los cuatro bytes. El append ignora (0,0), NULL,
listas llenas y duplicados, comparando las palabras entrantes completas
con los shorts existentes, antes de truncar los shorts almacenados.
Las diferencias conservan el wrap de palabra. No escribe tiles.

Coinciden 2567 estados completos de metadata/tablas/mapa/puntos definidos,
2112 consultas `1CA670` sobre metadata realmente producida y 44 buffers
completos de append contra los cuerpos MIPS y el append real, con solo
un shim de new. Cubren bounds invertidos/fuera/signed32, anclas independientes,
dedup por bytes, 200x200 y el orden exacto. Los records anteriores conservan
tambien todo su payload reservado. No se compara la cola sin inicializar
de una asignacion nueva como si su contenido indeterminado fuera semantica.
La limpieza termina sin records MIPS pendientes. Native/ASan/UBSan/HAL/SH-4
correctos. El caso nuevo 129 y capacidades de puntos no representables
se diagnostican nativamente en vez de escribir fuera de las tablas/shorts
originales; el duplicado numero 128 sigue resolviendose sin alta.
Faltan los llamadores y el enlace del almacen al mundo activo; no se
ha instalado un mapa parcial para aparentar una partida.

El marcado `1CA180` y la limpieza `1CA430` de la huella ya estan portados:
512 snapshots completos de tiles/mapa/tabla/puntos coinciden con MIPS.
Un rectangulo originalmente1x1 es un no-op exitoso antes de leer el mapa.
Se normaliza/recorta, pero el ancla se comprueba antes del recorte; puede
quedar fuera del mapa y no visitar el productor. El marcado usa realmente
`1CA7F0` para el ancla y enlaces relativos saturados -8..7, con wrap de
palabra y la codificacion original `392060`. Solo cambia `f0B&60` y `f0C`;
no toca los planos de visibilidad/obstruccion ni libera metadata al limpiar.
Se conserva una peculiaridad comprobada en `1CA520..1CA53C`: su puntero
interno nunca avanza horizontalmente, por lo que la limpieza afecta solo
a la columna izquierda recortada. No se corrige silenciosamente al portar.
La regresion nativa conserva incluso el resto de bytes de todos los tiles.

La notificacion original TRIBE `2E6EA0` tambien esta portada completa:
las tablas reales `4DDE20+58` y `4DDC90+58` apuntan a ella, no al no-op
RGE `137E90` de `4D9C60+58`. Si el puntero AI original `player+1B6C`
existe, llama a `2959F0` sobre su seccion `AI+3624`. Esta comprueba los
limites `+268/+26C` y escribe cero mediante el setter real `1C1A80` sobre
el byte-grid `+9C00`. La consulta `295980` ejecuta `1C1A40 -> 1C1A50`
y distingue exactamente el byte 0xFF de cualquier otro valor.

La vista nativa presta dimensiones, origen y buffer contiguo, sin apropiarse
de ellos ni construir una AI. La resta de origen conserva el wrap signed32
de SUBU y el setter guarda solo el byte bajo. Sus limites son independientes
de los de la seccion AI. Un read fuera del almacenamiento nativo se
diagnostica con -1, nunca se sustituye por un falso byte 0xFF. El write
fuera del cuadrante y una AI realmente ausente son skips originales.
Un puntero nativo AI ausente NO puede usarse para omitir una AI original
viva que no se haya portado. No se instala un vptr de clase de partida.

Coinciden 3641 snapshots completos de buffer/tail, metadata de cuadrante,
seccion AI y jugador contra las seis entradas MIPS y sus callees reales,
sin doubles: bytes 0..255, stores de palabras completas, origen signed32
con wrap, limites externos e internos distintos, limites vacios y AI
genuinamente nula. Los retornos no definidos de las dos entradas originales
void no se comparan como si fueran parte de su ABI; si se comparan todas
sus mutaciones. Hay regresiones nativas de almacenamiento ausente/corto
y propagacion de errores, con ASan/UBSan, HAL y SH-4 correctos.
Faltan aun el constructor AI y la integracion del conjunto en el mundo activo.

Esta portado completo el alta visible rectangular `138040`, compartiendo
el bookkeeping real de colas/alianzas con `1384C0`. FF registra una nueva
exploracion, agrega a las colas reales, marca el bit explorado y pasa a1.
Un count0 solo pasa a1 y marca visibilidad; no redescubre el tile. Se
incrementan bytes: un resultado250 se retiene en249, pero 250..254
anteriores NO se saturan todos en249. Cuando el resultado es1 se activa
el bit visible y, si el flag completo es no cero, dirty0F.

Coinciden 1152 snapshots completos de counts/tail, tiles, palabras,
estadisticas, jugadores/mundo, las cuatro colas con todo su payload
reservado y estado AI, ejecutando las altas/crecimientos reales.
Se cubren los 256 bytes, mapa inicialmente FF, crecimiento hasta256,
recorte sin normalizar, extremos signed32, relacion exactamente1,
jugador actual propio/otro/ausente, wrap de estadistica/deltas y flags
completos. Native/ASan/UBSan/HAL/SH-4 correctos; la regresion de los480
estados de exploracion permanente sigue pasando tras compartir logica.
La AI permanece intacta incluso con player+00 activo y una seccion AI
valida. A diferencia de `137AA0`, el cuerpo real `138040` NO llama a la
AI ni a consultas de regiones: agregarlas seria inventar comportamiento.

El alta circular `137AA0` tambien esta portada completa, enlazando esos
servicios reales. Notifica mediante el callgate tipado de jugador+vt58
si player+00!=0: tanto al primer descubrimiento FF como a la primera
visibilidad, dos llamadas distintas en ese caso. El metodo RGE real
`137E90` es efectivamente vacio; solo el callgate RGE lo usa. TRIBE ejecuta
su verdadero `2E6EA0` y el setter AI, nunca el metodo base como sustituto.
Un servicio no suministrado falla explicitamente. Esto amplia la vista
nativa de servicios, no construye ni instala una clase RGE/TRIBE parcial.

Los tiles especiales resuelven su ancla con `1CA560`; solo si todavia
tiene countFF consultan sus limites reales con `1CA670`. Antes de ejecutar
el `1384C0` anidado se escribe count1 en el tile circular actual, evitando
redescubrirlo en el rectangulo. El retorno solo cuenta los descubrimientos
del bucle circular; la estadistica y las colas si incluyen los adicionales
del rectangulo. La metadata prestada del contexto proviene del productor
real; si falta en una ruta que la necesita se diagnostica, sin regiones
vacias inventadas. El jugador actual NULL es skip de alianza original en
esta entrada, no en las rectangulares.

Coinciden 586 estados completos de counts/tail, tiles, palabras, estadisticas,
jugadores/mundo, las cuatro colas, AI y regiones, con cuerpos reales de los
dos metodos virtuales, AI/grid, productor de metadata, consultas y exploracion
anidada. Solo se sustituyen asignacion/memoria. Incluye todos los bytes,
flags completos, AI/jugador actual realmente ausentes, enlaces y tags
ordinarios/especiales, limites de regiones sin recortar, ambas tablas y
radios0..20/cap21, geometria completa48x48 y wrap. Hay regresiones nativas
que observan dos notificaciones reales de AI para FF y una para count0,
sin marcar como AI los tiles unicamente explorados por el rectangulo.
Errores de metadata/callback ausentes son explicitos; los cambios anteriores
pueden quedar aplicados. Native/ASan/UBSan/HAL/SH-4 y todos los diferenciales
anteriores correctos. La nueva referencia de regiones y el slot de callgate
se reflejan tambien en los layouts ctypes del checker.

La cadena de alta de vision de objetos `268A60`, la de edificios `26D960`
y el dispatcher `368A70` estan completas. Usan al jugador explicito,
no necesariamente self->owner, las conversiones SDK reales y el mismo
epsilon0.01f, LOS, excepcion master112 y low-byte de rectangulo que la
retirada. Devuelven el numero real de nuevos descubrimientos, con0 en
skips, no un estado de exito1. La geometria comun y el override se
comparten privadamente con la retirada para no duplicar conversiones.

Se conserva una asimetria importante comprobada en el MIPS completo:
sin flag0x4000, `26D960` fuerza rectangulo1 independientemente del
argumento. Si tiene ese flag conserva el rectangulo recibido y, con
paridad convertida par, fuerza modo circular1. `26DA20` no fuerza
rectangulo sin flag. Copiar el override de retirada para el alta habria
cambiado el comportamiento original.

Coinciden 177 snapshots completos de retorno, objeto/master, jugador/mundo,
counts/tiles/palabras, colas, AI y regiones, con todos los callees reales:
SDK/flags, ambas formas, metodos virtuales, consultas y exploracion anidada.
Cubren jugador explicito distinto del owner, ambas paridades, tipos79/80/255,
master112, flags completos, NaN/Inf y los skips/rangos limites. Las pruebas
nativas observan tambien la ausencia de AI en la ruta rectangular forzada.
Se mantienen correctos los1671 estados anteriores de retirada tras compartir
geometria; Native/ASan/UBSan/HAL/SH-4 y diferencial combinado fresco correctos.
No se instala aun el vtF4 de una clase incompleta ni un movimiento parcial.

El plano de palabras y el gate antes globales se toman del contexto
compartido de registro/mapa; pertenecen al llamador, no a cada jugador.
Owner, mapa, tiles, plano y contexto deben seguir vivos y estables en forma.
Se diagnostican vistas/mapas/planos ausentes y coordenadas invalidas.
No se construye con esto un mundo/jugador; siguen pendientes la integracion
completa de vision compartida entre aliados y el movimiento. No se instalan
callbacks de exito para simularlos.

El plano de obstrucciones tiene sus propias actualizaciones completas
`1EE5A0`/`1EE660` y el enlace `1EE700`. La vista nativa presta las filas
originales de `manager+12B438` como almacenamiento contiguo, con dimensiones
reales y bounds de buffer. NO es el plano compartido de visibilidad.
El alta conserva el byte bajo de cada palabra y sustituye los otros24 bits
por `((category<<8)&0x3F00)|0x4000|(player<<16)`. Solo category exactamente5,
no un alias por byte o mascara, agrega0x8000. La baja deja solo el byte bajo.
Los limites son inclusivos, sin ordenar ni recortar.

Ambas entradas llaman una vez al callback original despues de los writes,
incluso sin casillas escritas. Su ABI conserva los cuatro limites en
a1/a2/a3/t0, aunque el sitio jalr solo recargue a0 con el contexto.
La referencia real `1D7E70` los reenvia a `1D7DD0` y despues a `1D2320`;
un callback nativo de solo un argumento perderia la invalidacion correcta.
El enlace permite contexto NULL independientemente del puntero de funcion.
La vista no instala un invalidator vacio en lugar del path manager pendiente.
El callback nativo tiene resultado explicito de error: si falla, se
diagnostica y se conservan los writes anteriores, sin rollback inventado.

Coinciden 912 snapshots de retorno, vista, palabras y cola reservada,
filas, contexto y traza de argumentos del callback, mas912 snapshots
completos del enlace. Incluyen categorias/bytes0..255, categoria5 frente
a0x105/0x10005, players signed32 y truncado, bounds invertidos/vacios y
signed-limit que terminan, y200x200 sin recorte. Se ejecutan los callees
reales `1ECFC0` y `1D7E70 -> 1D7DD0` con lista genuinamente vacia o
contexto NULL; la traza observa su entrada sin reemplazar instrucciones.
Eso no verifica la reconstruccion de paths de una lista no vacia.
Native/ASan/UBSan/HAL/SH-4 y diferencial combinado fresco correctos.

Los cuerpos1EE540/1EE850/1EE8C0/1EE8F0 y1F0290 tambien estan portados.
El primero usa la tabla original392070 sobre exactamente32 costes; la
puerta `!(cost<=0)` incluye los unordered, no se sustituye por `cost>0`.
1EE850 valida puntero/count para habilitar, guarda solo el byte del flag,
pero conserva puntero/count si el flag completo es256 aunque su byte sea0.
1EE8C0 enlaza el colector de resultados, su contador y capacidad:
manager+12B590/+594 son punteros nativos reales, NO palabras escalares.
El radio y su modo conservan los bits float32/low8 de1EE8F0.
1F0290 devuelve0 al estar lleno ANTES de leer lista, record o punto;
al insertar guarda record, su id y ambos floats, despues incrementa el
contador. El backing y los contadores son prestados, no memoria poseida.
Coinciden2185 casos completos sin hooks:400 vectores de costes,
184 estados y1601 inserciones/omisiones con limites, ids signed32,
NaN/Inf/ceros signed y guardas. Los offsets/tamanos host salen de un
bridge C, sin copiar el ABI del colector a mano; en SH4 el hit ocupa16 bytes.
Pasan las pruebas nativas/ASan/UBSan y compilacion SH4 estricta, junto
a la integracion campaign/tecnologias/HAL y generacion del CDI. No se
certifican flags FPU EE.

La consulta1EF900 y sus escaneos de celda1EFF50/1F1520 estan portados
con el recorrido original: nivel inicial por lookup XOR, padres hasta0
y niveles mas finos en orden row-major. Conservan orden y duplicados,
flags10/20/40, limites firmados y punto frente a segmento. Capacidad0
no produce una salida temprana inventada: celdas vacias pueden terminar0,
pero una celda no vacia puede activar la rama de lleno sin leer records.

Se portan completos1EF400/1EF450/1F0330/1F0530/1F0620/1F0E00.
El kind5 usa el rectangulo geometry4..7, no una interseccion circular
inventada. Los cuatro bordes se prueban aunque ya haya hit; el detalle
usa la diagonal original del record, no el borde que acaba de probarse.
El productor de bordes puede escribir su primer resultado con cap<=0,
por lo que el backing fisico se declara aparte del limite logico.
Banco geometrico y cuatro records de borde son referencias prestadas:
los managers deben usar el MISMO banco global, no copias privadas.
La fabrica de vista no inventa la reserva de esos records ni construye mundo.

1DD7E0 ejecuta los cuerpos reales de costes, radio, exclusion y consulta.
Usa `(mask ^ FF) & tile`, guarda el id signed16 en workspace compartido
persistente, consulta punto con cap25/player-2 y desactiva/borra el radio
al terminar. El filtro y su puntero permanecen instalados; no se deja un
puntero a un local ni se restauran efectos que el original conserva.
Un error nativo conserva las mutaciones anteriores, incluido radio activo
si la consulta falla antes de su desactivacion original.
1DD980 comparte esa cadena, pero instala la lista prestada si el puntero
no es NULL y su longitud full-word es positiva. En otro caso escribe el
id propio en el global DIFERENTE gp-7548; no pisa gp-7550 de1DD7E0.
Ambos ids viven en el workspace persistente. Las listas no se copian:
su alias con el contador conserva las lecturas posteriores a su reset.

La virtual de edificio271500 no se sustituye por el cero base13B6F0:
comprueba clase39, short1A2!=-1, flag2000 y AMBAS virtuales de alianza,
releyendo propietario/mundo despues de la primera. El ELF confirma
202B90 en vt24 de las tablas4D9C60/4DDC90/4DDE20. Ese cuerpo comprueba
primero igualdad con el numero full-word propio, luego player>0/rango y
el byte0 de la filaBD8; NO usa los flags de vision compartida deC00.
Las dependencias virtuales ausentes se diagnostican; ninguna clase
incompleta recibe una tabla por defecto.

Coinciden8300 casos geometricos y1640 composiciones completas adicionales:
consultas jerarquicas/celdas,157 de1DD7E0,208 de1DD980,432 de202B90 y256 de271500,
incluidas composiciones con los dos filtros reales y cap25 exacta.
No hay hooks de motor; offsets/tamanos host salen del bridge C y los
punteros se normalizan por identidad, nunca se truncan. Pasan Native,
ASan/UBSan y compilacion SH4 estricta. El interprete extiende MSUB.S
fn29 probado en el ELF, pero sigue siendo un modelo IEEE float32:
no certifica excepciones/NaN/Inf de la FPU EE. No instala mundo/clases,
callers de partida ni ordenes. Integracion general Native/san/SH4/all/disc
correcta;57152 sectores y los tres payloads del CDI verificados completos.
La imagen mide134925975 bytes y el boot442436. Los entrypoints de consultas
y copias sin callers de partida no estan retenidos; el banco de comandos
y su enlace de datos si se incorporan al boot. No hay validacion jugable nueva.

2699A0 queda expuesto como servicio de perimetro, sin instalar clases:
mantiene50 intentos, conversiones/rounding separados, epsilon0.01 del ELF,
escritura fija antes del segundo RNG y lado4 para RNG32767 sin modificar
outputs. Acepta outputs aliasados y conserva sus ultimos valores aun agotado.
Relee outputs para Master vt3C y despues Object vt12C, con height_object=self
y los flags originales. Nunca sustituye el placement TRIBE por1C7860.
El verdadero base14AEF0 devuelve siempre0;1DD7E0 es la variante de movimiento.
Native-1 se propaga como error, no como exito de la segunda virtual.

Coinciden312 composiciones completas del flujo MIPS, sin hooks de motor
ni SDK:81 exitos/231 agotamientos. Se contrastan retorno, bits de ambos
outputs, continuacion RNG, scratch count/id y size_z; no es una comparacion
de toda la memoria. Incluyen cache regional precargada, adyacencia dirigida
no simetrica, region257, alias, lados/bordes, radios0/negativos e id59.
Las consultas positivas usan jerarquia vacia; obstaculos y cache miss se
verifican en las suites de sus cuerpos, no se atribuyen a estos312 casos.
Pasan Native/ASan/UBSan, compilacion SH4 estricta y campaign Native/san/all.
Otros18780 casos contrastan geometria, alias, continuacion RNG y bordes,
con Master vt3C/Object vt12C apuntando a las hojas originales14AEF0/13B520.
No hay hooks ni comprobaciones regionales en esta segunda matriz.

2697B0 reproduce los tres stores x/y/z sin actualizar tiles.2697C0 usa
268500/268530/268590 reales, indices inversos y una pila comun de centros
de profundidad maxima29; el fallo desapila, y profundidad0 omite los
miembros restantes. Cada exito copia primero xyz de self, llama vtE8 y
vt44, consulta vt164 dos veces si no es NULL y escribe f154/f158 del estado
referenciado por el slot. El contador devuelto se estrecha a byte.
Las vistas de placement se resuelven por identidad del master real del
miembro; no hay fallback1C7860 para clases TRIBE. El scratch x/y original,
sin inicializar en la pila, es almacenamiento explicito del caller que
persiste entre miembros. No se atribuye al original un valor inicial cero.
Los accesores1392B0_behavior/144D00_behavior tipan las mismas hojas
1392B0/144D00 como slots de comportamiento; no instalan vtables.

Coinciden2400 composiciones MIPS, hasta34 miembros, retorno, bits de
posiciones/destinos, scratch y continuacion RNG. Se cruza el limite29,
se prueban miembros adjuntos a su vez, pila agotada y slots NULL/noNULL.
Sin hooks; E8 alterna la hoja ELF14AEF0 con268940->2689C0 reales, comparando
tambien todos los enlaces padre/hermanos.44 sigue ligado a14AEF0, no a una
implementacion de movimiento de clase. La prueba nativa verifica orden/argumentos
de las llamadas, destinos y errores sin rollback. Pasan Native/ASan/UBSan,
SH4 estricto y campaign/technology/tribe/HAL/all/disc. CDI regenerado y
verificado sector a sector y archivos completos; boot442436 bytes sin
cambio, helpers sin caller eliminados por GC. No hay validacion jugable.

276080 extiende detach para TRIBE: guarda el padre original, llama parent
vtF0 y relee f1C. Si ya no es el mismo y master.type del padre es80,
invoca parent vtF8 con el owner ACTUAL de self, rectangle0/range5/mode0.
Solo despues vuelve a comparar f1C antes de limpiar f118; el callback
puede haberlo reattached. Native1/-1 explicito conserva mutaciones previas.
3024 composiciones sin hooks comparan todos los enlaces y f118: padre
NULL/presente, tipos0/70/79/80/81/255, lista0..6, indice0..5, miembro
ausente y flags0/7/255. Parent vtF0 es2689C0 real o la hoja14AEF0; vtF8
es14AEF0 en el diferencial, no se atribuye vision real a estos casos.
Native/ASan/UBSan prueban argumentos, reattachment, fallo del callback y
binding ausente. SH4 estricto pasa. No se instala ninguna vtable/clase.

La cadena de reserva366AA0/366B70/366C30 que necesita13A0A0 tambien queda
portada: escanea1000 registros originales de136 bytes por el byte+40,
reserva el primero exactamente cero y preserva todos los demas campos.
366AA0 devuelve indice/-1;366B70 lo convierte a puntero/NULL y366C30
es una verdadera cola de salto a366B70, no otra fabrica de clase.
741 comparaciones contra los cuerpos MIPS sin hooks comprueban todos los
flags, retorno normalizado y que cada byte original modificado sea solo
el flag elegido. Hay casos de agotamiento, slot999, flags negativos como
byte signed y multiples huecos. La reutilizacion despues de366AF0 y
retencion de campos obsoletos se prueban nativas.
Native/ASan/UBSan y compilacion SH4 estricta pasan. Ademas, los setters
147180/1471B0/14BD90 coinciden con30000 casos MIPS. La inicializacion
13B740/13BA60/13BAD0, ordenes34FA60/34FB10, consulta1397E0,
reserva de nodos138AE0, cola139430/13A9D0 y orden13A0A0/279430
coinciden en6000 casos de setup y3000 casos de ordenes MIPS. Pasan
Native/ASan/UBSan y SH4. El diferencial utiliza la vtable base de
accion: no certifica la reutilizacion de ordenes de la vtable pooled.
Faltan sus despachadores completos y el caller de partida. El CDI de esa etapa
verifica sectores y ficheros, pero 1ST_READ.BIN conserva el mismo SHA-256
que la compilacion anterior: no hay efecto jugable nuevo en el boot.

El despacho pooled vt+5C346830 ya reproduce todas sus ramas originales,
incluidos tipos desconocidos/no-op.34A500 limpia owner.fF8 solo al cambiar
de target antes de13BF50.3535E0/361270 consultan347BD0 si cambia target
y f54!=0, decrementan f119 modulo256 del resultado y limpian f54.
353560/3611F0 validan target_id contra game+404, no contra el mundo del
owner: devuelvenNULL para referencias stale y, solo para type80,
redireccionan por f130 cuando existe.35C6D0 resetea f64/f74 y escribe
-1.0 en f6C/f70 despues de13BF50. Los cuerpos identicos comparten
implementacion nativa; las entradas conservan sus nombres originales.
69632 comparaciones MIPS sin hooks cubren todos los65536 tipos signed16,
mundos owner/global distintos, referencias stale, alias y redirects.
Pasan Native/ASan/UBSan, SH4 estricto,1264 composiciones de cola y las
regresiones30000/6000/3000 de behavior/setup/ordenes. El campo f130
conserva su layout nativo previo y ahora tiene tipo ps2_object_t*.
El estado de accion agrega solo el payload derivado observado; el
verificador ctypes se actualiza y recompila contra el layout vigente.
No se instala la clase pooled: siguen faltando los despachadores completos
vt+24/30/64/68 y gameplay.

La consulta1397E0 preserva ahora a1 y f12/f13/f14: vt+38 recibe target
y x/y/z entrantes.13A0A0 reutiliza la orden cuando esa virtual devuelve
no-cero, sin reservar accion/nodo ni incrementar fC5. Se cierra3473D0
con sus13 handlers directos, incluidos no-op originales y la diferencia
de retorno de35D5D0/35ED10. Las consultas type80 redireccionan solo la
clasificacion por f130 y pasan el objeto entrante a las virtuales de
objetivo, a diferencia de los resolvers contra el mundo global.

13BE10/13BE90 liberan objetivos retirados;139370 ejecuta vt+30 de la
cabeza, vuelve a leerla, ejecuta vt+2C de las siguientes y retira la
cabeza actual solo si el byte guardado del primer retorno es1.
34FC50/34FD10/34FBD0 conservan distancia/speed, estados byte y la parada
real de movimiento1E02D0 via1DFEF0/1DFF80/1DEB30 y26A420. El payload
f30 usa una union word/puntero de comando:13BA60 limpia todo el puntero
nativo, incluidos sus bits altos en LP64. Las ABI de begin/query y de
las vistas/metodos se propagan a callers y fixtures.

76288 casos MIPS sin hooks, en6 shards sin nice, cubren28 entradas,
todos los65536 tipos signed16 y ramas de targets, estados y pools.
Los fixtures prestan virtuales reales RGE y metodos de movimiento
derivados; no instalan clases. Pasan Native/ASan/UBSan, SH4 estricto,
el build Dreamcast y las regresiones1264/30000/6000/3000 con bibliotecas
recompiladas contra el layout actual. Faltan34FDC0 y sus servicios,
los despachadores pooled restantes, las clases y su caller de partida.

350440 compara distancia<=f44:2690D0 entre footprints con target o269190
del punto al footprint del owner sin target.269190 ignora z y conserva
NaN, el clamp de margenes negativos y los dos productos float32 separados
antes de suma/sqrt. Se comparte ese ultimo calculo con2690E0 sin FMA.
8192 comparaciones MIPS sin hooks en6 shards cubren4096 casos de350440 y
4096 de34FC50 despues de la extraccion. Pasan Native/ASan/UBSan, SH4
estricto y el build Dreamcast. No ejecutan1E0500 ni certifican gameplay.

La representacion nativa de C8 es comun: los aliases de query referencian
ps2_behavior_slot_t y ps2_behavior_state_t, no structs independientes de
un puntero/tres shorts.1392B0 reutiliza1392B0_behavior;1471A0/C0/D0 leen
f44[2]/[3]/[4]. El repro de composicion1471B0/14BD90->1392B0/144D20
fallaba con la vista reducida y pasa ahora, incluidos cambios de orden.
TRIBE/registro/acciones, sanitizers y build integrado pasan. La ABI de
objetos y las firmas del getter de comportamiento no cambian; no se
construye ni instala una clase original nueva.
La liberacion derivada196500 incluye una notificacion vt+168 y no se
reemplaza por269060. No hay validacion de animacion ni gameplay original.

Los auxiliares147170/1471A0/C0/D0 comparten ahora la representacion de
comportamiento: leen f44[0]/[2]/[3]/[4] como signed16.151220 consulta f164,
151410 prueba su bit2 y151450 libera el nodo por1FC810 antes de limpiar
f164/f168.274432 comparaciones MIPS sin hooks cubren65536 valores por
getter y4096 por predicado/liberacion, en6 procesos a prioridad normal.
El diferencial de release usa nodos sin payload de heap; los payloads
reales y la conservacion de referencias ante error nativo se prueban
con Native/ASan/UBSan. Tambien pasan SH4 estricto y el build integrado.

1DF530..1DF960 se traduce completo con una vista prestada del mundo,
scratch global y servicio real de clase vt+1E8.1DEDA0 conserva su
dispatch a vt+1EC/1DED60; no se altera el layout de objeto/vtable.
Los helpers1FD4E0/540/630,1FCF40/FD0,1FD030,1FDA20 y315110 mantienen
crecimiento4-luego8, counts/capacidades signed-byte, referencias,
transferencia de hijo/payload y escrituras ordenadas con aliasing.
La solicitud conserva la reutilizacion B8 kind2, f25 y la omision de
origen/destino cuando node_id!=-1; compara distancia sqrt con1.0e-7f.
El diferencial completo pasa12288/12288 comparaciones en6 shards:
3072 de1DF530 y9216 de los nueve auxiliares. El repro de f88 detecto
1548 diferencias antes de conservar sus words x/y/z en orden fisico;
la repeticion elimina todas ellas.117AF8 y los constructores/destructores
de array se ejecutan originales; solo malloc100730/free100670 son
fronteras SDK sustituidas. No hay hooks de motor, pero tampoco se
anuncia cero hooks totales para ese fixture.

Los prerrequisitos de1E0500 incluyen ahora1FD040/070/770/830.
1FD040 libera hijo/nodo mediante1FCD90 y despues fija f26=6.
1FD070 propaga bit2/enable1 por toda la cadena hija, incluso al limpiar
bit2 en el padre; el diferencial detecto y corrigio la propagacion
incorrecta de bit1.1FD770 suma longitudes3D con count signed-byte y
scratch compartido, conservando los productos float32 separados y el
orden de las escrituras con aliasing.1FD830 conserva el avance,
ping-pong, commit==1 y wrap signed32.34944 comparaciones MIPS sin
hooks pasan en6 shards:16384 por flags e indices,2048 de longitud y
128 de reset con listas/pools reales. Pasan Native/ASan/UBSan, SH4
estricto y build integrado tras ambas correcciones.
26AC40 conserva los modos de footprint/velocidad y las comparaciones
con cero y NaN;1DAA60 consulta el word f20 de cadena con indices0..31
y no accede al word para indices invalidos.6144 comparaciones MIPS
sin hooks pasan (4096 y2048), con los cuerpos reales1DEA80/2796A0
y3675D0. Tambien pasan Native/ASan/UBSan, SH4 estricto y build.
Estas rutinas no son A*, no implementan1E0500,
ni instalan una clase ni un caller jugable.

1FCE00 devuelve el f0C del ultimo HIJO, o-1 sin hijos, ignorando el
f0C del padre.1FCE60 tambien excluye el padre y devuelveNULL sin hijos.
1FCE30, en cambio, devuelve el node de la cadena terminal incluyendo
al padre sin hijos; no vuelve a un node anterior si el terminal esNULL.
1FCE90 consulta el ultimo node o su f0C mediante el3334A0 del mundo
real del juego, SIN adjuntarlo ni incrementar referencias. Compara
f10 contra (signed-byte node+20)-1, no contra capacity ni un count unsigned.

1FCF10 recorre los hijos pero devuelve el byte signed f27 del PADRE.
Solo commit full-word==1 decrementa ese byte, con wrap, y el retorno
es su valor anterior. El f1C de cadena sigue siendo un word de bits
float para el countdown de1E0500; no se convierte numericamente a float.
3334A0 recorre la lista circular con sentinel prestado y conserva el primer
ID completo que coincide. ID-1 retornaNULL sin acceso al mundo y world.count
no limita el recorrido.333EB0 devuelve los bits de world+AC. El
inicializador nativo1FD400 se comparte con1FC6C0, conservando ambos
cuerpos originales equivalentes sin afirmar una llamada MIPS inexistente.
La inicializacion no libera payloads previos: exige storage fresco/liberado.

9216 snapshots de125 words pasan en6 shards,1024 por cada uno de los
nueve cuerpos, sin hooks de motor ni SDK. Incluyen4 cadenas y4 nodos
visibles, sentinel/lista, todos sus fields normalizados, guards de payload
y bitmap completo de960 bits; el allocator se fuerza a esos cuatro slots.
El maximo medido son159 instrucciones. Pasan Native/ASan/UBSan,
SH4 estricto y build integrado. No se certifican cadenas ciclicas, un
constructor de mundo/clase completo,1E0500/34FDC0 ni gameplay.

1FD480 ejecuta el destructor completo: NULL no accede a storage;
un nodo presente libera siempre sus payloads mediante1FDFC0 y solo
libera el propio nodo cuando el signed low16 de flags es positivo.
Por eso-32769 y65537 borran, pero32768,65535 y65536 no. El modo
positivo exige un nodo independiente propiedad de malloc; stack,
globales y nodos pooled solo admiten flags no borradores. El retorno
nativo es estado operativo, no el puntero original ya liberado.

El callee de1FC810 es1FDFC0 DIRECTAMENTE, no1FD480: primero limpia el
bit del pool y despues libera vector/extra sin liberar el nodo pooled.
Un slot ya libre conserva payloads y bitmap.1FDFC0 conserva las dos
rutas SDK:1002A0 libera el raw array-cookie vectorial con destructorNULL;
100630 libera el extra por100670. Sus cuatro bytes de count/capacidad
se limpian en el orden original, sin deducir la asignacion de capacity.

4096 snapshots contrabalanceados de81 words pasan en6 shards,2048
por1FD480 y2048 por1FC810, con204 borrados de nodos heap. Los primeros56
casos cruzan14 flags con NULL/stack/heap/pool; los modos positivos de
storage prestado se restringen al contrato legal. Se comparan nodo,
8 vectores,8 words extra, liveness de las3 asignaciones, orden de
frees con el bit del bitmap EN CADA EVENTO y los960 bits completos.
El nodo heap se captura antes de liberarlo, sin lecturas posteriores
a free. Los cuerpos de1FDFC0/1002A0/100630 y los dos wrappers son reales;
solo100670 es hook SDK local al objeto de verificacion, sin interponer
libc globalmente. El maximo medido son7766 instrucciones. Pasan
Native/ASan/UBSan, SH4 estricto y build integrado. No completa1E0500.

1E2790 queda completo desde1E2790 hasta su epilogo1E2C88,319 words.
Recorre938FD0 con el contador signed gp-7574 y resuelve el id signed16
del objeto de cada record en el mundo del OWNER por332E60, no usando
el puntero del record como objeto final. Luego aplica1DBE50 y el
vt114 real: solo velocidades ordered<=0 entran. El lookup332E60
conserva ahora su guard negativo ANTES de acceder al registro.

Calcula la bbox del candidato y del objeto vivo, pero solo indices>0
usan el prefiltrado de solape. La direccion se obtiene por315110
usando las tres coordenadas cacheadas+90/+94/+98 y el scratch global
E4A088. Longitud estrictamente menor que los bits33D6BF95 copia la
posicion cacheada al punto incluso con retorno0. Para el resto llama
dos veces a vt220, con outputs locales DISTINTOS y nueva lectura de
vtable en cada llamada. Reutiliza el13B360 ya existente en TRIBE:
su tipo/prototipo comun y el dispatch viven en ps2_object.h; no se
duplica ni se instala como sustituto de otra clase.

Los pesos y comparaciones ordered conservan las ramas diferentes
en equality/NaN. El contador entero aumenta antes de ajustar la
fraccion; no es un booleano. Salvo el retorno temprano de longitud
pequena, el punto se escribe solo al final si hubo ajustes. El clipping
con fraccion positiva conserva la altura; las fracciones no positivas
copian el vector cacheado completo. Puede dejar efectos previos en el
scratch si falta una vista/virtual posterior, sin rollback ficticio.

4096 snapshots de229 words pasan en6 shards, con648 candidatos
ajustados y2048 aliases reales punto/scratch. Se comparan retorno,
punto/scratch bit a bit, campos consultados de8 objetos/9 masters/8
graficos, identidades/vtables, los28 punteros de records y sus objetos,
8 slots del lookup del mundo, capacity y guards. Las tablas ELF
4D7230/4DC2D0 ejecutan332E60/1DBE50/1DEA80/2796A0/13B360/315110
reales, sin hooks de motor ni SDK. Hay3362 llamadas reales a13B360;
el mayor contador de ajustes es15 y el maximo medido7568 instrucciones.
La geometria aritmetica es finita; los NaN raw de velocidad/grafico
cubren saltos reales, no excepciones FPU EE. Pasan Native/ASan/UBSan,
SH4 estricto, build y regresiones de los consumidores TRIBE. No
certifica una clase/mundo completo,1E0500/34FDC0 ni gameplay.

El marcado jerarquico de navegacion1D3310/1D3440/1D3C70/1D3EB0/1D40E0
queda completo:558 words confrontados con el ELF, sin copiar las ramas
host incorrectas de la referencia. Se amplia el ps2_path_grid_view_t
ya usado por1D7BF0/1D7BB0, manteniendo sus costes e identidad del cache.
Sus cuatro niveles de columnas y celdas de dos bytes son prestados,
con backing fisico separado de width/height+E4/+E8. Los ultimos indices
+EC/+F0 se conservan como campos independientes; no se recomputan.

1D3310 ordena endpoints signed, clampa solamente minimos negativos,
usa+EC/+F0 para los maximos que exceden limites y escribe los bounds
compartidos+F4/+F8/+FC/+100 antes del recorrido inclusivo de nivel3.
1D3440 accede a la celda ANTES del filtro de bounds; en hojas con
byte1 bit20 cambia bit20 de BYTE0. Recurre TL/TR/BR/BL. Una consulta
rectangular vacia aun escribe bounds y no necesita backing de niveles.

1D3C70 suma radius+extent en ese orden, usa123350 real para bounds
y centro+104/+108, y acumula CAMBIOS reales de1D3EB0. Este filtra bounds
ANTES de la celda, recurre TL/TR/BL/BR y cambia bit10 de BYTE1 solamente
si1D40E0 pasa y ese bit cambia. Si no cambia ninguno,1D3C70 busca la
primera hoja del centro de nivel3 a0 y cambia su bit, aunque todos
los tiles base sean cero, la bbox sea vacia o otras hojas elegibles
ya estuvieran marcadas. No se inventa un clamp del centro al backing.

1D40E0 conserva low5 de shifts, wrap32, radio+0.5 y centro-0.5. Recorre
tiles de byte0 nozero, obtiene margenes respecto a extent con
comparaciones ordered, y compara sqrt(dx*dx+dy*dy)<=radio de forma
inclusiva. La rama host de referencia omite sqrt y es incorrecta.
Los tres cuerpos void originales no tienen un v0 booleano util:
el estado operativo nativo NO se compara con ese residuo. Se comparan
los counts de1D3EB0 y el booleano real de1D40E0. Errores de backing se
diagnostican al acceder y conservan las escrituras anteriores.

6144 casos pasan en seis procesos con9216 snapshots de881 words,
incluidos los cuatro estados intermedios de1024 composiciones de
marcado/desmarcado rectangular y por radio. Se comparan los cuatro
niveles completos, guards de60 columnas, bounds/centro, dimensiones,
limites almacenados, punteros y costes cacheados raw. Hay3293 snapshots
con cambios y51208 bits cambiados;474 tests geometricos positivos y
269 consultas recursivas con count positivo, incluido64, no un booleano.
Los originales ejecutan18432 conversiones123350 y20190 sqrt; no hay
hooks de motor ni SDK. La mayor composicion consume422418 instrucciones.
Pasan Native/ASan/UBSan, SH4 estricto y build integrado. El modelo es
IEEE float32, no excepciones FPU EE. No instala el constructor/grafo,
la busqueda completa1D2DE0,1E0500/34FDC0 ni una partida original jugable.

Se completan tambien los cuatro cuerpos1D42A0/1D4330/1D4C20/1D4E00
(247 words), con un ps2_path_search_node_t distinto del nodo de polyline.
Mantiene cell prestada, x/y/level, start_x/start_y ENTEROS, total/cost
float, next/parent y direction byte. En32bit ocupa44 bytes; no se
aplican offsets del ELF a punteros host. El grid usa su free_nodes
original+80, sin otro cache ni pool paralelo.

1D42A0 hace push frontal con flag full-word nozero, o inserta por
total<new_total ordered; igualdad/NaN insertan antes del actual.
La insercion al final conserva next stale y requiere una lista
aciclica de entrada.1D4330 primero separa el nodo de free_nodes o
asigna heap, escribe campos tempranos y solo despues consulta cell
y confirma start_x/start_y/next. El tail+29..2B no se inicializa.
El output de ownership es independiente: conserva el nodo publicado
y los cambios del free-head ante un error tardio de backing, para
que el caller pueda recuperarlo. No se pierde el malloc en un error.

1D4E00 bloquea byte0 ZERO o byte1 low nibbleF: la rama host de
referencia estaba invertida. El coste suma max(target-child,0) por
eje con wrap32, no Manhattan absoluto. Los resultados negativos
originales se separan del status nativo.1D4C20 evalua TL/BL/TR/BR,
elige el primer coste no negativo estrictamente menor que99999
y aun desciende por top-left si ninguno califica. Level0 escribe
x y luego relee y; niveles nozero cachean ambas coordenadas y los
negativos no necesitan grid. Los aliases y escrituras parciales
se preservan, sin un fallo/clamp inventado cuando no hay hijo elegible.

6144 casos pasan en seis procesos con13312 snapshots de1013 words,
incluidos todos los estados de tres constructor/insercion y el
descenso final. Hay4096 llamadas a cada insercion/constructor,
3072 descensos y18176 costes de hijo, con hasta916 instrucciones
por composicion y1790 nodos heap originales. Se comparan campos,
tails reciclados, listas/identidades, limites/bounds/centro, costes
raw, los cuatro niveles, guards y aliases en3072 snapshots.
Solo el SDK100850 suministra records PS2 de44 bytes; no hay hooks
de motor ni interposicion de libc, y el nativo usa malloc real.
El tail indeterminado de heap fresco se excluye sin leerlo.
Los v0 residuales void no se confunden con status operativo.
Pasan Native/ASan/UBSan, SH4 estricto y build; tras el header
ampliado la regresion completa de mascaras conserva6144/9216 PASS.
No certifica la busqueda completa, el owner/mundo ni gameplay.

Se completan1D4440 (284 words) y1D48B0 (220), no sus fallbacks host
simplificados. Ambos eligen las coordenadas del nodo/parent de menor
level, con tie favorable al nodo actual.1D4440 recibe tambien previous
y target x/y: su prototype host de cuatro argumentos era incompleto.
Proyecta la linea mediante deltas/productos low32 y division signed
truncada; INT32_MIN/-1 conserva INT32_MIN. Sus ramas de margen/denominador
zero omiten la proyeccion. Busca el bit de direction en byte0, con
scan ascendente/descendente fuera del intervalo o nearest dentro.
Un miss deja la coordenada variable en-1 aun retornando1; solamente
la rama horizontal clampa maximos con+EC/+F0, no la vertical.

1D48B0 escribe midpoint/borde antes de buscar y conserva el midpoint
cuando no hay hit. Busca hacia delante y luego hasta una distancia
ESTRICTAMENTE menor hacia atras: los empates favorecen delante.
1D4B90 fija la columna del recorrido vertical trasero a Y inicial,
no a output X; se preserva ese comportamiento del ELF. Despues
clampa solo por arriba ambos outputs con los limites almacenados.
Los stores/rereads de node.x/y y los limites sobreviven aliases,
incluidos outputs compartidos. ParentNULL retorna0 sin grid/outputs.
Los errores nativos conservan stores anteriores y se diagnostican
al acceso, sin leer guards/columnas vecinas como backing valido.

3072 casos y5120 snapshots de1013 words pasan en6 procesos, con
2048 llamadas a cada selector y1024 composiciones que capturan
1D48B0,1D4440 y1D4C20 en tres estados separados. Se confrontan los
504 words y los148 de descenso/coste con el ELF. Hay979 proyecciones
enteras,248 hits traseros y11 divisiones INT32_MIN/-1; el maximo es
1570 instrucciones por composicion. No hay hooks de motor/SDK.
El generador inicial permitia filas negativas y limites usados como
outputs fuera de32 columnas: sus fallos quedan conservados, y la
bateria final usa backing fisico valido sin modificar produccion.
Pasan Native/ASan/UBSan, SH4 estricto/build y la regresion completa
de nodos6144/13312. Esta tanda no certifica la ruta1D2DE0,
el integrador/owner/mundo ni gameplay.

Se completan1D35C0 (173 words) y el cuerpo real1D3880 (249, frameC0)
extraido del ELF: el search_step de referencia solo contenia un stub
de un bit. Reutilizan los nodos/constructor y listas verificados; el
grid prestado expone las heads open/closed y best-node/distancia reales,
sin aplicar offsets PS2 a punteros host ni construir otro cache.
La expansion comprueba direction low8 antes de leer parent, rechaza
hojas cerradas pero no duplicados abiertos, y conserva el orden TL/TR/
BL/BR de hijos de borde y el ascenso cuando no hay leaf/split.
El shortcut perpendicular requiere abuelo y parent.f29 zero; usa su
coste multiplicado por1.1 y coordenadas iniciales, sin sustituir el parent
real. Cada hoja nueva escribe f29, pero el inicio fresco no lo lee.
La busqueda conserva el retorno temprano de goal, la suma de10 aun
cuando ya estaba abierto, el skip de nodos cerrados, best ordenado y
vecinos left/right/up/down. No limpia ni recicla automaticamente.
Los errores nativos diagnostican y conservan listas/stores; un error
de constructor publica el nodo separado para recuperar ownership.

4096 casos pasan en seis procesos con6894 snapshots de1938 words.
Se comparan96 records prestados completos (88 libres), las tres listas/best,
flags de los cuatro niveles,60 columnas y guards, bounds/centro y
estados intermedios de expansion repetida y aristas/destino. Hay5499
constructores,12065 expansiones,2048 busquedas y887 composiciones
con1D48B0/1D4C20;140 shortcuts,1753 splits,1551 ascensos,1399 duplicados
abiertos y386 skips cerrados. El maximo son41991 instrucciones.
Las9019 conversiones122690/1228E8 de cada tipo se ejecutan completas
desde el ELF: el interprete derivado añade el DSRL64 observado en121D24.
No hay hooks de motor ni SDK; el pool libre de88 records no se agota.
Otros266 enteros verifican la conversion SDK double/float32 y sus
empates de redondeo. El peso3F8CCCCD tambien procede del ELF.
Se certifica sqrt solo para sumas cuadradas wrapped no negativas;
no se certifican payloads/excepciones EE ni heap fresco de busqueda.
Pasan Native/ASan/UBSan, SH4 estricto y build, junto a AST/compilacion
del verificador en Python3.9 y regresiones dirigidas de nodos192/416,
aristas96/160 y mascaras192/288 tras relinkar sus bridges.
Esta tanda no certifica la construccion del grid, owner/mundo/tick
ni gameplay original.

Se completa1D2DE0 (331 words, frameF0), sin el fallback de un owner
inventado. Recibe el grid/nodo de polyline reales y rectangles prestados;
la entrada a2 no usada del original se omite en la API typed. Las cuatro
conversiones de coordenadas son las SDK123350, no floor/cvt.w.s.
Los rectangles se marcan antes de comprobar coordenadas: el retorno0
invalido conserva marks, listas, best y el count anterior de polyline.
El radio se marca despues, se elige el primer nivel leaf del inicio
y se llama al search completo. Found1, best2 y none3 conservan los
retornos y el reset de count, incluido el estado best reciclado.
No hay un finally/unmark en retornos tempranos ni errores nativos.

El goal accesible antepone los floats originales; un goal bloqueado o
best usa1D4C20 y medio tile. Recorre parents, pasa selected.parent.parent
a1D48B0 cuando existe (ese helper requiere a su vez su parent), y
proyecta con1D4440 usando el target mutable;
no elimina los puntos duplicados ni el retorno1 con coordenada-1.
Anteponer el inicio conserva el eje3D intermedio cero. Se desmarca radio,
se limpia el nibble superior de cada celda y se reciclan open y despues
closed al frente de free; finalmente se desmarcan los rectangles.
Los errores preservan mutations/ownership, y el nodo separado de un
constructor fallido se publica para recuperarlo.

3072 casos pasan en seis procesos con6144 snapshots de2045 words,
incluidos uno/dos/tres usos de la misma instancia y vectores owned.
Se comparan96 records y guards de los cuatro niveles, heads/best,
bounds/centro/target, metadata y hasta32 vectores completos de polyline.
Hay2629 found,628 best,583 none y2304 invalidos;404 goals bloqueados
resueltos,11251 anteposiciones de portal y17765 anteposiciones totales.
Se ejecutan72729 expansiones,3840 searches,14508 proyecciones y12476
selectores de portal;17054 nodos open y22548 closed se reciclan.
Las3862 allocations/frees de vectores originales quedan balanceadas;
solo100730/100670 suministran/liberan sus bloques SDK. Los cookies,
33728 constructores3D, copias, destructores y70656 conversiones123350
se ejecutan desde el ELF, sin hooks de motor ni interposicion nativa.
El nativo usa los allocators/release reales existentes. El maximo
son204992 instrucciones por composicion, no una medida de FPS.
Pasan Native/ASan/UBSan, SH4 estricto/build, AST/compilacion Python3.9
de ambos verificadores y regresion dirigida de busqueda128/208 tras
compartir la inicializacion y ampliar el grid con target114/118.
No construye aun el grid/cache real ni conecta1FE0A0/1FF060/1E0500
con owner/mundo/tick; no hay un CDI nuevo ni una partida certificada.

Se completan1D2140 (27 words, frame40) y1D21B0 (90, frame60), la
inicializacion real de los records de jerarquia. El wrapper visita
columnas/filas descendentes usando+D0/+E0, no dimensiones ni+EC/+F0;
relee el limite de filas por columna. El helper enmascara level low8,
hace lookup antes de comprobar limites, borra byte1 y despues byte0,
y desciende TL/TR/BL/BR acumulando1/2/4/8 solo de hijos con nibble F.
Level0 escribe F si x>=width o y>=height, sin nuevo clamp inferior.
Return1 del helper significa nibble F; el wrapper original es void.
Los errores por backing preservan los clears y bits ya publicados.

3072 casos y4096 snapshots de1942 words pasan en seis procesos,
con4096 invocaciones de API y748479 entradas recursivas al ELF;
2048 wrappers y459/1589 retornos recursivos0/1. Se prueban bytes de
celda arbitrarios, dimensiones negativas/extremas, indices asignados
independientes, loops vacios, alias de level low8 y3096 snapshots con
cambios de celdas. Se comparan todos los96 records, bancos, guards,
heads/best/bounds/centro/target y los indices+D0/+E0. No hay hooks
de motor/SDK; el maximo es78121 instrucciones, no FPS.
Native/ASan/UBSan, SH4 estricto/build y AST/compilacion Python3.9 pasan.
Esta inicializacion sola deja byte0 cero y nibble de limites, no flags leaf20/
split40 ni el cache/world/owner o una partida jugable.

Se completan1D2320 (78 words/frame80),1D2460 (355/frameB0) y la
leaf1D29F0 (157, sin frame),590 words cotejadas con el ELF completo.
La leaf toma los tiles reales+98 de28 bytes y el byte terrain+05,
lee+9C sin consultar el count logico+A0 y solo consulta la word-plane
del world GP+12B438 si el coste no es <=0; NaN permanece elegible.
El backing nativo de costes tiene su count fisico independiente.
El bit4000 bloquea la celda. Borra solo byte0 y comprueba left/up/
right/down, usando los ultimos indices almacenados, no dimensiones.
Un fallo tardio conserva los bits anteriores; no hay un clamp nuevo.

El agregador enmascara level low8. Level0 borra primero el nibble alto
de byte1, aun fuera del rectangle, y preserva byte0 si no actualiza.
Los niveles superiores omiten hijos por el nibble de limites, combinan
los bits de direcciones y mantienen el algoritmo de etiquetas y el
quirk que marca split40 con exactamente tres enlaces del ciclo.
Un hijo split se propaga; padres split suman20 a hijos sin flags60,
incluso a hijos omitidos fuera del mapa. Solo level3 unsplit se marca
leaf20 por si mismo. Las stores byte1/byte0 y los outputs permanecen
ordenados: escribir byte0 antes de releer byte1 conserva sus aliases.
El wrapper ordena/expande por un tile con wrap, publica los bounds y
visita level3 ascendiendo columnas/filas. Los tres son void originales;
el1/-1 nativo es status operativo, no su v0 residual.

4096 casos/5120 snapshots de10393 words pasan en seis procesos,
con202307 agregaciones,90322 leafs,2048 wrappers y1024 inicializaciones
completas (1392640 entradas1D21B0). Hay837 splits de tres enlaces,
6534 de etiquetas,6759 propagaciones split y43269 publicaciones leaf.
Se ejecutan165601 escrituras de arista y70064 lecturas de world para
la celda actual;20258 costes no positivos no leen ese world.
Se comparan todos los tiles de28 bytes,256 costes raw,1024 words,
bancos/guards,96 records, listas y metadata, incluidos212 aliases
de output en el tile fuente y1344 aliases en celdas/outputs.
No hay hooks de motor/SDK;293644 instrucciones es el maximo, no FPS.
Una primera fixture expandia rectangles mas alla del backing32;
se reprodujo el lookup original invalido y se corrigio solo el
generador, no el port ni el interprete. El debugger Python no estaba
disponible en el venv; la traza de registros se ejecuto directamente.
Pasan Native/ASan/UBSan, SH4 estricto/build, AST/compilacion Python3.9
y la regresion de ruta32 casos/63 snapshots tras relinkar bridges.
No asigna aun el grid/cache real, no instala owner/mundo/tick y no
certifica gameplay ni un CDI nuevo.

La cadena1D2140 ->1D2320/1D2460/1D29F0 ->1D2DE0 se verifica tambien
en composicion:768 casos,1536 snapshots de construccion (10393 words)
y1536 de ruta (2045 words) en seis procesos. Se transfiere sin modificar
el bank emitido por los cuerpos originales de tiles/costes/obstrucciones,
no se inventan aristas o flags. Casos abiertos, obstaculo de tres enlaces,
regiones separadas, bloqueo total, destino bloqueado e inicio invalido
producen resultados0/1/2/3:256/768/256/256. Hay2304 puntos de portal,
1792 shortcuts y1152 asignaciones/liberaciones originales balanceadas.
Los unicos hooks son los dos SDK de memoria de vectores; no hay hooks
de motor. El maximo198691 instrucciones no mide FPS.
La prueba nativa ejecuta la cadena en el mismo grid con tiles/word-plane
reales, una ruta con extremos2.5/13.5 y reciclaje completo de88 records,
incluido el destructor de la polyline. Native/ASan/UBSan y la
AST/compilacion Python3.9 pasan. Esta composicion por frontera de estado
no construye el world/owner original ni certifica tick, gameplay o CDI.

1D2C70 (90 words/frameA0) obtiene el temporal de333500 en la lista/pool
reales y llama la ruta completa con rectangles/count/extent/radius cero.
Consume el resultado low8 y recorre desde count-1 el count signed-byte,
usando1FD4E0 y las conversiones123350 reales para X y componente2.
El primer punto con byte0 level0 no cero publica X y luego Y; un miss
no escribe outputs. La retirada3335C0 (39 words/frame10) solo acepta
IDs positivos y retira el primer match. Se reutilizan lookup/unlink/
release ya portados, no un world temporal sustitutivo.
IDs no positivos conservan nodos enlazados; IDs duplicados pueden
retirar un nodo anterior en vez del temporal recien creado. Se preservan
ambos comportamientos, el wrap de count/next_id y las stores aliasables.
La asignacion nativa fallida se diagnostica con-1, distinto del0 original
sin temporal; otros errores conservan las mutations anteriores y el
temporal en su world list, sin finally. Detached publica el search-node
fallido. Un Y nulo conserva el X ya escrito y permite recuperar ownership.

960 casos/1920 snapshots de11394 words pasan en seis procesos: se
comparan bancos/guards/96 search records,960 pooled nodes, bitmap,
sentinel, world/count/timestamp/step y todos los vectores vivos usados.
Hay1440 llamadas1D2C70,1920 retiradas3335C0,3240 allocations/releases
del pool,960 consultas/publicaciones de punto y3720 pares SDK de
asignacion/liberacion de vectores balanceados. Los inputs son la
jerarquia emitida por los cuerpos reales de mapa, no flags inventados.
Se ejercitan miss positivo/no positivo, IDs duplicados, wraps, outputs
compartidos y aliases en floats del world. Solo los dos SDK de memoria
son hooks;211365 instrucciones maximas no son FPS. Pasan Native/
ASan/UBSan, el fallo parcial de Y y agotamiento del pool, SH4 estricto/
build y AST/compilacion Python3.9. No instala owner/mundo/tick ni
completa1E9150/1FE0A0; no certifica gameplay o CDI.

1E6EC0 completa33 words/frame30: si count+8C iguala capacity+90,
suma64 con wrap y solo cuando el nuevo capacity es64 llama el memset
117CAC real para limpiar256 bytes del backing embebido+CC y publica
su puntero en+94. Las siguientes subidas de capacity NO asignan ni
redimensionan nada. El offset count*4 se trunca a word antes de sumar
el puntero, incluso con counts negativos cuyos offsets vuelven a cero.
La store del ID precede a releer/incrementar count: IDs que aliasan
count/capacity mantienen sus efectos. Los limites fisicos nativos son
independientes del capacity logico; un fallo tardio conserva el aumento
de capacity o la inicializacion previos. No se introduce un realloc.
768 casos/1280 snapshots de259 words pasan en seis procesos, incluidos
counts wrapped, ambos backings y aliases de count/capacity. Hay128
ejecuciones de117CAC, sin hooks, y1862 instrucciones maximas. Native/
ASan/UBSan cubren tambien el backing agotado despues de subir capacity;
SH4 estricto/build y Python3.9 pasan. El body es void original y el
status1/-1 nativo es operativo.

1E6CB0 completa132 words/frame80 sobre el estado de IDs prestado.
Primero publica byte+88 y reinicia count+8C; con la bandera activa
anade los IDs originales antes de repetir su busqueda en el registro
real332E60. Solo considera objetos con master size_x/size_y 0.5 y
coordenadas cuya fraccion original es +0.5 en ambos ejes. Despues
consulta el bitplane de obstruccion prestado, con mascara xor0xFF,
y anade el token FC000000|(x<<8)|y cuando hay un bit coincidente.
Las conversiones SDK de fraccion y floor se reproducen para este
dominio sin reemplazarlas globalmente: valores negativos, NaN,
coordenadas grandes y otra fraccion no generan token.
192 casos/snapshots de68 words coinciden con el ELF en ocho procesos
simultaneos; no hay callbacks de gameplay ni mundo/owner/tick.
Native, ASan/UBSan, SH4 estricto y build pasan. No certifica gameplay
ni permite construir o lanzar un CDI restringido.

El caller local1E8CD0 completa279 words/frame110. Primero ejecuta
1EE350->1EF900 (flags40) sobre el manager y el backing de resultados
prestados. Cero hits, o un unico hit cuyo ID coincide con un target>=0,
anaden start y target con Y=0 a la polilinea existente via1FD630.
Para un hit no exceptuado, o dos hits con target==-1 y un registro id==-1,
elige la obstruccion no exceptuada y calcula su centro con los bytes directions.
El radio lateral usa solo el ancho X, mas radius, por la constante
original GP-7F90 (3FB504F3); no se reemplaza por el maximo de ejes.
Prueba primero el perpendicular positivo y despues el negativo,
1E7070 comprueba sus limites, y ambos tramos usan las consultas reales.
Solo el segundo tramo permite la excepcion del target. Anade tres
vertices si hay desvio; no borra vertices previos ni limpia temporales.
Los errores nativos preservan las mutaciones precedentes.

1E7020 (17 words) publica minX/radius antes de leer width, despues maxX,
minY y maxY. No limita el radio ni normaliza los bounds. 1E7070 (31 words)
usa inferiores con < y superiores con <=, manteniendo sus decisiones
unordered. El backing del estado no instala un manager ni una clase.
1E6FC0 (23 words/frame30) solo actua al aumentar capacity: una peticion256
limpia256 slots del backing embebido+5CC y publica el retorno de117CAC.
Para cualquier otro crecimiento, el ELF publica el v0 entrante sin
asignar: la frontera nativa recibe explicitamente ese puntero prestado
y su count fisico. No se introduce un realloc ni se confunde capacity
con el backing. count+98 permanece intacto.

Ocho procesos simultaneos verifican512 snapshots de ruta de12612 words
y384 de workspace de523 words, sin hooks. Se comparan el prefijo de512
registros de pool,21 celdas y sus192 slots,256 tiles, el buffer de resultados,
los globals geometricos y ocho vectores de salida. Hay126 rutas directas,
122 desvios,618 append1FD630 y58 temporales1EE130; el resto no encuentra
ruta local. Se ejercitan ambos lados, ID negativo/target, radio, limites,
vertices previos y el v0 entrante del buffer. Native/ASan/UBSan, SH4 estricto
y build pasan. 14938 instrucciones maximas no son FPS. Siguen pendientes
el buscador1E9150 completo,1FE0A0 y el owner/mundo/tick/ordenes originales.

1E3E60 completa71 words: las dos parejas de segmentos se intersectan
con acumulacion/resta EE, epsilon original y publicacion X antes que Y.
1E5010 completa130 words y busca la interseccion mas cercana de un
anillo prestado; reinicia el indice, descarta el origen cuando corresponde
y cierra la ultima arista hacia el primer vertice.1E8BA0 completa76 words
y elige el cruce de menor distancia entre poligonos prestados, dejando
outputs intactos al fallar todas las intersecciones. La vista nativa
comprueba el backing fisico y diagnostica errores parciales; no crea
geometria ni objetos de juego. Ocho procesos independientes compararon
768 casos por cuerpo, 2304 snapshots de13/25/58 words, sin hooks:
paralelas, casi paralelas, cruces, vertices repetidos, anillos degenerados,
orden de empates, filtro del origen y aliases de inputs/outputs. Native,
ASan/UBSan, SH4 estricto y build pasan. No certifica el buscador1E9150,
1FE0A0 ni el owner/mundo/tick/ordenes jugables.

Los candidatos originales completan1E82D0 (461 words),1E6B00 (108),
1E67A0 (216) y1E8A10 (98). Dos bancos conservan sentinel/open/closed
y comparten recycled LIFO. Se ejecutan deduplicacion por IDs/coordenadas,
coste heredado, estimacion al destino y ordenacion de empates; el scan
closed por coordenadas omite el ultimo record como el ELF. El contador
byte del pool256 wrappea: no se inventa una condicion de pool lleno.
El unlink y los cambios de count/capacity anteriores a un error se
conservan; el backing nativo explicita ownership y sus limites fisicos.

La contencion1E4F40 (49), reset1E5300 (14) y consulta1E5340 (16)
conservan extremos Y semiabiertos y metadata-1.1E5380 (49) publica
count primero, crece capacity32 una sola vez y copia el nuevo count,
incluido padding inicializado.1E5220 (54) desplaza al reves, convierte
indice0 en append y lee los inputs despues del desplazamiento.
1E4140 (45) limpia ambos counts, publica bounds y emite cuatro vertices
sin resetear metadata.1E4200 (198) conserva flags de esquinas externas,
retornos0/1/2/3 y orientacion original de cada segmento.1E4520 (109)
consulta vertices en ambos sentidos y omite la ultima arista consecutiva.
No normaliza bounds invertidos ni sustituye el comportamiento unordered.

Ocho procesos comparan1024 snapshots de candidatos y512 ciclos compuestos
crear/enlazar/cerrar/reciclar/reutilizar (2636 words),1024 de contencion/
metadata (29),1024 de resize/insercion (26) y1024 de rectangulos/pares
(68):4608 snapshots nuevos. La consulta de rectangulo devuelve0/1/2/3
en137/126/64/14 casos; los pares dan100 misses y241 hits. Solo se
sustituyen malloc100730/free100670 SDK; sus2657 pares cuadran. Copia,
memset, sqrt, contencion e intersecciones ejecutan cuerpos originales.
Native/ASan/UBSan cubren tambien ownership, backing ausente, aliases,
wrap y fallos parciales; SH4 estricto/build y2304 regresiones de geometria
pasan. La arista omitida tambien coincide en un caso diferencial dirigido
y una prueba nativa donde cruzarla si produciria hit. AST/compilacion
Python3.9.6 pasan.1417 words nuevos y3123 instrucciones maximas no
miden FPS. En esa tanda seguian pendientes los servicios de almacen/
mezcla,1E9150/1FE0A0 y mundo/owner/ordenes/tick real.
El CDI restringido permanece intacto; no se certifica gameplay.

Se completan1E3F90 (41 words),1E4090 (43),1E46E0 (79),
1E4820 (418) y1E4EB0 (33):614 words originales adicionales.
El constructor reserva32 vertices/IDs y200 registros, limpia bounds
y aumenta gp-753C con wrap. Cleanup libera registros/vertices/IDs,
decrementa el contador solo si habia payload y libera gp-7538 cuando
el contador queda cero. La vista nativa limpia punteros/ownership
liberados, conservando los scalars originales; las comparaciones
normalizan los punteros originales muertos mediante liveness.
El append solo deduplica para low8(flag)==1, aumenta capacidad200
y copia el count anterior, sin liberar backing prestado ni aliases
que vayan a quedar muertos. Los fallos tardios conservan efectos previos.

La mezcla comparte gp-7538/gp-7534: reserva old+input+16 y solo
deduplica entradas contra vertices anteriores, no contra otras entradas.
Si necesita storage de poligono, lo libera antes y reserva unique+16.
Empieza por max Y/max X, usa pseudoangulo Manhattan y desempata por
distancia cuadrada, conservando duplicados/cierre y lineas degeneradas.
La comparacion de coordenadas usa el word original33D6BF95 de gp-7F9C.
1E4EB0 encadena todos los registros mediante1E46E0 y luego1E4820,
sin hooks de juego. Los IDs recien asignados permanecen indefinidos
hasta el verdadero1E5300; no se inicializan con un sustituto nativo.
Los limites fisicos del scratch se comprueban en los accesos efectivos,
permitiendo un backing pequeno cuando todas las entradas son duplicadas.

Ocho procesos contrastan1024 ciclos de almacen (189 words: dos poses)
y1024 de mezcla (425: dos poses). Hay512 constructores,1024 cleanups
y768 appends en los primeros; los segundos ejecutan1280 mezclas,
768 callers1E4EB0,1520 appends y2048 cleanups. Se observan619
crecimientos de scratch,606 de poligono,4126 vertices nuevos,1605
duplicados antiguos y6398 emisiones. Las fixtures solo sustituyen
malloc/free SDK y contabilizan aparte2173/7168 allocations iniciales:
1587/2019 allocations de los cuerpos originales mas esas fixtures
dan3760/9187 malloc/free balanceados. Hay cambios3->4 y5->6 en
mezclas repetidas, conservados como el ELF, no normalizados.
Native/ASan/UBSan cubren crecimiento, aliases, copia, ownership,
farthest ties, duplicados y fallos parciales; SH4 estricto/build,
AST/compilacion Python3.9.6 y6912 regresiones previas pasan.
11193 instrucciones maximas no son FPS. Siguen pendientes los
callers/builder1E6F50/1E8200/1E7EC0/1E7100 y la busqueda superior
1E9150/1FE0A0, ademas de las clases/mundo/owner/ordenes/tick jugables.
El CDI restringido no se inspecciona, regenera ni lanza.

1E6F50 (25 words),1E8200 (52) y1E7EC0 (205) completan el banco,
fabrica y mezcla rectangular del controller. La reserva crece tambien
en igualdad, usando max(request, wrapped capacity+256); solo capacity256
limpia/selecciona los256 pointers embedded. Los otros crecimientos
publican incoming v0 sin reservar memoria. La factory usa count como
indice del pool9397F0 (stride44), memset y constructor reales cuando el
slot es NULL; los slots del tail no NULL se reutilizan sin constructor.
El indice output se relee al devolver el pointer, incluso si aliasa count
o capacity. Un pool con payload vivo no puede ser borrado en la vista nativa.

Ejecucion CPU confirma count254/cap256 con slot reutilizado correcto;
count255/cap256 publica tabla0xFF y capacity512, escribe indice255 y
falla en1E823C al leer0x4FB. No se normaliza con malloc512: la factory
nativa representa ese word sin backing como NULL/zero slots y diagnostica
el acceso, reteniendo capacidad/indice/count y el output pointer previo.
La reserva directa sigue admitiendo un incoming pointer/backing explicito.
En1E7EC0, clases1/2 mezclan todas/solo las esquinas outside; clase3 no
mezcla. El rescan llama1E4520(other,selected), luego1E4EB0, intercambia
other con el ultimo slot y decrementa count. Ajusta el indice selected
si ocupaba el ultimo slot; reinicia el scan y retiene el tail sin destruirlo.
NULL se omite en el rescan, pero no en el scan rectangular inicial.

2048 comparaciones nuevas en ocho procesos pasan:512 reservas,512
factories,512 builders de cuatro pasos y512 casos del umbral de factory.
Cada builder compara cuatro poses1513 words, incluyendo ocho slots,
payloads, records y metadata definida mediante el reset original1E5300.
La tanda ejecuta2048 builders,4263 factories/4775 reservas (incluidas
fixtures),3422 constructores/cleanups,997 mezclas y286 callers1E4EB0.
Se observan457 reuses,286 swaps,68 cambios de indice y clases0/1/2/3
3825/230/481/141. Los10690 malloc/free SDK balancean; no hay hooks de
juego ni allocations de fixtures sustituyendo constructores. Pasan ademas
8960 regresiones previas, Native/ASan/UBSan y SH4 estricto/build.
Pylance no considera el verificador de sesion un user file; AST Python3.9.6
valida su sintaxis.42848 instrucciones maximas no son FPS.
Siguen pendientes1E7100/1E7910/1E7450/1E7BC0 y la busqueda superior,
ademas de mundo/owner/ordenes/tick originales. El CDI permanece intacto.

Completos1E7C60 (150 words),1E7BC0 (37),1E7910 (169),1E7450 (116),
1E7100 (211) y1E7620 (188):871 words de ingestion/builders reales.
1E7C60 recorre tilef0D y los sidecars originales, filtra altura3675D0,
vt2C0, lista ignored y whitelist. Consulta vt270 solo si no encontro el
objeto en ignored; una coincidencia en whitelist prevalece sobre ignored/
movimiento, pero no sobre altura o vt2C0. El gate1E0270 (23 words) usa
la longitud del primer vector del par fBC, incluyendo comparacion unordered;
la base13B5A0 (dos words) queda expuesta, sin instalar una clase o fallback.
Un hint evita el builder solo si ambos extents del objeto son<=0.5.
Las operaciones float mantienen el orden original de suma/resta del padding.
1E7910 ingiere el tile-word con IDfc000000|(x<<8)|y y deduplica mediante
1E46E0; count ignored negativo omite esa alta, aunque el filtro de objetos
mantiene su comparacion distinta. Sigue1CA560 y procesa el anchor solo si
esta fuera de los bounds inclusivos suministrados. No se normalizan links.
1E7BC0 procesa solo categoria6;1E7450 visita el halo de dos tiles en el
orden original (izquierda/derecha por fila, luego arriba/abajo en el centro).

1E7100 limpia active count antes del clipping independiente y reutiliza los
slots del tail. Coalesce runs de word&mask o flag4000/categoria distinta5,
con mask XORff; el rectangulo termina en el primer x no bloqueado, y cada
tile del run se ingiere con el indice compartido. Luego visita el perimeter.
1E7620 clipea halo2 y compara signed wrapped (x1-x0)*(y1-y0) contra101,
sin+1: se han comprobado exactamente100 admitido/101 rechazado. Al rechazar
no publica bounds/count/records; al aceptar ingiere el halo nuevo, publica
bounds en ordenX0/X1/Y0/Y1 y vuelve a visitar el perimeter. a1 no se usa
en el original y se omite en la interfaz nativa. Views/payloads son prestados,
no construyen mundo/clases y diagnostican backing/dispatch ausentes.

1536 comparaciones compuestas (256 por entry, dos poses3018 words)
en ocho procesos pasan con la tabla original4DC670 y sin hooks de juego.
Hay21598 visitas1E7C60,41920 queries1E7BC0,19456 calls1E7910,
1440 perimeters y512 llamadas a cada builder mayor. Se ejecutan6590
getters de altura,2517 vt2C0 y1500 gates reales1E0270;4073 skips de
altura,188 hints de objetos pequenos,102 hints de tile,444 runs y60
anchors externos. Los96 rechazos incluyen la frontera100/101. Las7369
allocations/liberaciones SDK balancean, incluyendo constructores reales
de fixtures. Se comparan todos los16 slots/poligonos, sus registros,
vertices y metadata definida mediante1E5300; no se lee memoria indefinida.
Native/ASan/UBSan cubren precedencia de filtros, hint/footprint, ausencia
de vt270, count ignored negativo, runs y la frontera exacta100/101.
SH4 estricto en ambos sources/build y12544 comparaciones (incluidas
11008 regresiones anteriores) con bibliotecas recompiladas pasan.
AST Python3.9.6 pasa;71214 instrucciones no son FPS. Faltan los callers
1EA7E0 y1E9150/1FE0A0, mundo/owner/ordenes/tick originales.
No hay partida jugable ni se toca el CDI restringido.

1EB0D0 (80 words) completa el suavizado y prepending de la cadena de
candidatos. Tanto1EE350 como1EE910 usan current->grandparent; el query
relee los enlaces tras setup. Un resultado clear desenlaza solo el padre,
sin reciclarlo; uno blocked avanza al padre. La reconstruccion parte del
head original y prepende {x,0,y}, conservando los vertices anteriores.
No llama1EE070: los temporales siguen vivos para el caller original.
El diferencial corrigio el setup inicial erroneo current->parent:
un padre fuera del tramo directo no debe ampliar los bounds temporales.
Native/ASan/UBSan comprueban tambien este caso y el fallo sin manager.
1024 casos con cadenas0..8, vertices previos0..4, crecimiento, radio,
mask/player/listas y queries claros/bloqueados comparan25260 words:
dos snapshots del prefijo temporal heredado, enlaces y output definidos.
Se ejecutan los helpers originales, incluidos los headers de arrays;
solo malloc/free SDK estan hooked. Los1909 allocations/free balancean.
Se observan1388 desenlaces,995 avances bloqueados y2701 prepends.
Ocho procesos pasan estos1024 casos y896 regresiones locales contra la
biblioteca recompilada; Native/ASan/UBSan y SH4 estricto/build pasan.
AST Python3.9.6 pasa;96673 instrucciones maximas no son FPS. Sigue
pendiente1EA7E0 entero,1E9150/1FE0A0 y mundo/clases/owner/ordenes/tick.

Las consultas cardinales completas1E5450 (46 words),1E5510/1E5620/
1E5730/1E5840 (65 cada una),1E5950 (37),1E59F0/1E5BC0/1E5D90/
1E5F60 (114 cada una) y1E6130 (39) suman838 words. Las direcciones
0/1 reducen/aumentan Y,2/3 reducen/aumentan X. Las consultas de records
usan spans transversales inclusivos, distinguen la cara inicial del record
excluido y retienen el primer empate. Los IDs de cara son los originales,
no el indice de direccion.1E6130 comprueba interiores estrictos de los
records, no el hull. Las ramas de edges incluyen el cierre ultimo->primero,
interpolan en el orden original y conservan el umbral33D6BF95 y FLT_MAX.
Reutilizan los helpers float32 existentes, sin contraccion de operaciones.
El diferencial identifico otro quirk original:1E5D90 copia inicialmente
point.X a output.X, no point.Y a output.Y; conserva Y incluso al encontrar
una arista. El caller no se normaliza ni se inventa un output para el miss.
Los dispatchers devuelven0 sin tocar inputs para direcciones fuera0..3;
un miss valido aun publica la coordenada inicial, no los otros outputs.
Native/ASan/UBSan cubren cierre, caras/exclusion, primer empate, este quirk,
outputs parciales y backing ausente.256 casos por entry (2816) comparan
64 words de todos los payloads definidos, outputs y aliases prestados, sin
ningun hook. Se observan916 hits/1900 misses,422 updates de records,
629 de edges y329 ramas casi paralelas;605 instrucciones no son FPS.
AST Python3.9.6, SH4 estricto/build y17280 comparaciones finales en ocho
procesos pasan con todas las bibliotecas recompiladas. Este total incluye
2816 nuevos,1024 cadenas/896 regresiones locales y12544 anteriores.
Siguen pendientes1EA7E0/1E9150/1FE0A0 y las clases/mundo/ordenes/tick
jugables; el CDI restringido permanece intacto.

1EA7E0 completo (572 words) usa las views reales de candidate banks,
obstruction manager y bounds del polygon input, sin construir un mundo.
Resetea count/changed antes del gate invalido, conserva los estados0..6,
recicla bank1, crea el start y prueba el interior estricto. Las16 salidas
usan los valores exactos492680, incluyendo la direccion duplicada del ELF.
Si ninguna sale del record retorna3; de lo contrario mantiene la frontera
sorted, limites de visitas/resultados y clipping original a mapa y bounds.
No se inventa un limite de pool: el byte locald0 no cambia en este body.
Se mantienen los filtros tag/edge, mejora de closest, proximidad a footprint
269190 o target, tramo directo1EE350/1EE910 y expansion de records/hull.
El diferencial corrigio la insercion sin target: el candidato de salida
entra directamente en closed (open=0), no en la cola open.
Estas salidas encadenan el nuevo current, conservan el offset de0.001 y
deduplican extremos a0.01. El slot sigue siendo la direccion, NO el indice
hallado en el scan; count solo aumenta cuando direccion==count. Reutilizar
otro slot resetea solo f20, sin liberar sus vertices;1EB0D0 los prepende.
Las capacidades fisicas de nodos/face IDs son independientes de max_results;
el backing ausente se diagnostica tras las mutaciones originales previas.
Los temporales y las listas permanecen vivos para el caller superior.

512 casos comparan31236 words (dos snapshots): prefijo temporal heredado,
los256 candidatos completos, ambos sentinels, arrays closed/recycled,
cuatro rutas/face IDs, records/hull y globals de query antes/despues1EE070.
Solo malloc/free SDK estan hooked; arrays/vectors de fixtures tienen
ownership y headers originales, con3651 allocations/free balanceados.
Se ejercitan start atrapado/salidas interiores, targets y footprints,
tramos claros/bloqueados, resultado parcial, slots exteriores, vertices
previos, radio/masks/listas, limites de visitas/resultados y gates NULL.
Estados0/1/2/3/4/5/6:28/20/239/209/12/1/3. Se observan5245 tests de
interior,622 queries cardinales de records,421 de hull,22 distancias
269190,226 setups/queries de segmento,92 reconstrucciones y205 prepends.
Native/ASan/UBSan cubren tambien reutilizacion de estado, banco closed
de salidas exteriores, ruta bloqueada, trap/escape y el gate invalido.
SH4 estricto/build y AST Python3.9.6 pasan. Diez verificadores contra
bibliotecas recompiladas pasan17792 comparaciones en ocho procesos.
150199 instrucciones maximas no son FPS. En esa tanda faltaban los
callers superiores y de movimiento/clases/mundo/owner/ordenes/tick para una partida
original jugable; el CDI restringido no se inspecciona, regenera ni lanza.

Completos1EB210/1EB250 (14 words cada uno) y269220 (27):55 words mas
de dependencias directas del caller superior. Los resets publican f20=0
para los cuatro slots de las arraysB4/B8 en orden, conservando vertices,
capacidad, enlaces y otros campos. Un slot fisico ausente se diagnostica
despues de los resets anteriores; no se liberan ni inicializan payloads.
269220 devuelve la suma original de cuadrados de margenes clipeados,
sin sqrt ni volver a cuadrar una distancia redondeada. El helper compartido
preserva la separacion MULA/MADD;269190/2690E0 conservan el sqrt posterior.
Native/ASan/UBSan prueban ownership/capacidad retenidos, fallo parcial del
reset, squared13 (que no debe proceder de sqrt13 al cuadrado), interior,
NaN sin clamp y master ausente sin modificar el output.
256 casos por cada reset, squared y distancia ordinaria (1024) comparan
133 words de nodos/vertices o el resultado float exacto, sin hooks.
La regresion269190 valida el helper compartido contra el ELF, no contra
una copia de la implementacion.43 instrucciones maximas no son FPS.
Los once verificadores suman18816 comparaciones PASS en ocho procesos
con todas las bibliotecas recompiladas; Native/ASan/UBSan de espacial y
TRIBE registration, SH4 estricto en path/TRIBE y build Dreamcast pasan.
En esa tanda aun faltaban1E9150/1FE0A0; no se sustituyeron por fragments.

Completos1E9150 (1441 words/frame280) y1FE0A0 (167/frameC0),1608 words
de integracion superior.1E9150 preserva el reset de bounds antes del gate
de output, las consultas inclusivas, proximity squared, las rutas locales
de modos0/1 y el retorno3 de mode1 sin cleanup. La busqueda usa el limit
original de controller+10, NO la capacidad del pool; recicla bancos,
construye el grid real cuando corresponde y limita las expansiones a dos.
Integra ambas arraysB4/B8, rutas dentro/fuera del mismo poligono,
insercion/sort de faces/metadata, anillos pares/impares, closest, suavizado,
append de la ruta seleccionada y retirada del ultimo punto cuando lo
exige la consulta de escape. La cadena y los payloads quedan vivos.
Proximity0 no resetea output; una ruta local conserva sus vertices previos.
La ruta parcial existente puede ganar al nuevo closest. La comprobacion
final contra start conserva el indice previo aun tras limpiar f20.
Solo las salidas normales que lo hacen en el ELF limpian temporales y
radius mode; no se agrega cleanup a gates/errores/retorno temprano de mode1.
1FE0A0 resuelve el target antes de gates, conserva payload al resetear f20,
valida x/z contra el map real y publica world timestamp en f14 ANTES de
costes/exclusiones. Usa1EE540,1E6CB0 y1E9150(mode0) completos.
Se corrige un gate preexistente de1E6CB0 descubierto por esta integracion:
NULL IDs o count<=0 fuerzan enabled0 antes del store+88. El resto conserva
el low-byte store y el gate del full word; no se convierte ese no-op original
en un error. Un registry nativo invalido se diagnostica, sin tratarlo como
un target ausente; no se modifica una clase ni se fabrica un mundo.
512 casos directos y512 del wrapper comparan38930 words en dos poses:
temporales/hierarchy,256 candidatos,16 poligonos con payload/metadata,
nueve rutas con ownership/capacidad y campos retenidos,256 query records,
bounds,64 exclusiones y filtros del manager. El resultado es61445 malloc/free
balanceados (incluye la inicializacion de los fixtures), solo SDK sustituido.
Se ejecutan953 llamadas reales1E9150 y5121FE0A0, estados0/1/2/3/4
28/687/100/115/94. Hay160 inserciones,40 selecciones por metadata,
16 expansiones,8 retiradas del endpoint y8 comparaciones de partial retenido.
118771 instrucciones maximas del caller NO son FPS ni gameplay.
Native/ASan/UBSan prueban las rutas y sus payloads retenidos, el reset de
bounds con outputNULL, proximity sin reset, registry invalido, list gate y
timestamp antes del fallo por costes cortos. Spatial/TRIBE registration,
SH4 estricto path/TRIBE, build y AST Python3.9.6 pasan.
Trece verificadores con todas las bibliotecas recompiladas suman20032
comparaciones PASS en ocho procesos, incluidas192 regresiones1E6CB0.
La siguiente dependencia de movimiento200B50 esta completa (293 words),
junto con2008B0/2008E0/200910/2009A0/2010C0/201190/200A30/200FF0/
332C90:792 words adicionales. El cuerpo completo1556-word1FF060 esta
implementado en una vista prestada del controller; aun no se construye
ni se instala ese controller en el integrador de una partida.
Las estimaciones prestan la tabla originalB66760 y conservan el indice
diagonal low8, comparaciones signed y aritmetica wrapped. SQRT.S de EE
calcula la magnitud aun cuando la suma squared entera desborda a negativa;
se reprodujo el NaN incorrecto del primer port antes de corregirlo.
El verificador ejecuta ese opcode con su semantica EE, no un hook de motor;
su referencia publica es [PCSX2 FPU](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/FPU.cpp).
No se certifican los flags FCR31 ni todos los redondeos del hardware.
Los sifts conservan el sentinel0, igualdad que promueve, limite de repair
cursor<(count>>1) y padding: promociones copian ocho bytes, el restore
final solo escribe x/y/cost. No se corrige a un heap convencional.
200A30 usa las sidecars de objetos reales y3675D0, sin callbacks nuevos.
332C90 publica count antes del scan, conserva NULL-member miss, owner
full-word/invert y class/id signed16.200FF0 visita source[count] hasta0,
incluyendo el slot extra; preserva aliases, dedup y capacidad sin crecer.
200B50 publica timestamp antes de caminar, antepone giros/start con1FD540,
retiene payloads y acumula hasta128 IDs duplicados de barrios3x3, incluyendo
los desplazamientos asimetricos de borde. Los errores nativos conservan
los puntos/count publicados; no se fabrica un controller ni una partida.
6656 casos adicionales incluyen1024 reconstrucciones de159 words,
1978 prepends,7162 consultas owner/clase y589 stores de IDs. Las1611
asignaciones SDK quedan liberadas, incluida la inicializacion de fixtures.
La tanda final de catorce verificadores, todas las bibliotecas recompiladas
y ocho procesos suma26688 comparaciones PASS. Native/ASan/UBSan espacial,
SH4 estricto path, build Dreamcast y AST Python3.9.6 pasan.
1FF060 conserva el gate de los cuatro argumentos por controller.width,
incluida igualdad, seguido de bounds separados width/height por vecino.
Consulta dos veces1EE540, usa player.resource_f00 para el modo202B10,
aritmetica wrapped para budgets/scores y las diagonales originales.
El footprint usa GP-7FAC=3C23D70A (0.01f), no el epsilon GP-7F9C.
El pop copia x/y/cost de slot[count ANTES de decrementar] a slot1:
1FF918/1FF944/1FF970 preceden al decremento1FF990/1FF998. No se
implementa el orden contrario sugerido en una nota de exploracion previa.
Los sifts conservan padding/equality; la insercion del destino publica
coste del current anterior, no su nuevo score0. Fallback conserva el mejor
heuristico y devuelve0, aun reconstruyendo una ruta parcial.
collected_ids[128..130] son el backing real de los tres overrides de
terreno; no se sustituyen por un buffer disjunto. La whitelist conserva
duplicates/orden de IDs DWORD y consulta el virtual actual148 antes270.
13AF70 lee fCC.head.action.f0C, no object.state39;1DEAD0 consulta el
virtual14C, excluye6/7 y luego prueba flag40. Se portan tambien los cuerpos
base150420/151F80, sin instalarlos como fallback de una clase incompleta.
1024 casos adicionales del virtual comparan cinco words;1024 de1FF060
comparan249 words: counters, coordenadas/direcciones, scores, heap/padding, costes,
payloads/timestamp y los131 slots compartidos. Los conteos del plano
completo verifican el reset de65025 bytes; solo se sustituyen malloc/free
SDK y todas las asignaciones de cada fixture quedan liberadas.
La nueva tanda completa suma28736 PASS en catorce verificadores y ocho
procesos, con bibliotecas recompiladas. Native/ASan/UBSan action/espacial,
SH4 estricto path, build Dreamcast y AST Python3.9.6 pasan.
Los471333 pasos maximos observados son instrucciones del interprete,
incluido memset original, no FPS ni tiempo del hardware Dreamcast.
Faltan1E0500 y la conexion de clases/mundo/owner/ordenes/tick
originales para jugar; el CDI restringido sigue sin tocarse.

Los siguientes prerequisites completos del movimiento suman127 words:
2030D0 (20),203120 (4),314FE0 (22),3150A0 (25),315180 (22)
y3151E0 (34). El caller1E0E20/1E0E64 demuestra que los primeros
reciben object.owner, no un controller inventado. Se exponen player+04/+08/+0C
como motion_f04/motion_f08/motion_f0C: +08!=-1 y +08<argumento signed
devuelve1; en otro caso +04==-1 devuelve1, o se exige +0C<+04.
203120 incrementa solo +0C con wrap32. La vista no instala una clase
de player ni genera sus limites.
Los cuatro vectores conservan el scratch global E4A088 prestado, las
lecturas/escrituras por componente y la copia final ordenada. Los inputs,
scratch y output pueden solaparse desplazados: cachear inputs o usar
memcpy/memmove para la copia cambia resultados originales.3151E0 reutiliza
los helpers float32 existentes para redondear ambos productos antes de
restar, como MULA.S/MSUB.S, sin FMA host.
1024 fixtures comparan gates antes/despues del incremento y cinco words;
512 por vector comparan un backing de diez words incluyendo scratch,
inputs/output y alias desplazados. Valores float32 finitos, productos con
redondeo, escalas con ambos ceros signed y offsets0..7 se ejecutan en el
ELF original sin hooks de motor ni SDK adicionales. Los3072 casos nuevos
elevan movement_helpers a11776 y el total a31808 PASS: catorce
verificadores,112 reportes, ocho procesos y todas las bibliotecas relinkadas.
Native/ASan/UBSan action/espacial, SH4 estricto object/path y build Dreamcast
pasan. El script externo pasa AST/ejecucion; Pylance no encuentra ese archivo
de sesion fuera del workspace, por lo que no se afirma validacion Pylance.
La tabla moving4DC670 confirma
vt26C=1E00E0,vt28C=1E2C90,vt294=1E2E10,vt29C=1E30A0.
1E2C90 (19 words) esta completo: reutiliza el cuerpo certificado1DEA80,
con el mismo getter de master.speed y graphic.speed_multiplier, que ignora
el terrain argument; el slot no apunta a1E35F0.
3154A0 (45 words) tambien esta completo. Carga ambos vectores antes del
dot en f12; redondea cada producto y las dos sumas float32. Con abs(dot)
menor que el epsilon original devuelve PI/2; !(dot<1) devuelve0, incluido
unordered; dot<=-1 devuelve PI; el resto llama SDK1141E8 acosf.
No normaliza ni escribe los inputs.512 fixtures comprueban guards, epsilon,
dominio y seis words de inputs; otros512 comprueban el getter28C.
La tanda intermedia suma32832 PASS. El boundary SDK usa acosf nativo:
certifica el calculo/guards del motor y la ABI del servicio, no la
implementacion polynomial/libm PS2 bit a bit.

Los getters de master58/5C/64 estan completos (14 words en seis cuerpos).
Las tablas4D8F10/4D9000/4D9100/4D9180 usan1C56E0/1C56F0/1C2AE0:
+FLT_MAX, -FLT_MAX y master+BC.4D8F90/4D9080/4D9200 usan
1C3060/1C3070/1C3090:0,0,+FLT_MAX. No se usa infinito ni master.fB0.
El vptr original se encuentra en master+A0. Nativamente se prestan tres
capacidades individuales, sin definir una tabla parcial del master;
1C2ED0 las conserva al clonar y el getter consulta el nuevo receiver.

1E2E10 (60 words) calcula angle(goal,current), consulta el master64 real
y limita por step*rate float32. Publica changed antes del cross goal x current;
con !(cross.y<=0) cambia el signo del angulo. Si falta scratch conserva
changed ya publicado y el angulo anterior; sin master64 conserva ambos.
512 fixtures ejecutan el caller/getters completos y comparan cinco words.

1E30A0 (251 words) mantiene restricciones de los vectores del par fBC.
Consulta terrain mediante cached f90/f98 y map+8E8C, que apunta al array
de row pointers; consulta los getters master58/5C reales. Sin par llama260
antes de leer point/scratch/force. Con par consulta28C, calcula/normaliza
el delta y obtiene el angulo. Force es full-word:260(second), recarga
vtable y258(0). El camino sin force conserva el offset multiplicado por
0.0f, signed zeros y el guard norm<0 original; puede llamar260(first).
No llama44, no mueve posicion ni cambia cached poses/f9C/fA8.
Los errores de capacidades diagnostican sin deshacer mutaciones previas.
1024 fixtures usan las tablas reales y los cuerpos completos1FC3B0/1FC460,
comparan23 words y exigen bitmap del banco vacio despues de liberar.
Las pruebas nativas cubren tambien par ausente con point/scratch NULL,
force256, capacidades ausentes y clone. Los fixtures ELF usan deltas
no nulos: el interprete DIV.S no modela division por cero, por lo que
no se certifican todos los casos especiales de coma flotante EE.

La tanda definitiva suma34368 PASS,112 reportes en ocho procesos,
con14336 movement_helpers,512 calls de1E2E10 y1024 de1E30A0.
No hay hooks de motor; las802 llamadas acosf quedan en la frontera SDK.
Native/ASan/UBSan action/espacial, tecnologia, SH4 estricto object/path,
build Dreamcast y AST/ejecucion del script pasan. El integrador
1E0500 sigue pendiente, junto con clases/mundo/owner/ordenes/tick;
no hay una partida original jugable y el CDI restringido sigue intacto.

Tambien estan completos33D530 (11 words),33D560 (12),1D7ED0 (73)
y1D8000 (28). Los lookups prestan los2048 floats originales en4D3320;
enmascaran phase&7FF y cambian signo con phase&800. Cosine primero suma
400 con wrap32. No regeneran el backing con sinf/cosf.
1D7ED0 construye una matriz axis-angle3x4, no copia una matriz:
phase=SDK123350((PI+4096*angle)/(2*PI)), consulta ambos lookups y escribe
Rodrigues sin normalizar axis. Los tres words de traslacion quedan+0.
1D8000 ignora esos words, carga todos los inputs antes de los stores y
aplica los tres dot con productos/sumas float32 separados, sin FMA.
Los componentes cargados del axis tambien se conservan si output lo pisa.
512 fixtures por cuerpo comparan32 words de backing, alias desplazados,
ambos ceros signed, fases negativas/wrapped y angulos grandes/finitos.
La tanda independiente suma2048 PASS en ocho procesos: se ejecutan los
dos lookups y SDK123350 completos, sin hooks de motor ni SDK, con la
tabla extraida del ELF. Native/ASan/UBSan espacial, SH4 estricto math,
build Dreamcast y AST/ejecucion del nuevo verificador pasan. Esto se
suma como evidencia independiente, no como una nueva tanda completa de
los catorce verificadores anteriores.
Los tres callers siguientes tambien estan completos:26AA00 (140 words),
1DFC50 (48) y1E00E0 (98).26AA00 proyecta direction sobre XZ, normaliza
esa proyeccion y el vector original(1,0,1), calcula dot con productos/sumas
separados y guards de igualdad exacta a+/-1, o llama SDK acosf. Cuantiza
con floor SDK/123350, incrementa desde el midpoint0.5 y refleja con
count-rounded cuando cross.y<0. El setter26A680 conserva la actualizacion
de heading anterior a cualquier error de recursos de sprites.
1DFC50 actualiza heading antes de recargar direction, escribe f9C,
calcula axis x direction en el scratch compartido y normaliza fA8.
1E00E0 presta el axis real938FC0 y la tabla de seno, aplica la matriz
y normaliza f9C/fA8, despacha el virtual240 actual y despues recarga
graphic/heading. Con heading<count escribe f7C=(2*PI/count)*(heading+1);
en otro caso escribe+0. No confirma posicion ni llama move44.
Los slots nativos240/26C se declaran individualmente; ninguna clase parcial
se instala. El campo object+35 ya existe como heading.
512 fixtures por caller comparan12 words: heading/f7C, ambos vectores y
scratch. Se ejecutan las tablas moving reales, ambos lookups, matriz,
transform,123350,1536 floors SDK completos y1536 setters26A680.
Solo1536 llamadas acosf se sustituyen en la ABI SDK, no cuerpos de motor;
no se certifica el libm PS2 bit a bit ni todos los casos especiales EE.
La tanda independiente suma1536 PASS, ocho reportes/procesos, con1536 calls
de26AA00,1024 de1DFC50 y512 de1E00E0. Native/ASan/UBSan espacial,
SH4 estricto object, build Dreamcast y AST/ejecucion pasan. Las pruebas
nativas cubren tambien virtual240 ausente: ambos vectores ya normalizados
se conservan, pero f7C anterior no se modifica.1E0500 sigue pendiente;
estos cuerpos y sus verificadores no constituyen una partida jugable.

Los virtuales290/298/2A0 estan completos:1E2CE0 (73 words),
1E2F00 (102) y1E3490 (85). El primero copia f9C sin normalizar ni
leer scratch cuando ambos puntos son iguales; en otro caso normaliza XZ
de goal-current.298 proyecta los deltas al objetivo por modes3/4, pero
conserva el componente vertical de traveled en su longitud y devuelve0/1/2.
2A0 devuelve la pose cacheada sin consultar servicios cuando falta el par.
Con par calcula row0+step*row1, limita su Z por el28C actual y aplica
direction*candidate*step; un error posterior conserva scratch y output previo.
No se instalan tablas/clases parciales.

Ocho procesos contrastan1536 snapshots independientes de13 words,
512 por cuerpo, con posiciones XZ finitas/no degeneradas, velocidades
y multiplicadores negativos/cero/positivos, tiempos negativos/cero/positivos,
puntos alcanzados/sobrepasados y salidas tempranas nativas sin backing.
Se ejecutan los helpers y la tabla moving originales, sin hooks de motor
ni SDK.1FC3B0/1FC460 originales reservan/liberan pares y los96 bytes
de bitmap quedan limpios. Native/ASan/UBSan espacial cubre tambien el
fallo de owner/map posterior a las primeras dos escrituras de scratch.
Build Dreamcast, SH4 estricto object y AST/ejecucion Python pasan.
Esta tanda no se suma como relink completo a los34368 previos y no
certifica todas las excepciones de division EE ni gameplay1E0500.

Tambien estan completos13B3B0/1E04C0/1E04E0/13B700/2719E0,
31 words: prioridad signed-word, espera raw-float en la cadena actual,
id signed16, miembro base-1 sin acceso a objeto y miembros derivados
child[0..3]. Los indices negativos/>=4 y slots NULL son IDs-1 legitimos;
status nativo1/-1 sigue separado del valor, tambien para IDs negativos.
La tabla real4DC2D0 tiene2719E0 en2C4;4DC670 conserva13B700.
26BA00 asigna4DC2D0 durante su destructor, no prueba un constructor.
No se instala una clase parcial ni se usa un getter base como fallback.

Ocho procesos pasan2560 snapshots independientes de12 words,512 por
cuerpo, usando ambas tablas originales y cero hooks de motor/SDK.
Se compara ademas todo el backing original de objeto/cadena/cuatro hijos,
admitiendo solo la escritura exacta de espera en f1C cuando hay cadena.
Se cubren signed16, indices signed32 extremos, slots vacios y espera
con cero/menos-cero/infinitos/NaNs quietos de payload conocido.
Native/ASan/UBSan incluye indices invalidos sin objeto, fallo de objeto
con indice valido sin alterar output y vecinos de f1C intactos.
SH4 estricto, build Dreamcast y AST/ejecucion pasan. Las tandas siguen
separadas del full34368 previo y el integrador1E0500 sigue pendiente.

Se completan1B12B0 (20 words),1B8C80 (37),1B94D0 (21),
1D8FD0 (18) y1E0340 (96):192 words. La busqueda de tareas usa
records reales de56 bytes, signed-word count y primera coincidencia;
count<=0 omite su backing. El gate lee byte+32==3; el estado del
miembro lee signed-byte+25 por la consulta1C0440 existente. Un miss
legitimo no necesita records de miembro. Errores y valores negativos
siguen separados mediante status/out; las vistas prestadas no se clonan.

1E0340 calcula base+step*factor con redondeos originales, consulta el
grupo del owner por333B30 existente y despacha el70 actual antes de
los gates de tareas/miembros. Conserva ambas consultas de estado:2
devuelve+0, otro estado distinto de-1 devuelve fB0 del grupo, y-1
con requested<10 devuelve max(+0,requested) sin leer master/graphic.
Los otros casos usan el limite master/graphic original, incluidos sus
comparadores unordered.1D8FD0 es el70 real4D8E50, basado en la
longitud del vector+64/+68/+6C. Faltar70 no instala un predicate default.

Ocho procesos pasan2560 snapshots independientes de25 words,512 por
cuerpo, con copia completa del backing original tambien intacta. Se
ejecutan las tablas reales4D8E50/4DC670 y todos los helpers, cero hooks
de motor/SDK. Se incluyen64 fixtures dirigidas a requested9/10, junto
con tareas negativas/vacias/duplicadas, estados signed-byte, grupos
presentes/ausentes y velocidades/vectores finitos de signos variados.
Las pruebas Native/ASan/UBSan prueban tambien9 sin master y10 con
master ausente: el segundo diagnostica sin alterar output. SH4 estricto
object/group, build Dreamcast y AST/ejecucion pasan. No es un full
relink de34368 ni certificacion de excepciones EE o partida1E0500.

1E3650/1E3690 estan completos (16 words cada uno): seleccionan el
master+AC/+A8 real, devuelven0 sin consultar servicios si falta el
grafico y en otro caso despachan el4C actual antes de devolver1.
1024 fixtures independientes en ocho procesos usan la tabla4DC670
y279060 completo: grafico ausente o ya seleccionado, con grafico
alternativo distinto para detectar un selector equivocado. Se comparan
cinco words y todo el backing original intacto, cero hooks de motor/SDK.
Esta cobertura no certifica una animacion cambiada durante un tick.
Native/ASan/UBSan prueba tambien el4C ausente con grafico presente;
SH4 estricto object, build Dreamcast y AST/ejecucion pasan.

La tanda final relinkada de cinco familias suma9216 PASS,40 reportes
en ocho procesos:1536 heading repetidos,1536 integrator vectors,
2560 prioridad/espera/ids,2560 consultas/grupo/278 y1024 selectores.
Son7680 casos nuevos; las tandas preliminares no se vuelven a sumar.
Los34368 de la regresion completa anterior y2048 math independientes
siguen separados. Los quince cuerpos nuevos de esa tanda suman515 words.
El CDI restringido no se inspecciona, modifica, regenera ni lanza.

1E0500 tiene ahora implementacion C de su cuerpo completo de2209 words:
no se expone una fase aislada ni se instala una tabla parcial. El contexto
presta el owner world+AC, game world, registros, cache/grid, collision/tile
search, costos, workspaces compartidos, flags originales y backing de
axis/sine/scratch. Los virtuales274/294/29C se resuelven en la tabla actual;
274 ya existia y no se duplica.29C recibe ambos words originales: a2 es
el flag del endpoint, a3 es changed. En1E30A0 a2 no se usa, mientras el
parametro native force corresponde a a3, no al flag del endpoint.

1FD9D0 esta completo (18 words): count unsigned-byte en node+23,
IDsword en el payload+1C, primera coincidencia y count0 sin leer el
backing.512 comparaciones incluyen count128/254/255, IDs negativos y
payload entero intacto; el argumento a1 se extiende con signo segun ABI EE.

La primera tanda congelada suma1536 PASS/8 reportes/8 procesos:
1024 entradas1E0500 y512 auxiliares, separada de9216/34368 anteriores.
Las entradas cubren velocidad0 antes del world, waits/zero bits, resolucion
por owner world, terminales, budget/contador/wrap, pools llenos, rechazo y
liberacion del nuevo nodo/cadena, candidato y constraints changed0/1.
Los snapshots de65 words incluyen actor, cadena, nodo, vectores, bitmap,
world y contadores del owner; no hay hooks de motor ni SDK.
Solo se cuentan invocaciones dentro del tick, no constructores del fixture.

Se conserva el detalle de1E08AC..1E09BC: tras avanzar se comprueba
un waypoint y, si falla, se incrementa una vez; no se inventa un bucle
que salta todos los puntos invalidos. Sus dos limites superiores usan
map.width, incluso para Z. La prueba nativa/sanitizada usa width3/height5
y dos puntos invalidos para distinguir ambos cambios erroneos.
Native/ASan/UBSan comprueba tambien fallo274 despues de decrementar
wait, un retorno virtual invalido, deadline cero antes del lookup fallido,
retry255->0 y ownership tras rechazo. SH4 estricto object/path y ELF
Dreamcast pasan; AST y umbrales exactos de los ocho reportes pasan.

Errores nativos conservan los efectos anteriores y el pending_chain,
detached y temporary con payload vivo; el nodo de salida sigue en la lista
real del game world. Deben recuperarse antes de otra busqueda. Los
workspaces de segment/point deben ser el mismo bank, no dos copias privadas.
No se fabrica un presupuesto, una ruta, una clase ni valores para callbacks
sin binding. Tras esa primera tanda seguian pendientes las cuatro estrategias dentro del
tick, collision/yield, swaps complejos y move44/rotacion, ademas de los
constructores/bindings reales y la partida original. No es gameplay verificado.

La regresion ampliada congelada posterior suma2560 PASS/24 reportes
en ocho workers acotados:1536 repetidos,512 swaps y512 ticks con44 real.
Cada worker ejecuta las tres familias con la misma dylib, sin relink mientras
corren; las tandas preliminares y sus smokes no se suman otra vez.
512 swaps de estados4/5 y modos1/2/3 comparan snapshots de78 words:
head normalizado, parent/child, vectores, bitmap, refs y contador world.
Se ejecutan512 liberaciones reales1FC610 dentro del tick y128 commits
1FD830, incluido ciclo/pingpong y cambio de bit4. El parent se desacopla
antes de liberarlo; child sigue en slot1 y node.refs3->2. La espera positiva
del child permanece en2.0 al reiniciar, sin volver a descontar el step.
Esta cobertura usa nodos ya resueltos; no certifica el fallback del child.

El44 real de4DC670 es197E40, no266D20 directo.512 fixtures de la
entrada1E0500 ejecutan197E40->1DCFE0->266D20 completos y256
setters1DD650 reales. Los snapshots de89 words anaden posicion,
prioridad, proyecciones, attachment, tile y modo de elevacion.
Se contrasta movimiento real dentro del mismo tile, elevacion/pendiente,
cache x/z/y y timestamp del owner world, ademas del gate de attachment
que preserva posicion/proyeccion. Incluye17 pendientes y el fallback
plano fuera de tabla, modos0/1/2 y escalas signed16 positivas/negativas/
cero/extremos con wrapping de proyecciones. No hay hooks de motor/SDK.
Las APIs de fixture originales65/78 words conservan sus buffers y ABI.

Native/ASan/UBSan vuelve a pasar con seis swaps y dos casos44 permanentes:
refs, bitmaps, child wait, bitmap de pingpong y movimiento/attachment.
La proyeccion32767*(1-5) conserva short4; la liberacion terminal
1FCD90 reinicia f10 a0, no deja el indice avanzado2 del fixture.
Siguen pendientes los cambios de tile con occupancy/vision/obstrucciones,
rotacion26C y las estrategias/collision/yield integrales del tick.
No se instala una clase parcial ni se afirma partida jugable. CDI intacto.

1E04F0 esta completo: el original tiene un jump directo a1E0500 y
nop/padding, sin otro dispatch ni efecto. El wrapper nativo transmite el
mismo view y todos los resultados/errores del cuerpo; no fabrica recursos.
La regresion posterior3072 PASS/32 reportes/ocho procesos ejecuta2560
entradas1E04F0->1E0500 y512 auxiliares. Son2560 casos repetidos y512
nuevos de rotacion integrada, no se suman smokes ni preliminares.

Los512 snapshots nuevos de91 words ejecutan294/1E2E10,26C/1E00E0,
240/1DFC50,26AA00,26A680 y29C/1E30A0 completos. La direccion inicial
es+X/-X, el avance no llega al waypoint y el original gira realmente antes
de aplicar constraints. Se presta la tabla original4D3320 (2048 floats)
intacta y el axis bank938FC0 del fixture. Incluye cuatro steps, changed0/1,
grafico ausente/presente, angles0/1/8/16/255 y heading inicial0..255.
El f7C y heading discreto se comparan junto a ambos vectores y el par.
Solo acosf se sustituye en0x1141E8 como frontera SDK (768 llamadas);
el floor y los cuerpos de motor son originales completos. No hay hooks
de motor ni un wrapper de math que sustituya26C. No se certifican sprites
vivos ni cambios de animacion por esta cobertura.
Native/ASan/UBSan y build ELF Dreamcast pasan tras anadir el tail wrapper;
SH4 estricto object tambien pasa. Las APIs65/78/89 words se conservan,
con una entrada adicional91 words para las fixtures de rotacion.

La quinta familia integrada contrasta creacion/aceptacion/attach reales:
512 snapshots115 words (256 directos del modo sin colisiones y256
fallbacks grid por cache vacia). La nueva tanda congelada3584 PASS/
40 reportes/ocho procesos repite3072 previos; los smokes no se suman.
Se ejecutan 512 entradas de1FD540/1FD630/1FD770 y1024 de1FDE40 durante el tick,
256 adjunciones1FCFD0 y2561FCF40, mas512 links1FD030. Los115
words incluyen nuevo head/cadena, nodo, payload, refs y bitmaps posteriores
a la liberacion. La limpieza fuente usa a0=chain en1FC610, mientras la
API nativa recibe ademas world para los servicios globales reales.

El fallback toma game-world+7C y el cache+08 apunta al world real; el
selector lee world+66/+68 y master+58. Se usa un bank coste completo
y cache.count0: no un NULL cache ni indice de terrain negativo que
oculte los accesos originales. El mapa9x3/cached1.25/goal7.25 mantiene
los extremos dentro del footprint; found/attach_mode habilita1FCF40.
El owner budget1 permite la primera reserva,203120 incrementa a1,
y el restart corta antes de otra busqueda sin fabricar un contador.
No se certifica el buscador grid por esta ruta de cache miss.

La familia nueva usa1024 SDKmalloc y1024 SDKfree, incluida la
recuperacion posterior al tick; no quedan allocations vivas, ni foreign/
double free o uso tras free. Los cuerpos del engine/array ctor se ejecutan
completos; solo malloc/free/acosf son fronteras SDK. Los256 acosf nuevos
separados dan1024 en la tanda total. Los buffers65/78/89/91 se conservan,
con una entrada115 adicional. Native/ASan/UBSan prueba permanentemente
creacion/attach/free directo y cache-miss/budget/restart. Ambos pasan.
Las estrategias completas positivas, collision/yield y partida siguen abiertas.

La sexta familia agrega 512 ticks con cache grid positiva, seleccion
`1D20D0` y rutas completas `1D2DE0`/`1D35C0`/`1D4440`/`1FCF40`.
El mapa9x3 de terreno abierto usa una jerarquia emitida por los cuerpos
completos de inicializacion/reconstruccion: se compara primero el builder
MIPS con C y despues se presta ese estado a ambos integradores.
El objetivo se encuentra en la celda inicial; no hay expansion `1D3880`.
`1DBC70` recibe dos puntos y retorna sin consultar obstrucciones.
No se presenta esto como cobertura de frontera o suavizado con colisiones.

El snapshot2053 conserva los115 words del tick/ownership y agrega1938
words de grid: bounds, center, colas, best,96 records y todo el bank3200
bytes (incluidos sentinels de columnas). Se conservan las ABI65/78/89/91/115.
La tanda congelada4096 PASS/48 reportes/ocho procesos repite3584 previos
y agrega512; no suma los smokes. Las3584 entradas de1E04F0/1E0500 incluyen
5121D2DE0/1D35C0/1D20D0/1DBC70,1024 marcas/desmarcas1D3C70 y1024
operaciones1D42A0. La tanda total da15361FD540,20481FDE40,2561FCFD0
y7681FCF40. SDKmalloc/free2048 cada uno,SDKacosf1024; cero hooks de motor.
El interprete reutiliza el soporte EE dsrl del verificador de navegacion,
no sustituye la raiz entera de calculo ni una funcion del motor.
Dos ticks permanentes reutilizan la misma jerarquia y los88 search nodes
reciclados, sin open/closed/pending/detached retenidos. Native/ASan/UBSan PASS.
Clases/mundo/owner/ordenes/tick reales y partida jugable siguen pendientes.

La septima familia certifica la estrategia de tiles dentro de1E0500:
512 entradas completas1FF060/200B50,3072 reparaciones de heap201190,
11232 inserciones2010C0 y24480 consultas200A30. El mapa abierto9x3
va de(1,1) a(7,1), reconstruye de(1.5,1.5) a(7.5,1.5), adjunta
con1FCFD0 y continua con1DB890/1EF900,26C/240 y constraints reales.
El manager vacio prestado tiene span16/dos niveles, cuatro registros
de frontera, el mismo word-plane y workspaces compartidos; no un query stub.
El actor esta attached; esta familia no certifica traslado entre tiles.

Se corrige la ABI en produccion:1E16EC carga a0=A97F10 y1E170C
pone t3=0 antes de1FF060. A97F10 es el controller global, NO un float
de coste. La vista conserva tile como controller, elimina tile_cost y
el caller C pasa NULL igual que las512 entradas MIPS observadas.

El snapshot719 conserva115 words del tick/ownership y agrega604:
controller counters, recuentos del plano de direcciones,27 direcciones
y scores, primeros64 slots de heap (incluido padding),131 IDs/overrides,
tabla diagonal256 y27 words de obstrucciones. No afirma comparar todos
los65026 slots de heap ni todos los65025 scores. Las generaciones
240/248 reinician65025 bytes; la generacion80 coincide con el bank
inicial55 y conserva la diferencia original:20 inserciones/42 consultas,
frente a22/48. Son16 casos de esa coincidencia, no un contador corregido.

La tanda congelada4608 PASS/56 reportes/ocho procesos repite4096 previos
y agrega512; smokes/probes no se suman. Exactamente4096 entradas de
1E04F0/1E0500,768 adjunciones1FCFD0 y7681FCF40,25601FD540,
30721FDE40; SDKmalloc/free3072 cada uno ySDKacosf2560. Cero hooks
de motor y allocations nuevas recuperadas. Dos ticks Native/ASan/UBSan
reutilizan el controller con generaciones0/8 despues del reset248 y
liberan las rutas y recursos prestados. SH4 estricto y ELF Dreamcast PASS
tras la correccion de ABI. Poligonos/secondary-grid/blockers/yield,
clases/world/owner/orders/tick reales y partida original siguen abiertos.

8. Estrategia de colision positiva dentro del tick:

El escenario32 conserva `1E04F0`/`1E0500` completos y entra en
`1FE0A0`/`1E9150` mode0. `1E8CD0` produce la ruta local libre
entre1.25/1.25 y7.25/1.25; no se suplanta con una ruta fabricada.
El manager real publica su controller en+12B570. La exclusion
`1E6CB0` resuelve el actor en el registro, publica el array embebido
de64 IDs y comparte el manager con las consultas de segmento.
`1E7020`/`1E6FC0` usan bounds/workspace reales; despues de attach se
ejecutan `1DB890`/`1EF900`, rotacion26C/240 y constraints.
El camino local retorna antes de construir el bank o expandir la
frontera de poligonos: esa cobertura sigue pendiente.

El snapshot227 contiene115 words de tick/ownership y112 de estado
del controller: input bounds, query bounds, exclusiones/capacidad,
publicacion de arrays,64 IDs, estado compartido del manager/workspace
y27 words de obstruccion. Tanto este como el snapshot719 de tiles
leen el backing real del manager; se ha retirado el espejo del fixture.
No se compara todo el workspace de256 records ni todo el heap de tiles.

La tanda congelada5120 PASS/64 reportes/ocho procesos repite4608
previos y agrega512 locales. Cada uno entra exactamente una vez en
1FE0A0/1E9150/1E8CD0/1E6CB0/1E6FC0/1E7020; cero hooks de motor.
Los umbrales globales comprobados son4608 wrapper/tick,1280
adjunciones1FCFD0,7681FCF40,25601FD540,40961FDE40,
10241DB890 y15361EF900; SDKmalloc/free4096 cada uno ySDKacosf3072.
Los contadores de tiles permanecen3072201190,112322010C0 y24480200A30.
Dos ticks Native/ASan/UBSan verifican reset/reuso de bounds/exclusiones/
query workspace, ruta real y cleanup. SH4 estricto, ELF Dreamcast y
AST Python3.9 PASS. Los ocho workers terminaron con exit0.
No se instala una clase parcial ni se certifica gameplay; el CDI
restringido permanece intacto.

9. Expansion del grid primario dentro del tick:

El escenario33 presta otra jerarquia emitida y comparada con el
original,10x3. Start1.25/1.25 y target9.25/1.25 fuerzan una expansion
real1D3880; el target8.25 aun marca la celda inicial por la tolerancia
original y no sirve para certificar expansion. El resultado conserva
tres puntos: start,portal8.5/1.5 y target. `1DBC70` ejecuta
1EE350/1EE910 y conserva el portal ante el borde reservado. No se
retoca el motor para obtener una ruta intuitivamente mas corta.
Despues del attach1FCF40 el tick para por1E02D0: esta familia no
certifica un avance44 ni rotacion/constraints posteriores.

512 snapshots2053 comparan tick/ownership y el estado completo del
grid ya usado en la familia6. Hay exactamente5121D3880,5121EE350
y5121EE910 en esta familia; los records de manager no forman parte
del snapshot2053. Dos ticks Native/ASan/UBSan reutilizan la misma
jerarquia, conservan los tres puntos y recuperan los88 search nodes,
las rutas y los recursos del manager ancho real.

La tanda congelada actual suma5632 PASS/72 reportes/ocho procesos:
5120 repetidos y512 nuevos. Los umbrales agregados son5120
wrapper/tick,10241D2DE0/1D35C0/1D20D0,20481D3C70,
5121D3880,12801FCFD0 y12801FCF40,40961FD540,51201FDE40;
SDKmalloc/free5120 cada uno ySDKacosf3072. Los contadores de tiles
y colision local de la familia8 permanecen iguales. Cero hooks de
motor; todos los workers terminaron con exit0 y se agregaron.
Native/ASan/UBSan,SH4 estricto,ELF Dreamcast yAST Python3.9 PASS.
Grid secundario,poligonos con blockers,yield y bindings de runtime
siguen abiertos; no hay una partida original jugable ni cambios al CDI.

147BD0 y150CE0 portan completos el filtro/cola comunes: el primero
requiere owner.state2, consulta ids signed16 con counters signed-word
y conserva los casos699/507/506. El segundo crece en un record, copia
solo los campos vivos, reinicia padding+06/+07 y conserva el wrap de
los bytes de count/capacidad, incluso al asignar256 records.
151E70 solo decrementa el contador f3A;196500 no usa269060, que
ademas altera el registro RGE. La liberacion derivada conserva el
decremento aunque una notificacion nativa posterior falle.

196AD0 ejecuta el147BD0 compartido por las tablas de estado reales;
solo estrecha los primeros3 argumentos para ese dispatch. El owner
recibe los words completos y699 se omite solo al comparar el word
completo. Las capacidades nativas de dispatch incorporan vt+168 de
objeto y vt+118 de jugador, manteniendo el orden de miembros existentes;
no se construye ni instala una tabla PS2 parcial. El binding RGE real
selecciona el no-op147FC0; TRIBE debe usar su2E2050 aun pendiente.

16640 comparaciones MIPS en6 shards pasan:4096 por147BD0/150CE0/
196500/196AD0 y256 de151E70. Se usan las tablas originales4DC670,
4D9C60 y4D79A0, sin hooks de motor. Solo malloc100730/free100670
son fronteras SDK;100630 y117CAC se ejecutan originales. El CPU del
verificador incorpora PCPYH/PCPYLD comprobados por lanes, sin sustituir
memset; el maximo medido de crecimiento necesita11737 instrucciones.
Tambien pasan Native/ASan/UBSan, regresiones TRIBE/registro/acciones,
SH4 estricto y build integrado. No certifica gameplay ni el owner TRIBE.

1D20D0/1D7BF0/1D7BB0 conservan completos el comparador y seleccion
del cache de grids de path. No se reutiliza334F00: para counts iguales
se compara cada float por valor, incluyendo cero signed y NaN no reflexivo.
Los counts DISTINTOS producen1 sin leer arrays, una peculiaridad original
confirmada primero por ejecucion MIPS y conservada en el port.
El cache devuelve el primer record que cumpla esa regla; el wrapper usa
el selector signed16 master+58 y las tablas reales world+68/+66.
Queries NULL/no positivas y masters NULL no acceden al cache/world.
Solo los slots realmente visitados requieren backing nativo, conservando
un match temprano aunque un slot posterior no tenga backing.
24576 comparaciones sin hooks pasan en6 shards (8192 por cuerpo), con
Native/ASan/UBSan, SH4 estricto y build integrado. Las vistas prestadas
no construyen ni inicializan un grid, ejecutan A* o instalan una clase.

1EE130/1EE350/1EE070 portan completos los obstaculos temporales de una
consulta. El alta hace XOR80 antes de reservar, usa el pool real y el
append compartido con1EDA80, conserva geometry+30..3C y publica el head
despues del append. El setup mantiene las comparaciones float ordenadas
originales, expansion por radio, conversion123350 y clipping independiente
de cada bound. La retirada captura next antes de devolver el record al
LIFO, restaura mediante XOR y decrementa el contador con wrap; no infiere
el count ni lo fuerza a cero. Errores conservan las mutaciones anteriores.

12288 snapshots MIPS sin hooks pasan en6 shards:2048 altas directas,
4096 setups y6144 retiradas. Cada snapshot compara18 words de metadata,
256 casillas, el prefix de512 records,21 headers y4032 slots de backing;
no se afirma comparar los20000 records completos en esta tanda.
El fixture conserva los indirections reales del pool+138810/+138814 y
la jerarquia original de los mapas8/16. El maximo medido son71675
instrucciones por cuerpo, sin sustituir memset ni callees de motor.
Tambien pasan Native/ASan/UBSan, SH4 estricto y build integrado, mas36
snapshots completos de regresion tras compartir el append de1EDA80.
El wrapper1DB890 y smoothing1DBC70 quedan contrastados en las tandas
siguientes; el integrador1E0500 sigue pendiente. Estos componentes no
construyen un gestor ni conectan gameplay.

1DB890 conserva completo el contexto de segmento: instala los resultados
y hits compartidos con cap25, usa lista externa positiva o su ID propio
signed16 en gp-7568, activa radio master.size_x*factor y aplica32 costes.
Clama LOCALMENTE start/end[0]/[2] al mapa del juego, distinto del mapa del
manager/owner, con el0.1f original y las comparaciones ordenadas para NaN.
Los vectores de entrada no se escriben. Solo low8(temporaries)==1 ejecuta
setup1EE350 y retirada1EE070; la consulta1EF900 y su geometria son reales.
Al terminar desactiva/borra radio, pero conserva filtros/resultados.
Un error conserva las mutaciones anteriores, sin rollback inventado.

Los addiu signed del ELF fijan hits en939040, IDs en9391D0 y el spill
en9393D0. Desde938FD0 hasta93903C hay28 words de records: los cuatro
words siguientes son hit0, NO cuatro punteros adicionales independientes.
El nativo usa28 referencias tipadas y25 hits, sin reinterpretar floats/IDs
como punteros host ni truncarlos. El layout corregido vuelve a pasar
8300 casos geometricos y1640 composiciones jerarquicas/point/vt reales.

1DBB80 limpia solo el contador.1DBB90 inserta primero el parent y luego
los children type80; su check de128 es POSTERIOR al append del child.
Con count127 puede escribir ID128 y llegar a129. Se exige backing
prestado explicito para ese word adyacente; no se inventa un banco privado
ni se atribuye un propietario al9393D0 desconocido. Backing corto se
diagnostica antes del spill conservando el parent/count128.1DBE50 solo
redirige un type80 con f130 noNULL; en otro caso devuelve self.

20736 casos MIPS completos pasan en6 shards:4096 segmentos,256 resets,
8192 appends y8192 redirects. Los segmentos comparan12721 words finales,
incluidos el snapshot temporal de12561 words,28 resultados,25 hits,
manager/geometria, filtros e inputs. No hay hooks de motor ni SDK.
El maximo medido son283697 instrucciones por contexto completo: el limite
provisional262144 del verificador era insuficiente, no un fallo del port.
Pasan Native/ASan/UBSan, SH4 estricto y build integrado con el layout final.
El modelo FPU sigue siendo IEEE float32, no certificacion de excepciones EE.
El fixture enlaza vistas prestadas y no ejecuta un constructor de mundo,
instala clases/ordenes ni certifica una partida original jugable.

1EE910 porta la consulta booleana de primer obstaculo. Comparte filtros,
bbox y recorrido con1EF900, pero NO vincula un banco/count de resultados:
fuera de bounds retorna1 sin1EF450 ni escrituras en records reservados.
1EEEA0/1EF180 retornan0 al agotar la celda y1 al primer record aceptado.
Los filtros, allow-list40, exclusiones y dispatch virtuales mantienen su
orden; el contador de hits previamente instalado sigue observable, incluidos
sus aliases.1F0A10 ordena bounds y prueba geometry0..3;1F1190 conserva
el orden y prueba geometry4..7. Ambas terminan en el primer edge que
intersecta, mientras collect-all sigue visitando los cuatro. El detalle
original calcula la interseccion sobre la diagonal del record, no ese edge.

20480 casos MIPS pasan sin hooks:2048 por geometria,8192 por1EE910
y4096 por cada scanner. Los fixtures ejecutan los cuerpos reales13B6F0,
271500,202B90 y26AD20, sin comparar NaN solo por categoria en esta tanda.
Un fixture de edificio con player-1 accedia al backing anterior a PLAYERS;
se corrigio a indices con backing real, no mediante un resultado inventado.
Los virtuales ejercitados no reconstruyen el lookup durante la consulta;
no se certifican callbacks arbitrarios que sustituyan la jerarquia.

1FD6F0 elimina un vector de12 bytes. Index negativo no accede al node;
el count+20 se lee signed-byte y fuera de rango es un no-op. Decrementa
antes de desplazar y no limpia el tail. Eliminar el ultimo no requiere
vectors; storage ausente con desplazamiento diagnostica despues del decremento.
4357 snapshots de400 words pasan sin hooks, incluidos todos los campos
normalizados,128 vectores fisicos y dos vectores guard, con payloads NaN
intactos. El maximo medido son1905 instrucciones; los faults NULL originales
se cubren como errores parciales nativos, no como ejecuciones MIPS exitosas.

1DBC70 conserva completo el suavizado original. NULL self/node o count
signed-byte<3 no acceden a las vistas. Instala el ID signed16 en gp-7558,
distinto de los IDs de segmento/point, y radio master.size_x sin factor.
Usa los32 costes reales del owner/world. Cada iteracion hace cuatro getters
antes de1EE350 y otros cuatro despues, leyendo componentes0/2 de scratch
distintos.1EE910 usa flags40, player-2 y allow-listNULL/count0.
Low8==1 conserva el intermedio y avanza ambos indices; si no,1FD6F0
retira first+1. No clampa al mapa del juego ni recalcula la longitud f10.

1EE350 ACUMULA los temporales entre iteraciones. Su mask es
(flags&255)|80 y solo inserta cuando (tile&mask)==0: tile0 no significa
transitable; con costes positivos y mask7, tile1 es permitido y tile8 no.
El bit80 previo evita otra insercion y se conserva. Solo al finalizar
1DBC70 desactiva radio y llama1EE070 sobre toda la cadena. Errores dejan
filtro/radio/temporales y mutaciones del node anteriores, sin rollback.
El estado1/-1 del nativo no se compara con v0: el cuerpo original es void.

4096 composiciones pasan en6 shards sin hooks de motor ni SDK. Comparan
13121 words finales: snapshot temporal completo,512-record prefix,21 cells/
4032 slots,28 resultados,25 hits, filtros, inputs y node completo con
128 vectores y dos guards. Se ejecutan14934 setups/consultas,119472
getters y862 retiradas de puntos. El maximo medido son393995 instrucciones.
Pasan Native/ASan/UBSan, SH4 estricto y build integrado; tambien vuelven
a pasar8300+1640 regresiones geometricas/jerarquicas y20736 de contexto/IDs
tras compartir helpers y ampliar el workspace. FPU IEEE float32, no
certificacion de excepciones EE, clases completas,1E0500/34FDC0 o gameplay.

Un caso limite no se presenta falsamente como equivalente que termina:
con columnas vacias y ultima fila INT32_MAX, el bucle exterior MIPS sigue
iterando y hace wrap indefinidamente. El nativo lo diagnostica, igual que
storage corto y bounds no vacios fuera del mapa, antes del callback.
Hay regresiones nativas para esos errores y para fallo del callback.
La insercion y retirada jerarquicas ya estan contrastadas mas abajo;
el path manager completo sigue pendiente. Estas vistas no construyen ni
instalan el gestor en una clase de mundo.

Su pool de records ya tiene el setup real `1F1ED0`, con los callees
`1F20E0`/`1F21E0`, y las entradas completas `1F2320`/`1F24A0`.
El record original de64 bytes tiene referencias tipadas nativas a objeto
y siguiente; no se truncan punteros host/SH-4. Su layout sigue siendo64
bytes en32 bits, comprobado al compilar SH-4; en host las referencias crecen.
El wrapper nativo posee el almacenamiento y lo libera sin destruir objetos
prestados. No se presenta ese ciclo de vida como destructor PS2 completo.

Se conserva una peculiaridad esencial del almacenamiento original:
`117CAC` es memset, no malloc. El setup utiliza las tablas fisicas de dos
punteros en self+00 y dos tamanos en self+08 y el buffer embebido de20000
records en self+10. La capacidad logica original sigue siendo1. El primer
chunk usa10000 records y el crecimiento5000, pero AMBOS apuntan al mismo
buffer y cada alta de chunk borra los20000 records completos, incluidos
los anteriores aun referenciados. No se inventan bloques independientes
ni una ampliacion que conserve datos que el original borra.

El allocator prioriza la free-list LIFO y deja intacto el next del record
extraido, el payload y los cursores secuenciales en esa ruta. Sin libres
consume el chunk por indice y cambia al siguiente, pasando a-1 al agotarse.
La devolucion solo cambia next/free-head/available. Tamanos nativos fuera
de1..20000 y estados corruptos se diagnostican. Un tercer chunk pisaria
las tablas embebidas originales; se rechaza sin modificar el pool.

Coinciden 66 snapshots completos de escalares, tablas, free-list y los20000
records, mas15024 punteros devueltos, con el setup10000+5000 real y pools
pequenos que fuerzan LIFO/growth. Se comprueba expresamente el borrado de
records vivos y del ultimo record fisico, asi como payloads y bits float
opacos conservados al devolver/reasignar. Los cuerpos MIPS se ejecutan
completos con solo shims de memset y printf/IO. Native/ASan/UBSan/HAL/SH-4
y diferencial combinado fresco correctos. Esto no instala el pool en una
clase de mundo ni completa el path manager.

Los bytes originales `master+82/+83` ya llegan desde Genie11.5 a los
masters nativos como `obstruction_kind`/`obstruction_category`. Las lecturas
en `1C6238`/`1C6260`, dentro de `1C5E50`, se comprueban con los lectores MIPS
reales de los8183 masters de las14 civilizaciones; no se asignan defaults
por tipo de unidad.

El cuerpo completo `1EDA80` inserta/actualiza records en la jerarquia.
Conserva el gate de ambos bytes, el alta del plano solo para kinds1/2,
el retorno temprano de kind1, el record latcheado ANTES del callback y
la recarga posterior del master/posicion. Kind2 guarda shape3/rectangulo,
kind3 shape2/rectangulo y kind5 shape2/centro/radio/cuadrado/bounds;
otros kinds no cero retornan0 DESPUES de modificar membresia/kind, sin
inventar geometria. Los bytes de direccion solo cambian en las transiciones
originales2/3 y5. El epsilon real es la palabra`358637BD` (1e-6f), no0.01f.

La vista nativa tipada posee1365 headers y un backing compartido de262080
slots. Reproduce los6 niveles posibles y su lookup, no arrays independientes
por celda. La primera capacidad192 apunta al chunk fijo y lo borra; los
crecimientos siguientes solo suman192. Una celda de194 records invade la
siguiente: inicializar esta borra la cola compartida y su primer append
reemplaza el slot192 de la anterior, mientras el193 quedaNULL. Se conserva
ese alias; no se inventa una realocacion que lo evite. Los movimientos
retiran mediante swap-last, actualizan el slot del record movido y no
limpian la ultima referencia obsoleta. Las referencias al objeto/pool son
punteros nativos prestados, incluido `object+50`, no direcciones PS2 truncadas.

Coinciden3007 snapshots completos de retorno/objetos/masters/owner/mundo/
plano/pool de20000 records/1365 headers/backing completo y6 layouts contra
MIPS. La referencia ejecuta `1ED3C0` ENTERO, con los cuerpos reales de
`1E6340`/`1E6400`/`1E70F0`, constructor SDK de arrays`1004E0`, constructores
`1E6530`/`1FD400`, setup del pool y sus4 reservas. No se fabrican las mismas
formulas en ambos lados ni se sustituyen callees del juego. Solo malloc,
memset y printf/IO tienen shims de plataforma. Se cubren todos los256 kinds,
skips, transiciones, IDs/players con signo, bits float opacos/NaN, epsilon,
recargas tras callback real`1ECFC0`, swap y alias entre chunks.

La retirada completa `1EDF20` NO comprueba category: kind0 omite, kind1
solo limpia el plano y kind2 lo limpia antes de continuar. No lee owner.
A diferencia del alta, consulta `object+50` DESPUES del callback; si este
lo borra, retorna0 sin retirar el record anterior. `1EE780` hace swap-last,
decrementa con wrap el contador`manager+12B440` si f07==ED y devuelve a
la free-list LIFO con`1F24A0`. No borra payload, active, geometria, el slot
obsoleto ni el puntero del objeto; solo el padre`1EDF20` pone este aNULL
tras una devolucion completada. Coinciden1345 snapshots completos usando
altas MIPS reales previas, todos los256 kinds con category0/ownerNULL,
callbacks reales y el contador en cero/INT32_MIN.

Native/ASan/UBSan/HAL/SH-4 y corpus diferencial completo frescos pasan con
ambas cadenas. Las guardas nativas diagnostican storage/membresia corruptos,
geometria fuera del backing y errores de callback/pool, sin deshacer efectos
previos. Crear/liberar la vista no son`1ED150`/`1ED3C0` ni sus destructores:
no construyen mundo/path manager, instalan clases/vptr/callbacks ni consumen
las4 reservas; la fixture las consume explicitamente para contrastar.
Siguen pendientes la integracion en clases completas, el movimiento y
la partida original jugable.

`tests/ps2_campaign_test.c` (`make test-campaign test-campaign-sanitize`)
lee las 5 campanas del disco real (6, 6, 6, 6 y 7 escenarios), abre los 31
escenarios por la puerta de version, comprueba la entrada 7 de Wallace
fuera de su slot, los limites de los ficheros en memoria y las reglas de
desbloqueo.

### Servicios que no se simulan como portados

La UI actual crea un adaptador privado para el bucle y renderiza los fondos
mediante su backend PVR. **No construye un RGE_App/TRIBE_App de partida**:

| Entrada no disponible | Comportamiento del port |
| :--- | :--- |
| Constructor base `0x00184340` | Error explicito y `NULL`, no `memset` presentado como constructor original. El constructor derivado propaga el fallo. |
| Registro de pantalla `0x003000B0` | Error y cero, no exito constante. |
| Carga de `SMENU` / `MULTIM` (`0x00300C90` / `0x00300C60`) | Error y cero. No se cargan ni se intentan ejecutar overlays MIPS en SH-4. |
| Transiciones dependientes | Propagan los errores de carga/registro en lugar de devolver exito. |

El indicador anterior `units_verified` se sustituye por `units_linked`,
tanto en las pruebas como en Opciones. Es un recuento de fuentes enlazadas:
las pruebas solo ejecutan los caminos concretos que comprueban.

### Menus provisionales y lecturas al navegar

El panel negro, las listas y la fuente BIOS de las capturas pertenecen al
adaptador DC, no a los controles originales. Se contrastaron las
definiciones `bina` del Archivo 1:

| Definicion | Fondo | Paleta | Botones |
| :--- | ---: | ---: | ---: |
| `50051` (un jugador) | `50100` | `50532` | `52064` |
| `50251` (Juana) | `50235` | `50243` | `50259` |
| `50258` (Wallace) | `50242` | `50250` | `50266` |
| `50267` (campanas) | `50232` | `50268` | `50269` |

Estos recursos describen apariencia. La creacion, posicion y gestion de los
controles sale de los constructores citados en la fase 3 (menus originales);
los `.sin` aportan fondo, paleta, botones y colores.

Todas las pantallas comparten un estado residente (`hal_menu_state`) con una
cache de recursos (`.sin`, paletas, fondos y SLP decodificados una vez, < 3,5 MB).
`dc_decomp_verify_screens` compone cada pantalla y cada foco, exige cambios
visibles por foco y falla si una segunda pasada de navegacion recarga algun
recurso.
Esto verifica la eliminacion de la lectura/decodificacion repetida, no
una latencia final de entrada. En Dreamcast el HAL registra por la consola
serie `screen=… focus=… redraw=… ms` en cada recomposicion.

En la comprobacion en vivo se pudo observar la ventana de Flycast, pero
`pressKey` fue rechazado por la proteccion de foco/restauracion. No se
probaron otras vias de entrada ni se cambiaron ajustes de macOS.

### Pruebas y reproduccion

`tests/ps2_app_runtime_test.cpp` reproduce tres fallos previos (salida 134
en cada uno): tabla incompleta, mensaje procesado con cola vacia y layout
LP64 incorrecto. Comprueba los pares originales, la excepcion de Enter,
supresion/liberacion, omision por pretraduccion, salida normal/pospuesta,
cola vacia y persistencia de estado entre drenajes. Tambien compara los
156 bytes de la tabla contra el `PT_LOAD` del ELF proporcionado.

```sh
source "$HOME/dctools/kos/environ.sh"
make test-runtime test-runtime-sanitize
make -j"$(sysctl -n hw.logicalcpu)" test-hal test-hal-sanitize \
  test-campaign test-campaign-sanitize test-group test-group-sanitize \
  test-tribe test-tribe-sanitize test-tribe-registration test-tribe-registration-sanitize \
  test-spatial-delete test-spatial-delete-sanitize test-terrain test-terrain-sanitize \
  test-action test-action-sanitize test-event test-event-sanitize \
  test-technology test-technology-sanitize test-live-world
python3 -m unittest discover -s tests -p test_decomp_manifest.py -v
make -j"$(sysctl -n hw.logicalcpu)"
make disc
```

`tests/decomp_hal_test.c` exige que las entradas no portadas fallen y que
las comprobaciones de UI/ABI/SLP/entrada sigan funcionando con el adaptador
nativo. Estas pruebas no ejecutan el motor de una partida original.

`tools/decomp_manifest.py` genera `build/decomp_link_report.json`: cada fuente
queda clasificada por alcance del escaneo, ASM/MMIO, fallo de compilacion,
datos estaticos, simbolos duplicados, dependencias sin resolver o seleccion
en el cierre. Incluye diagnosticos y simbolos concretos; **no** contiene un
porcentaje de portado ni considera implementado un modulo por enlazar.

El generador distingue simbolos debiles Mach-O mediante `nm -m`; el formato
resumido de macOS los mostraba como `T` y descartaba incorrectamente el
lector de raton por duplicado. Tambien reconoce `fputs` y `bzero` como
servicios de libc, incluidas las llamadas generadas por el compilador.
Dos regresiones reproducen
el analisis incorrecto de simbolos y el fallo silencioso de `nm`.
El informe se conserva incluso si falla un enlace; el manifiesto solo se
actualiza despues de pasar ambos. Las pruebas HAL reconstruyen sus archivos
desde el mismo manifiesto, con dependencias de cabeceras, tanto normalmente
como con ASan/UBSan, sin reutilizar objetos antiguos con otro layout de MSG.

### Clase de accion unificada y cadena de actualizacion de objetos

Todas las acciones del pool `0x1095560` (stride 0x88, 1000 entradas, init
`366F40`/`366F60`) comparten la vtable `0x4DF5A0`. Los slots vt1C, vt24, vt30,
vt34, vt38, vt3C, vt4C, vt5C, vt64 y vt68 son switches sobre `kind` (+04)
hacia 32 kinds activos (mas 6 kinds ociosos `2, 6, 7, 0xA, 0xB, 0x14`);
vt34/vt38/vt3C/vt4C/vt68 caen por defecto en `13BD30`/`13BD40`/`13BD50`/`13C250`/`13B820`.
Los constructores de la factoria TRIBE `27FF20` no escriben vptr: solo fijan
`kind` y payload tras `13B740`.

Los cinco slots `vt30` (`346050`), `vt34` (`345C60`), `vt38` (`3473D0`),
`vt3C` (`346440`) y `vt5C` (`346830`) estan cableados de forma directa al 100%
sobre los 32 kinds activos; `vt4C` (`346FF0`) incluye `3504D0` y `34A3B0`
(kinds `1`/`9`); ademas, los 11 kinds nucleares (`1, 3, 4, 5, 8, 9,
0xC, 0xD, 0x15, 0x65, 0x66`) tienen portado su ciclo `vt24`/`vt64`/`vt68`
completo. La jerarquia completa de actualizacion por tick `367CD0` cubre ya los
siete tipos (`0x0A`, `0x14`, `0x1E`, `0x28`, `0x32`, `0x46`, `0x50`) junto con la
factoria de tareas (`138F90`, `27FF20` y sus 35 constructores en `ps2_action_factory.c`)
y el snapshot `14BD20` (`ps2_behavior.c`). La verificacion diferencial contra
`AGE2.ELF` en R5900 (`build/actions_verify/verify_actions_update_mips.py`)
pasa `2700/2700` casos bit a bit (`2560` base + `69` de Hito A + `71` de Hito B:
`268F50`, `268FB0`, `1962A0`, `197CB0`, `197CC0`, `274C90`, `1960D0`, `197F40`),
pasan las suites host/ASan/UBSan (`test-live-world`, `test-hal`, `test-campaign`,
`test-action`, `test-tribe` + variantes `-sanitize`) y `tests/test_decomp_manifest.py`,
y el binario SH-4 `aoe2dc.elf` (`text=859917`, `data=9244`, `bss=115160`,
`dec=984321`) genera `build/aoe2dc.cdi` (`135,414,199` bytes).

| Fichero | Kind / funcion |
|---|---|
| `ps2_action_dispatch.c` | switches `4DF5A0`: `3454A0` (vt1C), `345880` (vt24), `345C60` (vt34), `346440` (vt3C), `346FF0` (`3504D0`/`34A3B0` en vt4C), `346C10` (vt64), `3450C0` (vt68); defaults `13BD30`, `13C250` |
| `ps2_action_factory.c` | despachadores `138F90` (RGE) y `27FF20` (TRIBE), `365FA0` y 35 constructores de accion |
| `ps2_behavior.c` | instantanea/asignacion de comportamiento `14BD20` |
| `ps2_action_move.c` | dispatcher vt30 `346050` (32 kinds activos directos); 1 `34FDC0`, 0x15 `34E4E0`, 0xD `13BE90` |
| `ps2_action_core_a.c` | vt24/vt64/vt68 de kinds 3, 4, 5, 8, 9: `34A680`, `34A780`, `34A630`, `34B7D0`, `34B830`, `34BFA0`, `34C180`, `34E7F0`, `34EB20`, `34E7B0`, `348300`, `3484E0`, `348190` |
| `ps2_action_core_b.c` | vt24/vt64/vt68 de kinds 0xC, 0xD, 0x15, 0x65, 0x66: `350650`, `3506E0`, `34E230`, `34E400`, `34E470`, `3523F0`, `352460`, `352360`, `35DA00`, `35DB90`, `35D8A0` |
| `ps2_action_k3.c` | 3: `34AB60`; 4: `34BA30`, `34BBA0` |
| `ps2_action_gather.c` | 5: `34CA90`, `34DDD0`, `34DF70` |
| `ps2_action_missile.c` | 8: `34EF30` y helpers `2683F0`, `1DD6D0`, `1D8800`, `33D590`, `367560` |
| `ps2_action_attack.c` | 9: `348930`, `3484B0`, `349800`, `34A340`, `1962D0` |
| `ps2_action_make.c` | 0xC: `350890`, `350C60`, `350CD0`; 0x66: `35DC40`, `35E310` |
| `ps2_action_build.c` | 0x65: `352DA0`, `353440`, `353480` |
| `ps2_action_k67.c` | 0x67: `363680`, `363810`; 0x68: `3558E0`, `356380`, `356680`, `3562B0`; 0x69: `359AB0`, `35A080` |
| `ps2_action_k6A.c` | 0x6A: `360700`, `360E20`, `360EB0`, `360FA0`; 0x6B: `351530`, `351700`, `351C80`, `352000`, `352110` |
| `ps2_action_k6E.c` | 0x6C: `356ED0`, `356F80`; 0x6E: `35B0E0`, `35C3A0`, `35C580`; 0x6F: `364490`, `364B30`, `364C40` |
| `ps2_action_k7A.c` | biyeccion `2784D0`/`278530`; 0x78 `366510`; 0x79 `357330`; 0x7A `357EE0`, `3590B0`, `3592E0`, `347C30`, `359540`; 0x7B `35CC10`, `35CDE0` |
| `ps2_action_k7C.c` | 0x7C: `35FE20`, `35FF60`; 0x7D: `365210`, `365650`; 0x83: `35F600`, `35F700`, `35F8B0`; 0x84: `35E7C0`, `35ECE0`, `35EDA0` |
| `ps2_action_k87.c` | 0x85: `356900`; 0x86: `365BA0`, `365ED0`; 0x87: `353C10`, `3544E0`, `3546A0`; 0x88: `35D1D0`, `35D5A0`, `35D660`; 0x95: `361BF0`, `362A00`, `362BE0` |
| `ps2_object_update.c` | vt30 generico `367CD0`; `2660C0` (0x0A), `151C80` (0x14), `1DD700`/`1DD780`/`1FCC40` (0x1E), `13AA80` (0x28), `196610` (0x32), `2734F0` (0x46), `26D010` (0x50), `280680`/`270450`/`35D7C0`/`270660`, `331990`/`3319B0`, lista `1392C0` |
| `ps2_tracker.c` | rastreador por jugador/clase `3278E0` (gp-0x72B0) |
| `ps2_combat.c` | carga de tablas estaticas de `AGE2.ELF` (`atan_table`, `half_sine`, `diagonal_costs`), formulas de combate (`1960D0`, `274C90`, `195F40`, `274320`, `195DD0`, `195660`, `1D8650`), rango/visibilidad/giro (`1962A0`, `197CB0`, `197CC0`, `197F40`, `1DCB30`, `1DCC50`), rastros/busqueda (`266780`, `1DCA30`, `1EC080`, `3499D0`, `1C2680`, `139730`, `13A870`) |
| `ps2_triggers.c` | evaluador en vivo de triggers/condiciones/efectos de escenario cada 250 ms (`cond 1,3,4,5,6,10,11,19`, `eff 1,2,6,8,9,11..16,18,20`), banner de instrucciones/objetivos y estado de victoria/derrota (`outcome`) |
| `ps2_live_world.c` | mundo vivo en 16 MiB (`sizeof=2252824`, `heap_free=4584192` antes de reservar en `wallace_scn1`): instancia escenarios completos (`wallace_scn1` 1647u, `joan_scn1` 2199u) con terreno [168], `sound_slots[512]`, comportamiento `276D50`/`2C2DC0`, selector `ps2_func_305F30`, `ps2_func_13A280`, produccion (`ps2_live_world_train_unit`), construccion (`ps2_live_world_place_building`), caja de seleccion (`ps2_live_world_select_box`), `ai_auto_combat_scan` por LOS y `audio_events` |
| `dc_live_play.c` | renderizador isometrico PVR RGB565 con niebla LOS (`ps2_func_1378C0`), cache LRU SLP (`LP_MAX_BLOBS=48`, `LP_MAX_FRAMES=64`) y HUD original de `interfac.drs` (barra superior SLP `56200+civ`, panel inferior SLP `56213+civ`, minimapa isometrico en rombo), dialogos originales (Menu, Objetivos, confirmacion de salida, Victoria/Derrota sobre los pergaminos SLP `56232`/`56238`) con textos de la tabla de cadenas PS2, seis comandos de construccion con iconos originales SLP `50705` en dos filas y comandos de entrenamiento como texto hasta recuperar el formato de iconos de unidades, desbloqueo de campana (`ps2_func_342C30`) y bucle mando/raton tras liberar graficos del menu. Conserva el area logica PS2 640x448 centrada (y=16) en salida 640x480; los graficos compuestos de edificios se eligen con una heuristica porque no se ha recuperado la regla PS2 |

### Hito C completado y alcance restante
- **C1 (triggers, objetivos y desbloqueo de campana):** `ps2_triggers.c` evalua en tiempo real los triggers reales del escenario y actualiza `instruction_text`, `objective_text`, `outcome` y diplomacia; `dc_kcet_hal.c` invoca `ps2_func_342C30` al ganar un escenario y guarda el progreso en dos paquetes VMU alternos, con formato versionado, CRC y selección de la generación válida más reciente. Eliminado el aviso `ps2 sound: invalid func_261ED0 sound lookup` al enlazar `sound_slots[512]`.
- **C2 (HUD tactico y produccion/construccion):** `dc_live_play.c` incorpora el minimapa isometrico original (clic/pulsacion recentra la camara), seleccion por caja arrastrando `A`, filas de comandos para entrenar unidades (`ps2_live_world_train_unit` + `ps2_func_270660`) y construir edificios con previsualizacion y progreso (`ps2_live_world_place_building` + `kind 0x65`), incluyendo almacenamiento de poblacion (`res[4]`). La distribucion exacta del HUD de PS2 y los iconos de comando 36x36 no se han recuperado: el constructor de pantalla usa MMI que capstone no desensambla.
- **C3 (combate automatico):** `ai_auto_combat_scan` ordena por LOS (`ps2_func_13A280`, con ciclo de comportamiento `ps2_func_276D50` y combate `ps2_func_195DD0` corregido contra `0x195E04` de `AGE2.ELF`). El audio sintetico se elimino por no ser original.
- **Verificacion en vivo en Flycast 16 MiB (`Dreamcast.RamMod32MB=no`):** `wallace_scn1` completa `LIVE_AUTOTEST: ok=1 spawned=1647 skipped=0 moved=3.16 triggers=1 banner=1 elapsed_ms=6221 fps=38.6 blobs=3` con `heap_free=4584192` bytes y captura visual verificada sin solapamientos en HUD/banner/minimap.

### Pulido posterior pendiente

1. Ejecucion completa de scripts `.per` de IA estrategica e investigacion de
   tecnologias/mejoras en edificios durante la partida.
2. Completar y validar el audio original en AICA. Los efectos compartidos,
   voces civiles 6281..6342, las ocho pistas KDT1 de partida y el stream
   `0x3004` del menu principal estan integrados. `0x3005` aparece en el overlay
   original de lobby, que no esta portado. La auditoria de `DATA.CAT` y la
   tabla Genie 170 confirma que 1.014 IDs de muestra no tienen un cue `tvag`
   equivalente en los recursos PS2; no se les asigna audio inventado. Falta
   comprobar el loop del stream y escuchar la mezcla en Flycast o Dreamcast.
3. Validacion visual prolongada y del guardado VMU en consola Sega Dreamcast
   real.

**Estado: Hito C implementado — escenarios de campana/tutorial jugables con triggers, minimapa, produccion/construccion, combate automatico por LOS, HUD y dialogos originales y desbloqueo de campana (`ps2_triggers` + `ps2_live_world` + `dc_live_play`). La ultima reescritura de la interfaz (solo contenido original) esta verificada en host y en CDI; la comprobacion en Flycast/hardware esta pendiente.**
