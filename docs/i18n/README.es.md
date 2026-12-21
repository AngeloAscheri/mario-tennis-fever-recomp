# mtf-recomp (Español)

**Recompilación estática de *Mario Tennis Fever* (Nintendo Switch 2) a un programa nativo de PC.**
[English](../../README.md) · [Hoja de ruta](../roadmap.md) · [Notas de investigación](../research.md) ·
[Cómo contribuir](../../CONTRIBUTING.md)

> [!IMPORTANT]
> **No se incluye ningún archivo del juego, ni se incluirá nunca.** Necesitas tu propia copia de *Mario Tennis Fever*,
> volcada de tu propia consola. Todo lo que se genera a partir del juego se crea en tu máquina, desde tu volcado, en
> carpetas ignoradas por git.

## Qué es

Seguimos el enfoque de [mkw-recomp](https://github.com/adriadam10/mkw-recomp) y
[DKB Recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp): el código AArch64 del juego se traduce a C **antes de
ejecutarlo** y se compila para tu CPU, sin emulador, intérprete ni JIT. El sistema de la consola y la API gráfica NVN2
se reimplementan sobre el host (Vulkan), y los shaders se traducen a SPIR-V offline.

*Mario Tennis Fever* usa el motor de Camelot, no el de Nintendo EPD, así que lo que hay que hacer aquí es sobre todo la
parte propia del juego; lo común a Switch 2 ya lo resolvieron esos proyectos.

## Estado

**El tutorial y los partidos libres se juegan a 60 fps**, con sus propios shaders traducidos; muchas escenas están
incompletas o se dibujan mal.

- `main` es solo un cargador (`nxboot`). Al arrancar, seis hilos descifran y descomprimen seis trozos de su `.data`
  en un NRO: el motor del juego (`basic.nrs`, 24 MB, unas 61.000 funciones), que pasa a `nn::ro::LoadModule`.
  `tools/unpack_engine.py` hace lo mismo offline, desde tu volcado.
- `main`, `basic` y `sdk` se traducen a C **sin ninguna instrucción no soportada**.
- El RomFS entero es un solo archivo cifrado, `42`; `tools/cra.py` lo lee desde tu volcado (la clave sale del propio
  motor, no del repositorio) y de ahí salen los 35.045 shaders del juego; 35.044 se traducen a SPIR-V.
- Detalles: [docs/research.md](../research.md).

## Instalar (Linux)

Desde la 0.2.0, cada [versión](https://github.com/AngeloAscheri/mario-tennis-fever-recomp/releases) trae un AppImage para Linux (x86-64, glibc 2.31 o más nuevo):
dale permiso de ejecución (`chmod +x`) y abrilo. Su pantalla de inicio prepara el juego desde **tu propio volcado**
(Ficheros del juego → Preparar): comprueba la versión, reconstruye el motor, compila el código del juego en tu
máquina y traduce los shaders, en unos minutos, dentro de `~/.local/share/mtf-recomp`. Hace falta una GPU con Vulkan
1.3 y unos 15 GB libres. Sirve el juego base o la actualización 327680. Todavía no hay paquete para Windows.

## Cómo ayudar

- **Ingeniería inversa:** el formato del archivo `CRA.` y dónde guarda el motor sus shaders.
- **Port:** traer el `runtime/` de mkw-recomp y arrancar hasta la primera SVC.
- **Sin programar:** ejecuta `uv run tools/inspect_dump.py <volcado>/exefs` y pega la salida en el issue de informes
  de volcado (solo imprime build ids, tamaños y entropía, nunca bytes del juego).

Lee [CONTRIBUTING.md](../../CONTRIBUTING.md) antes de abrir un pull request. Las issues y PRs pueden escribirse en
español o inglés; el código, los comentarios y los commits van en inglés.

## Licencia

[MIT](../../LICENSE). Proyecto de fans, independiente y sin ánimo de lucro, sin relación con Nintendo ni Camelot.
