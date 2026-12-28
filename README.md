<div align="center">

<img src="assets/banner.png" alt="Re-Dozer" width="100%">

### Un clásico de los taladros, recompilado de forma nativa para Nintendo Switch

![Plataforma](https://img.shields.io/badge/plataforma-Nintendo%20Switch-f48426?style=flat-square)
![GPU](https://img.shields.io/badge/GPU-deko3d-30b0b0?style=flat-square)
![Código](https://img.shields.io/badge/C%2B%2B20%20%2B%20Rust-6e7c9c?style=flat-square)
![Licencia](https://img.shields.io/badge/licencia-MIT%20o%20Apache--2.0-2b1c4a?style=flat-square)

[Qué ofrece](#qué-ofrece) · [Compilar](#compilar) · [Controles](#controles) · [Cómo funciona](#cómo-funciona) · [Estado](#estado) · [English](#english)

</div>

---

**Re-Dozer** es un port no oficial de *Drill Dozer* (Game Boy Advance) a Nintendo Switch. No es un emulador con el juego
dentro: el código del cartucho se traduce a C, se compila para el procesador de la consola y toda la imagen se dibuja en
la GPU con deko3d.

> [!IMPORTANT]
> **Aquí no hay ninguna ROM, ningún NRO ni código del juego.** Necesitas tu propia copia de la versión europea, y es tu PC
> quien genera a partir de ella lo que falta.

## Qué ofrece

| | |
|---|---|
| **16:9 de verdad** | Se ve más nivel a los lados. Nada se estira |
| **Movimiento fluido** | Dibuja las posiciones intermedias a la frecuencia de la pantalla, sin acelerar el juego |
| **Modo vóxel 3D** | Cada nivel se convierte en un diorama con volumen y sombras. La cámara se mueve con el stick derecho |
| **720p y 1080p** | En portátil y en dock, con cambio automático |
| **6 estados guardados** | Y uno más para deshacer la última carga |
| **Trucos** | Energía, marchas, salto en el aire, tesoros, zonas… |
| **Cinco idiomas** | Español, inglés, alemán, francés e italiano, en el menú y en el juego |
| **Imagen a tu gusto** | Escala entera, colores de GBA y rejilla de píxeles |
| **Overlays** | Publica los datos que leen Status Monitor, FPSLocker y ReverseNX-RT con SaltyNX |

## Compilar

Las instrucciones son para Windows, desde **Git Bash**.

**1. Instala lo necesario**

- [devkitPro](https://devkitpro.org/wiki/Getting_Started) con el grupo `switch-dev` (devkitA64, libnx, deko3d, uam)
- [Rust](https://rustup.rs) y su destino para la consola: `rustup target add aarch64-unknown-none`
- CMake 3.21 o posterior, y Ninja

Si algo no está en el `PATH` o devkitPro no está en `C:/devkitPro`, indícalo con las variables de `tools/env.sh`.

**2. Prepara el código**

```bash
git clone https://github.com/lemasterxar5/re-dozer
cd re-dozer
bash scripts/setup.sh                       # descarga gba-recomp y aplica los cambios
bash scripts/generate.sh "ruta/tu-rom.gba"  # traduce tu ROM a C
bash scripts/build.sh                       # compila el NRO
```

La primera compilación tarda unos 10 minutos; las siguientes, segundos.

La ROM debe ser la europea (En, Fr, De, Es, It). El script comprueba su SHA-256:

```
e6cc0b5212ab52d592b8ee6a536c228759fbf783c4da3b7bfe726099b2fc20b3
```

**3. Cópialo a la consola**

```
sdmc:/switch/drilldozer/
├── drilldozer.nro     de dist/switch/drilldozer/
└── tu-rom.gba         con cualquier nombre
```

> [!WARNING]
> El NRO y la carpeta `generated/c` contienen código del juego. Son para tu uso personal: no los compartas ni los subas a un fork.

## Controles

| Switch | Juego |
|---|---|
| **A** / **B** o **Y** | A / B |
| **L** o **ZL** / **R** o **ZR** | Girar el taladro |
| **+** / **−** | Start / Select |
| **L3** o **R3**, o mantener **−** un segundo | Menú del port |
| Stick derecho | Cámara del modo vóxel |

## Cómo funciona

```mermaid
flowchart LR
    ROM[/Tu ROM/] --> R[dozer-recomp] --> C[Código C] --> NRO[[drilldozer.nro]]
    RS[dozer-core<br/>memoria, sonido, temporizadores] --> NRO
    SW[switch<br/>deko3d, menú, audio] --> NRO
```

- **CPU.** `dozer-recomp` traduce los bloques de código de la ROM usando las direcciones de `generated/seeds`.
- **GPU.** Los fondos y los sprites se dibujan con shaders a varias veces la resolución original.
- **Fluidez.** El juego sigue a 60 pasos por segundo. El port reconoce qué se ha movido y lo coloca en su posición intermedia.
- **Vóxel.** El volumen sale de la rejilla de colisiones del propio juego. Un trazado de rayos corto, repartido por
  cuadros de pantalla, evita trabajo donde no hay relieve.

| Carpeta | Contenido |
|---|---|
| [`switch/`](switch) | Programa de la consola y shaders |
| [`rs/`](rs) | Núcleo en Rust y traductor de la ROM |
| [`bench/`](bench) | Banco de pruebas para PC: compara el port con un intérprete y un PPU por software |
| [`patches/`](patches) | Cambios hechos a gba-recomp |

## Estado

Medido en una Switch en dock, a 1080p y con el modo vóxel, durante 18 minutos de juego:

| | Media | Disponible a 60 fps |
|---|---|---|
| CPU | 2,6 ms | 16,7 ms |
| GPU | 9,8 ms | 16,7 ms |

**Por comprobar o mejorar**

- [ ] Medir el modo 2D en una pantalla de 120 Hz. El modo vóxel se queda en 60 fps a propósito.
- [ ] Completar una partida de principio a fin en la consola.
- [ ] Seis salas sin rejilla de colisiones se ven en 2D dentro del modo vóxel.
- [ ] En el modo vóxel, el relieve delata algunos bloques camuflados.
- [ ] Probar en la consola los shaders compilados con el `uam` oficial. En emulador funcionan; en la consola se ha usado
      una versión modificada (variable `UAM`).

## Créditos

- [**gba-recomp**](https://github.com/JRickey/gba-recomp), de JRickey: el recompilador y el núcleo de GBA en los que se apoya todo.
- [**devkitPro**](https://devkitpro.org), libnx y deko3d.
- [**emerald-3ds**](https://github.com/ZallaxDev/emerald-3ds), de ZallaxDev: la inspiración del modo vóxel.
- La fórmula de los colores de GBA es de Talarubi y byuu.

## Licencia y aviso legal

El código de este repositorio se ofrece, a tu elección, bajo la licencia [MIT](LICENSE-MIT) o [Apache 2.0](LICENSE-APACHE).
`patches/` modifica gba-recomp, que conserva su [autoría y licencia](patches/LICENSE-MIT).

Proyecto de aficionados, sin ánimo de lucro y **sin relación con Nintendo ni con Game Freak**, que tampoco lo respaldan.
*Drill Dozer*, *Game Boy Advance* y *Nintendo Switch* pertenecen a sus respectivos dueños. El banner y el icono son originales.

---

## English

**Re-Dozer** is an unofficial native port of *Drill Dozer* (Game Boy Advance) to Nintendo Switch. The game's code is
statically recompiled to AArch64 and everything is drawn on the GPU with deko3d. It offers expanded 16:9, motion at the
display's refresh rate, an optional 3D voxel view, save states, cheats and five languages.

**No ROM, NRO or game code is included.** You need your own copy of the European version. From Git Bash on Windows, with
devkitPro (`switch-dev`), CMake, Ninja and Rust (`aarch64-unknown-none` target) installed:

```bash
bash scripts/setup.sh
bash scripts/generate.sh "path/to/your-rom.gba"
bash scripts/build.sh
```

Then copy `dist/switch/drilldozer/drilldozer.nro` and your ROM to `sdmc:/switch/drilldozer/`. The NRO and `generated/c`
contain code from the game: keep them to yourself. Not affiliated with or endorsed by Nintendo or Game Freak.
