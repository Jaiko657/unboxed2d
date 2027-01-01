---
description: llms.txt, llms-full.txt and Markdown pages, and what to tell a model that writes code with this library.
---

# Use it with an LLM

Every page here is also plain Markdown. Use the button at the top of a page to copy it, or add `.md` to its address.

- [llms.txt](https://jaiko657.github.io/unboxed2d/llms.txt) lists every page with one line about each.
- [llms-full.txt](https://jaiko657.github.io/unboxed2d/llms-full.txt) is the whole documentation in one file.

## In a coding tool

The library is one header with its manual inside, so the shortest route is to point the tool at `unboxed2d.h` in your project. To have it always know the rules, add this to your `CLAUDE.md`, `AGENTS.md` or rules file:

```md
Physics uses Unboxed2D (unboxed2d.h, documented in its comments).
- If it is the single-header version, exactly one .c file defines UNBOXED2D_IMPLEMENTATION before including it. Do not edit it.
- There is no world. Do not write create, destroy or sync code. Bodies are our own arrays, passed as streams with UB_FIELD_XY, UB_FIELD, UB_ARRAY, UB_XY or UB_ALL. Numbers in them are 32-bit floats, or all doubles if UB_DOUBLE is defined for the whole build.
- Fill a ub_scene and call ub_step( memory, size, &scene, dt ) once per fixed tick. Always check status, and print problem if it is set.
- Writing a position teleports. Move kinematic platforms with ub_velocity_to.
- Start every ub_surface from ub_surface_default(). A zeroed one has no friction or density.
- Set units_per_meter when working in pixels, and pass the same number to ub_space_build.
- Contacts come back in r.contacts. There are no callbacks. To change one before it is solved, use ub_find_contacts, a loop, then ub_solve.
- b2 functions do not exist here.
Full docs: https://jaiko657.github.io/unboxed2d/llms-full.txt
```
