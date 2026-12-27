---
description: The reasoning behind the API, who owns the data, the memory and the control flow.
---

# Why it is like this

The question asked each time was the one Casey Muratori asks of a library: who owns the data, who owns the memory, who owns the control flow, and can I use half of it? The answer should be the caller.

## Data

- **No world.** `ub_scene` is only the arguments to one call. Nothing in it is kept.
- **Streams, not a body struct.** A pointer and a stride describe arrays of structs, structs of arrays and ECS components alike. `list` picks out entries, which is exactly the dense half of a sparse set. A stride of 0 gives all bodies one value.
- **Your position is the position.** It is read every step, so there is no second copy to disagree with. The last value written is remembered only to notice that you changed it, which wakes a sleeping body.
- **Bodies are named, not pointed to.** An id and a generation, both optional. Contacts and joints use names, so nothing dangles when you shuffle or shrink arrays. Without ids the array index is the name.
- **The level is not bodies.** It is an array of shapes, or the same array indexed once when it loads.
- **"Player" is not a concept.** Neither is a rope. A surface has a `one_way` direction, and a body can say `UB_DROP` for a tick. No callbacks.

## Memory

- **One block, yours.** What must survive is at the front, scratch comes after it. It holds offsets and never pointers, so copying it is a snapshot and two copies are a rollback.
- **It is a cache.** Zero it and the game carries on, with a small wobble in tall stacks.
- **Running out is an answer, not a crash.** `UB_NEED_MEMORY` says how much and has changed nothing.

## Control

- **Contacts are an array, not callbacks.** They come back from the call with flags for began and ended.
- **The step comes apart.** `ub_step` is `ub_find_contacts` then `ub_solve`. Anything Box2D does with a pre-solve callback is a loop in between.
- **The parts work alone.** `ub_collide` needs no memory. `ub_slide` needs no simulation.

## Smaller calls

- **No shape types.** One to eight points and a radius. A circle is one point.
- **No angle stream means nothing turns.** That is the whole upright-box mode.
- **Your units.** `units_per_meter` is in the scene and not a global, so two games in one program can differ. Mass is in kilograms and density per square metre in any unit.
- **Platforms move by velocity.** `ub_velocity_to` works out which. Writing a platform's position would teleport it from under its riders. A separate target stream was considered and is more to learn for no gain.
- **Joints report their force.** Breaking one is an `if` in your code.
- **Hidden tile sides are ignored.** Boxes laid side by side act as one floor, so there is no need to merge tiles for things to slide smoothly.

## What came from Box2D

`box2d_math.inl` is made by `tools/import_box2d.py`, which copies Box2D's pure functions (polygons, hulls, distance, time of impact, contact points) out of a checkout. Run it again to update. The contact solver and joint formulas in `unboxed2d.c` were rewritten from Box2D's, following it closely.

Left out on purpose: the world, id pools, its island and colouring bookkeeping, threads and SIMD. That is most of what makes Box2D fast on thousands of bodies, and also most of what makes it a box.
