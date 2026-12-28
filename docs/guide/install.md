---
description: Copy three files, or use CMake. Compilers, dependencies and platforms.
---

# Install

## Copy three files

Take `unboxed2d.h`, `unboxed2d.c` and `box2d_math.inl` from the zip on the [releases page](https://github.com/Jaiko657/unboxed2d/releases). Compile `unboxed2d.c` with your game. `box2d_math.inl` only has to sit beside it.

```sh
cc game.c unboxed2d.c -lm
```

This is the way to add it to a Makefile, a console toolchain or a unity build.

## CMake

```cmake
include(FetchContent)
FetchContent_Declare(unboxed2d
  GIT_REPOSITORY https://github.com/Jaiko657/unboxed2d.git
  GIT_TAG v0.3.0)
FetchContent_MakeAvailable(unboxed2d)
target_link_libraries(game PRIVATE unboxed2d::unboxed2d)
```

## What it needs

- A C99 compiler. The header also works from C++11.
- From the C library: `memcpy`, `memmove`, `memset`, `memcmp`, `sinf`, `cosf`, `atan2f`, `sqrtf` and `remainderf`. It never allocates and never prints.
- 32-bit IEEE `float`. Either byte order works.

It has no globals and every internal name is `static`, so it can be linked next to Box2D.

If your positions are doubles, see [Doubles](./your-data#doubles).

To export the functions from a shared library, define `UB_API` as your export keyword.

## Tested on

| Where | How |
|---|---|
| Linux with gcc and clang | Every push, with sanitizers as well |
| Windows with MSVC, and macOS | Every change to `main` and every release |
| Big-endian 32-bit PowerPC 750 | Every push, emulated |
| WebAssembly | The [demo](/demo/index.html){target="_self"} |

It has not been run on a real Wii, only on an emulated processor of the same family.
