# Unboxed2D

[![CI](https://github.com/Jaiko657/unboxed2d/actions/workflows/ci.yml/badge.svg)](https://github.com/Jaiko657/unboxed2d/actions/workflows/ci.yml)

Box2D's physics without Box2D's world. You keep your positions and velocities wherever you like. Once a tick you say where they are, and they move.

```c
static double memory[32 * 1024]; /* 256 KB, zeroed */

ub_scene scene = { 0 };
scene.gravity          = (ub_vec2){ 0, -10 };
scene.bodies.count     = crate_count;
scene.bodies.position  = UB_FIELD( crates, pos );   /* pointer and stride */
scene.bodies.velocity  = UB_FIELD( crates, vel );
scene.bodies.half_size = UB_FIELD( crates, half );
ub_step( memory, sizeof memory, &scene, dt );
```

There is no create, no destroy and no copy to keep in sync. A body exists because it is in your array. `x = 100` is a teleport.

## Add it to a game

Copy [`single_header/unboxed2d.h`](single_header/unboxed2d.h). In exactly one `.c` file, write this. Everywhere else, just include it.

```c
#define UNBOXED2D_IMPLEMENTATION
#include "unboxed2d.h"
```

It is C99, never allocates, has no globals, and can be linked next to Box2D. It uses `memcpy` and friends, and `sinf`, `cosf`, `atan2f` and `sqrtf`, all of which you can replace with your own.

If you would rather compile it separately, take `unboxed2d.h`, `unboxed2d.c` and `box2d_math.inl` instead. With CMake, use `FetchContent` and link `unboxed2d::unboxed2d`. See [Install](docs/guide/install.md).

## Documentation

`unboxed2d.h` is the manual. The [guide](docs/guide/quickstart.md) covers one topic a page, starting with the quickstart. The site built from it also has `llms.txt`, `llms-full.txt` and a Markdown copy of every page.

The examples show three games that store their data in completely different ways:

| Example | Data | What it uses |
|---|---|---|
| `ecs_platformer.c` | Sparse sets with generations, a tile map, pixels, y down | The full step, one-way ropes, dropping through |
| `pool_table.c` | One array of structs in metres | The full step, pockets, hit sounds |
| `no_simulation.c` | A separate array for every number | Only sliding, "who is near me" and rays. `ub_step` is never called |

`make test` runs the tests and examples. `make demo` builds the browser demo (needs clang and wasm-ld).

## What is in it

- Circles, capsules, lines, boxes, convex polygons up to 8 points, all with optional rounding. Bodies made of several shapes. Smooth chains for ground.
- Friction, bounce, rolling resistance, conveyor belts, sensors, layers, one-way surfaces.
- Distance, rope, spring, hinge, slider, weld, wheel and drag joints, with limits, motors and springs.
- Sleeping, and protection against fast things going through walls.
- Overlap, nearest, ray, shape cast and character sliding, with or without a simulation.
- A step in two halves, so you can look at contacts and edit or ignore them in between.

## Speed

A pile of 200 busy bodies takes about 0.4 ms a step on one thread of a 2.1 GHz Xeon. Box2D is faster: two to three times without SIMD, four to seven times with AVX2. The [measurements](docs/guide/speed.md) are in the docs, and `make versus` repeats them.

## Known limits

- It has not run on a real Wii. The tests pass on an emulated 32-bit big-endian PowerPC 750, the same processor family. Speed there is unknown.
- One thread, no SIMD.
- Every body is read each step, even a sleeping one. That suits hundreds of bodies, not tens of thousands.
- A joint with unlimited strength can crush things through walls. Give `UB_DRAG` a `max_force`.
- Not carried over from Box2D yet: the newest joints (motion lock, and the mover and pogo ones for its physics-driven character), recording and replay, and the explosion helper. An explosion is `ub_overlap` and a loop that writes velocities.

`main` is what has been released and `develop` is where work goes. See [CONTRIBUTING](CONTRIBUTING.md).

Licence: MIT, like Box2D, whose notice is in `LICENSE`.
