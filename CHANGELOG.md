# Changelog

Versions follow [Semantic Versioning](https://semver.org). Before 1.0 the API may change in any minor version, and each change is listed here.

## 0.4.1

- Fixed: `step_up` did not work on one-way surfaces, so a body walking along a rope or bridge fell through where the next piece was slightly higher ([#1](https://github.com/Jaiko657/unboxed2d/issues/1)).
- A body with a `step_up` that drops through a rope just above the floor stays down, rather than stepping straight back up.

## 0.4.0

- The whole library in one file, `single_header/unboxed2d.h`. Define `UNBOXED2D_IMPLEMENTATION` in one `.c` file before including it. The three files still work as before.
- Every standard library call can be replaced: `UB_SQRTF`, `UB_SINF`, `UB_COSF`, `UB_ATAN2F`, `UB_MEMCPY`, `UB_MEMMOVE`, `UB_MEMSET` and `UB_MEMCMP`.
- Bad values are still noticed when compiled with `-ffast-math`.

The API has not changed.

## 0.3.0

- New `UB_FIELD_XY( array, x, y )` names both halves of a pair, so they can be anywhere in your struct.
- Wrong types are caught. `UB_FIELD_XY` and `UB_XY` are checked by the compiler. The other macros record the type, and a step refuses one that cannot be right with `UB_BAD_INPUT` and a `problem` that names the stream.
- New `UB_DOUBLE`, for games that keep their numbers in doubles. Define it for the whole build.

Existing macros are used as before. `ub_stream` has two more members, so rebuild everything that includes the header.

## 0.2.0

- New `step_up` stream: a body standing on something climbs ledges up to that high instead of stopping.
- A body with a bad value, a broken shape or a repeated id is now left out of the step instead of stopping everything. **Changed:** `status` is `UB_OK` in that case, and the new `skipped_bodies` says how many there were. `UB_BAD_INPUT` is only for scenes that make no sense.
- Changing the level wakes only the sleeping bodies it affects. It used to wake all of them.

A memory block saved with 0.1.0 is treated as empty.

## 0.1.0

First version.

- A full simulation step over your own arrays, with no world to create or keep in sync
- Circles, capsules, lines, boxes, convex polygons, compound bodies and smooth chains
- One-way surfaces, sensors, layers, conveyor belts, friction, bounce and rolling resistance
- Seven kinds of joint, with limits, motors and springs
- Sleeping, and protection against fast bodies going through walls
- Overlap, nearest, ray, shape cast and character sliding, with or without a simulation
- A step in two halves for editing contacts
