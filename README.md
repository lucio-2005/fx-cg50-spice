# SPICE for the fx-CG 50

The circuit simulator Spice3f5, from Berkeley, as a module for Python on the CASIO fx-CG 50 (Graph 90+E). It's only the engine: your program draws the results, or uses the graph in the examples.

| | |
|:-:|:-:|
| ![Circuit diagram of an RLC filter with its frequency response](images/spice_lab.png) | ![Graph with a cursor showing the gain at 10 kHz](images/spiceplot.png) |
| [`spice_lab.py`](examples/spice_lab.py): change parts and see the result | [`spiceplot.py`](examples/spiceplot.py): look at the results of any circuit |

It works with [PythonExtra+](https://github.com/lucio-2005/PythonExtra-Plus) 1.0.0 or later, but not with the original PythonExtra or CASIO's own Python app.

## Quick start

1. Back up your calculator and install PythonExtra+.
2. Download `spice.mpy` and `examples.zip` from the [latest release](../../releases/latest). You can also [build it](#building).
3. Unzip the examples. Copy `spice.mpy`, `spice_lab.py` and `spiceplot.py` to the calculator by USB, and open `spice_lab.py` in PythonExtra+.

If there's a `spice.py` on the calculator, delete it: Python would load it instead.

## Using it

```python
import spice

tr, = spice.run("""Rectifier
V1 in 0 SIN(0 5 50)
D1 in out DX
R1 out 0 1k
C1 out 0 47u
.model DX D(IS=1e-14)
.tran 0.5m 60m 0 0.5m
""")
print("peak", max(tr["v(out)"]))
```

| Call | What it does |
| ---- | ------------ |
| `spice.run(text)` | Runs a netlist; returns a list with one plot per analysis |
| `spice.load("file.cir")` | The same, from a file |
| `spice.run(text, f)` | Calls `f(percent, analysis)` during the run, with -1 if the percentage isn't known; also works with `load` |
| `spice.run(text, f, sync, watch)` | Calls `sync` during `.tran`: see [below](#changing-a-circuit-while-it-runs) |
| `spice.log()` | Warnings and Fourier results of the last run |
| `p["v(out)"]` | A whole curve; also `"time"`, `"frequency"`, `"v(a,b)"`, `"i(v1)"`, `"vdb(out)"`, `"vp(out)"` |
| `p.at("v(out)", 1e-3)` | One value, interpolated |
| `p.names()`, `p.type`, `len(p)` | Signals, analysis name, number of points |
| `p.sweep` | Name of the x axis, or `""` if there is none |
| `p.xlog` | True if the x axis should be logarithmic |

- Plots are valid until the next run, so copy what you need first.
- Curves are arrays of floats, or lists of complex numbers for signals like `v(out)` in `.ac`. Without an x axis, as in `.op`, they're single values.
- `f` can raise an exception to stop the run. It must not call `spice.run()`.
- Netlist errors raise `RuntimeError` with Spice's message, and AC/ON raises `KeyboardInterrupt`.
- In `.pz` analyses, the input source needs `AC 1`.
- `spice.PAGES` is the simulator's memory in units of 64 kB. The default is 16, which leaves about 1.4 MB for Python. For large circuits, increase it before the first run.
- When that memory is full during a long run, the simulator keeps fewer points. To store fewer signals, name the ones you want in a `.save` line, such as `.save v(out)`.

### Changing a circuit while it runs

In `.tran` analyses, a Python function can follow the circuit and move its voltage sources. It's for circuits that are partly digital, or controlled by a program.

```python
# An inverter that switches at 1 V and 2 V, with an RC filter from its output
# to its input: an oscillator
def sync(time, values):
    return {"vq": 0 if values[0] else 3}, None

tr, = spice.run("""Oscillator
Vq q 0 0
R1 q a 10k
C1 a 0 100n
.tran 10u 10m
""", sync=sync, watch=[("v(a)", 1, 2)])
```

- `watch` is a list of `(signal, low, high)`. Each one becomes 1 when the signal reaches `high`, and 0 when it reaches `low`. It's `None` if the signal has only been between them.
- `sync(time, values)` is called at time 0, then when one of them changes. It returns the sources to change and the next time to be called anyway, or `None`.
- A source changes in a straight line, in the step of `.tran`. To choose the time, use `(volts, seconds)`. The shortest is 1/5000 of the maximum step.
- Crossings are found to within 1/1000 of the step. If the times drift, give `.tran` a shorter maximum step, such as `.tran 10u 10m 0 1u`.
- `sync` can raise an exception to stop the run. It must not call `spice.run()`.

These work: `.op`, `.dc`, `.ac`, `.tran`, `.noise`, `.tf`, `.pz`, `.sens`, `.disto`, `.four`, `.subckt`, `.include`, and every device of Spice3f5. These don't: `.control`, `.param`, `.measure` and BSIM3 or BSIM4 transistors.

Import `spice` before you draw anything: the first import also imports `gint`, which clears the screen's memory.

## Building

With [Docker](https://docs.docker.com/get-started/get-docker/) installed, on Linux or macOS:

```bash
./build.sh
```

This makes `spice.mpy`. If you have the [fxSDK](https://git.planet-casio.com/Lephenixnoir/fxsdk) and the Python packages `pyelftools` and `ar`, run `make` instead. The first build downloads PythonExtra+ for its headers and tools.

GitHub also builds the module after every push to `main` and every pull request. `spice.mpy` and `examples.zip` are at the bottom of the run's page, in the **Actions** tab. When you publish a release, they're attached to it.

## Files

| File | |
|-|-|
| [`module.c`](module.c) | The Python interface |
| [`src/core`](src/core) | Spice3f5's simulator and device models, without the files that aren't needed here |
| [`src/front.c`](src/front.c) | Reads and runs netlists, instead of Spice's Nutmeg |
| [`src/sync.c`](src/sync.c) | Calls `sync` and changes the sources |
| [`src/pool.c`](src/pool.c) | The simulator's memory allocator |
| [`src/link.ld`](src/link.ld), [`src/stubs.c`](src/stubs.c), [`src/setjmp.S`](src/setjmp.S) | What the simulator needs to run inside a module |
| [`examples/spice_lab.py`](examples/spice_lab.py) | Interactive circuits. Needs `spiceplot.py` |
| [`examples/spiceplot.py`](examples/spiceplot.py) | Interactive graph |
| [`examples/spice_demo.py`](examples/spice_demo.py) | Chooses a filter resistor by running SPICE in a loop |
| [`examples/rectifier.cir`](examples/rectifier.cir) | A netlist for `spice.load()` |
| [`tests/test_spice.py`](tests/test_spice.py), [`tests/test_sync.py`](tests/test_sync.py) | Tests, to run on the calculator |
| [`tests/pc/run.sh`](tests/pc/run.sh) | Tests of `sync`, to run on a computer |
| [`Makefile`](Makefile) | The source files and the PythonExtra+ version |
| [`build.sh`](build.sh) | Builds it with Docker |
| [`AGENTS.md`](AGENTS.md) | Instructions for AI tools |

This repository is based on the [PythonExtra+ module template](https://github.com/lucio-2005/PythonExtra-Plus-Module).

## Licences

This repository is under the [MIT licence](LICENSE), except for Spice3f5 in `src/core`, which is copyright the Regents of the University of California and has [its own licence](src/core/COPYRIGHT). [`THIRD-PARTY.md`](THIRD-PARTY.md) also has the licences of the libraries inside `spice.mpy`.
