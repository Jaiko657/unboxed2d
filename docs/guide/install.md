---
description: Copy one file, or three, or use CMake. Compilers, dependencies and platforms.
---

# Install

## One file

Copy [`single_header/unboxed2d.h`](https://github.com/Jaiko657/unboxed2d/blob/main/single_header/unboxed2d.h) into your project and include it wherever you need it. In exactly one `.c` file, ask for the implementation as well:

```c no-check
#define UNBOXED2D_IMPLEMENTATION
#include "unboxed2d.h"
```

There is nothing else to add to the build, except `-lm` on Linux. That one file must be C. The rest of your program can be C++.

Its internal names all start with `ub__`, so it can share a file with other single-header libraries, or with Box2D.

To keep it private to one file, define `UB_API` as `static` there.

## Three files

The same library as it is written: `unboxed2d.h`, `unboxed2d.c` and `box2d_math.inl`. Compile `unboxed2d.c` with your game. `box2d_math.inl` only has to sit beside it.

```sh
cc game.c unboxed2d.c -lm
```

Use one way or the other, not both.

## CMake

```cmake
include(FetchContent)
FetchContent_Declare(unboxed2d
  GIT_REPOSITORY https://github.com/Jaiko657/unboxed2d.git
  GIT_TAG v0.4.0)
FetchContent_MakeAvailable(unboxed2d)
target_link_libraries(game PRIVATE unboxed2d::unboxed2d)
```

## What it needs

- A C99 compiler. The header also works from C++11.
- From the C library: `memcpy`, `memmove`, `memset`, `memcmp`, `sinf`, `cosf`, `atan2f` and `sqrtf`. Each can be [replaced](#without-the-standard-library). It never allocates and never prints.
- 32-bit IEEE `float`. Either byte order works.

It has no globals and every internal name is `static`, so it can be linked next to Box2D.

If your positions are doubles, see [Doubles](./your-data#doubles).

To export the functions from a shared library, define `UB_API` as your export keyword.

## Without the standard library

Define any of these before the implementation to use your own. Replace a whole group and its header is not included.

| Define | Instead of | Header |
|---|---|---|
| `UB_SQRTF`, `UB_SINF`, `UB_COSF`, `UB_ATAN2F` | `sqrtf`, `sinf`, `cosf`, `atan2f` | `<math.h>` |
| `UB_MEMCPY`, `UB_MEMMOVE`, `UB_MEMSET`, `UB_MEMCMP` | `memcpy`, `memmove`, `memset`, `memcmp` | `<string.h>` |

```c no-check
#define UB_SQRTF my_sqrtf
#define UB_SINF my_sinf
#define UB_COSF my_cosf
#define UB_ATAN2F my_atan2f
#define UNBOXED2D_IMPLEMENTATION
#include "unboxed2d.h"
```

What is left is `<float.h>`, `<stdbool.h>`, `<stddef.h>` and `<stdint.h>`, which come with the compiler.

Compilers call `memcpy` and `memset` on their own, for example to copy a struct. A program with no C library at all has to supply functions with those names, whatever you define here.

`UB_ASSERT( x )` does nothing unless you define it.

## Tested on

| Where | How |
|---|---|
| Linux with gcc and clang | Every push, with sanitizers as well |
| Windows with MSVC, and macOS | Every change to `main` and every release |
| Big-endian 32-bit PowerPC 750 | Every push, emulated |
| WebAssembly | The [demo](/demo/index.html){target="_self"} |

It has not been run on a real Wii, only on an emulated processor of the same family.
