# Spark — Browser Runtime

Spark is the unified container that turns **Ignite** (layout engine, our Blink)
and **Charcoal1** (JS engine, our V8) into a working browser runtime —
our Chromium.

```
third_party/ignite      HTML/CSS: tokenize -> DOM -> CSSOM -> layout -> paint
third_party/charcoal1   JS: spaceless lexer -> AST -> bytecode -> VM
src/                    Spark: host object bridge + unified event loop
```

## Architecture

**Host object bridge** (`src/bindings.*`) — Charcoal1 values wrap native Ignite
DOM nodes (`HostObject`). Scripts call host functions that cross the bridge:

- `getElementById(id)` / `createElement(tag)` — node lookup and creation
- `appendChild(parent, child)` — tree mutation (marks DOM dirty)
- `setTextContent(el, text)` / `getTextContent(el)` — text mutation
- `setAttribute(el, name, value)` — attribute mutation (marks DOM dirty)

Every mutation sets a dirty flag. The event loop re-runs Ignite's reflow and
repaints only when the DOM actually changed.

**Unified single-threaded event loop** (`src/event_loop.*`) — one sequential
loop, no threads, no races:

```
1. Run due macrotasks   (setTimeout callbacks, virtual clock)
2. Drain microtask queue (queueMicrotask)
3. Reflow + repaint if DOM dirty
4. Advance virtual clock to next timer; repeat
```

**SparkRuntime** (`src/spark.*`) ties it together: load HTML, compile and run
a script with the bindings registered, pump the event loop, produce paint
commands.

## Build

```sh
git submodule update --init
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/spark_demo
./build/spark_tests
```

Requires a C++17 compiler and CMake 3.16+.

## Demo

The demo loads a page, runs a script that mutates the DOM (including a
`setTimeout` callback), and prints the paint commands before and after —
showing the JS-driven reflow actually changing the rendered output.

## Roadmap

- [x] Host object bridge (flat native functions)
- [x] setTimeout / queueMicrotask with virtual clock
- [x] Dirty-flag reflow + repaint
- [x] Network stack (WinINet HTTP/HTTPS fetch on Windows)
- [x] Real paint backend (GDI raster on Windows)
- [x] Window/input event plumbing (Win32 message loop, address bar, scrolling)
- [ ] Property accessors (`element.innerHTML`) via accessor descriptors
- [ ] Method-call syntax on host objects
- [ ] Clickable links / form submission
- [ ] External script fetching
