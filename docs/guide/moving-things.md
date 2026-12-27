---
description: Teleporting, pushing, forces, moving platforms, static bodies, bullets and sleep.
---

# Moving things

## Put it somewhere

Write its position. That is a teleport: nothing in between is hit, and anything asleep there wakes up.

```c
crates[0].pos.x = 100;
```

## Push it

Write its velocity. For a push that depends on mass, divide by the mass yourself, which [`ub_mass`](/reference/collide#ub-mass) can work out.

```c
crates[0].vel.y += 5;
```

For something that pushes all the time, such as wind or a rocket, fill a `force` stream. It is applied over the whole step and is in kilograms times your length unit per second squared. A body with a force does not sleep.

## Kinds of body

Set these in the `flags` stream. They can be combined.

| Flag | Effect |
|---|---|
| 0 | An ordinary body |
| `UB_STATIC` | Never moves |
| `UB_KINEMATIC` | Moves by its velocity and nothing can push it |
| `UB_FIXED_ROTATION` | Never turns. Usual for characters |
| `UB_BULLET` | Cannot pass through moving bodies, however fast |
| `UB_NEVER_SLEEP` | Always awake |
| `UB_DROP` | Lets go of one-way surfaces for this step |
| `UB_OFF` | Skipped, as if it were not in the array |

If you pass no `angle` and `spin` streams, nothing turns at all.

## Moving platforms

Make it kinematic and give it the velocity that gets it where you want. Writing its position would teleport it out from under its riders.

```c
Crate *lift = &crates[0];
lift->flags = UB_KINEMATIC;
ub_vec2 target = { 0, 3 };
lift->vel = ub_velocity_to( lift->pos, target, dt );
```

## Fast things

A body that moves a good part of its own size in one step is stopped at the first static thing it would hit. That includes the level. Fast bodies can still pass through *moving* bodies unless they are flagged `UB_BULLET`. `scene.no_continuous` turns this off.

## Sleep

Things that have been still for half a second go to sleep, along with whatever they touch, and are not written to. They wake when you change them, when something awake touches them, or when what they lean on goes away. Editing a tile wakes only the things it affects. `scene.no_sleep` turns this off.
