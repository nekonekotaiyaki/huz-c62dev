# huz-c62dev

[日本語](./README_jp.md)

devtools for Huz on HuC62 chipset Emulation System

Tools that build PC-FXGA programs (`.ex`) from C source and debug them on the emulator `huz`.
Their usage and file formats match the development tools of the time. DOSBox is not needed.

This is an unofficial project made by fans. It is not affiliated with, endorsed by, or supported by the rights holders of the original hardware and software. Company and product names belong to their respective owners. No original ROM, SDK binary or manual is included.

## Repositories
| Repository | Contents | License |
|---|---|---|
| [huz-c62emu](https://github.com/nekonekotaiyaki/huz-c62emu) | The emulator, `huz` | GPLv3 or later |
| [huz-c62manip](https://github.com/nekonekotaiyaki/huz-c62manip) | GUI application for settings and launching | GPLv3 or later |
| [huz-c62env](https://github.com/nekonekotaiyaki/huz-c62env) | ROMs, configuration templates, and `make_huz.sh`, which collects everything | GPLv3 or later |
| **huz-c62dev** | Development tools (compiler, assembler, linker, debugger) | GPLv3 or later |
| [huz-c62sdk](https://github.com/nekonekotaiyaki/huz-c62sdk) | Libraries, headers and sample games that go into your game | zlib |
| [huz-c62tool](https://github.com/nekonekotaiyaki/huz-c62tool) | Image, audio and movie converters, and the CD image builder | GPLv3 or later |

To play or to write a game, start from [huz-c62env](https://github.com/nekonekotaiyaki/huz-c62env): its `make_huz.sh` collects the output of every repository into one `huz/` folder that is ready to use.

## Contents

| Tool | Job | Input -> output |
|---|---|---|
| `huzcc` | Runs the next four in order and builds everything at once | `.c` `.s` `.o` `.a` -> `.ex` |
| `huzcp` | C preprocessor | `.c` -> `.p` |
| `huzc` | C compiler (C90) | `.p` -> `.s` |
| `huzas` | V810 assembler | `.s` -> `.o` |
| `huzlk` | Linker | `.o` `.a` -> `.ex` |
| `huzlib` | Library manager | `.o` -> `.a` |
| `huzdb` | Debugger. Connects to a running `huz` | |

- Write source files in UTF-8. Strings are stored as Shift-JIS in the `.o` file, to match the font in the ROM.
- There is no standard C library. The libraries are in huz-c62sdk.
- `long` is 32 bits, the same as `int`.
- Comments in the source and the documents in `docs/` are in Japanese.

## Build
In the UCRT64 shell of MSYS2:

    pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
    cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -B build
    cmake --build build

The tools are made in `bin/`. Run the tests with `tools/test.sh`.

## Usage
Add `huz/bin` to your PATH (the `huz/` folder made by `make_huz.sh` in huz-c62env). No other environment variable is needed.

    huzcc -O game.c -lhuz                     # makes a.ex
    huzcc -O -o game.ex main.c pad.c -lhuz    # names the output

- `-O` optimizes. Declare variables changed by an interrupt handler as `volatile`.
- The startup code (`_startup.o`, `_stack.o`) is linked automatically.
- Run `huzcc` with no arguments to list the options.

To run the `.ex`, start `huz` with the development configuration (`user/dev.cfg`), then send the program with `huzdb`.

    huzdb
    y game.ex            # load
    b main               # break at main
    rg                   # run
    s                    # step one instruction (over subroutines)
    l                    # disassemble
    xa                   # show the registers
    q                    # quit (if huz exits, huzdb also quits at the next command)

Commands can also be given on the command line, as in `huzdb "y game.ex" rg`. The full list is at the top of `src/db/command.h`.

## Documents
- `docs/design.md` Design notes and how things were verified
- `docs/todo.md` Plans
- Options and errors are described in detail at the top of `src/*/*run.h` for each tool (`src/lk/cmdline.h` for `huzlk`, `src/db/command.h` for `huzdb`)

## License

GNU General Public License v3.0 or later (GPL-3.0-or-later). You may use this under the terms of version 3, or, at your option, any later version. It comes with no warranty.
See [`LICENSE`](./LICENSE) for the full text.

Only the headers in `include/` are under the zlib License, because they go into your game. See [`include/LICENSE`](./include/LICENSE).
Games built with these tools can be distributed under any license.

(C)2026 Huz Project

---
*This document is an English translation of [README_jp.md](./README_jp.md). In case of any discrepancy, the Japanese version takes precedence.*
