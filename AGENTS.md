# Instructions for AI tools

This is Spice3f5 as a native MicroPython module, written in C for PythonExtra+ on the CASIO fx-CG 50 calculator (SH4 processor without FPU).

- `module.c` is the Python interface. It calls the simulator through `src/front.h`.
- Build with `./build.sh` (Docker), or `make` with the fxSDK. This makes `spice.mpy`.
- It can only be run on a calculator, so ask the user to open `tests/test_spice.py` and `tests/test_sync.py` there. Don't say that it works because it compiles.

## Read first

The first build downloads PythonExtra+ to `.pythonextra/<version>/`. There, `docs/sh/mpy-en.md` is the guide to native modules, `ports/sh/native_api.h` has the calculator's functions and `py/dynruntime.h` MicroPython's. The README describes the module's functions.

## Rules

- The module is only the engine. It must not draw or read keys. Put anything with an interface in `examples`.
- `module.c` can only use the functions above, and what the simulator links from the C library. Files are opened through `api->`.
- Don't use `*` in `printf` formats, as in `%.*s`: FxLibc ignores it and crashes.
- In `module.c`, `static` variables that aren't `const` can't have an initial value. The code in `src` can have them.
- `m_malloc()` returns `NULL` if there's no memory, and `mp_obj_get_int()` is unsigned.
- `src/sync.c` follows `.tran` for `sync`. `DCtran()` calls it at two points. Test it on a computer with `tests/pc/run.sh`, which runs the simulator as a 32-bit big-endian program.
- `progress()` and `sync()` can leave the simulator with an exception at any time. Every run resets the simulator's memory and variables, so don't keep anything there between runs.
- The stack is about 16 kB.
- Keep changes to `src/core` small: it's Berkeley's code. Files that the module doesn't use were removed.
- If the build uses another library, add its licence to `THIRD-PARTY.md`.
- `src/core` is compiled without warnings, as it's from before ANSI C. In `module.c`, warnings are errors.
