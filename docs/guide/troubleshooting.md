---
description: Symptoms and their usual causes.
---

# When something is wrong

Check `status`, and print `problem` whenever it is set.

| What you see | Likely cause |
|---|---|
| Nothing moves | `status` is not `UB_OK`, `bodies.count` is 0, or gravity is not set |
| "position does not look like two floats" or "radius is not a float" | The stream points at the wrong member, or your numbers are doubles. See [Wrong types](./your-data#wrong-types) |
| "undefined reference to `ub_step_double`" | `UB_DOUBLE` is defined for your game but not for `unboxed2d.c` |
| One thing is frozen and others pass through it | It was skipped. See `skipped_bodies` and `problem` |
| A character stops at tiny ledges | Give it a `step_up` |
| A character falls through a rope where the next piece is a little higher | Give it a `step_up` |
| Things never turn over | No `angle` or `spin` stream |
| Everything slides like ice | A `surface` that was zeroed. Start from `ub_surface_default()` |
| Things move in slow motion, or stacks look soft | `units_per_meter` is not set and your units are pixels |
| Riders fall off a moving platform | You write its position. Use `ub_velocity_to` |
| A stack jitters | The memory block is being cleared, or `dt` changes every frame |
| A new body jolts when it appears | Its id was reused. Pass a `generation` |
| Things fall through a chain | It is listed the wrong way round. See [Smooth ground](./levels#smooth-ground) |
| A character sticks to walls | It has friction. Set it to 0 |
| A one-way platform is solid from below | `one_way` points the wrong way for your y direction |
| "the level was built with another units_per_meter" | Pass the same number to `ub_space_build` and the scene |
