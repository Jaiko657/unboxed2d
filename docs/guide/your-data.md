---
description: Streams. How to point the library at arrays of structs, structs of arrays and ECS components.
---

# Your data

A stream is a pointer to the first value and the gap in bytes to the next. Four macros make them.

| Your data | Macro |
|---|---|
| An array of structs | `UB_FIELD( crates, pos )` |
| One array per component | `UB_ARRAY( positions )` |
| Separate arrays of x and y | `UB_XY( xs, ys )` |
| One value for every body | `UB_ALL( &gravity_scale )` |

`position` and `velocity` are required. Everything else is optional, and leaving it out means the default. They are all listed under [`ub_bodies`](/reference/bodies#ub-bodies).

`float x, y` pairs can be any type of yours that is two floats in a row.

## Arrays of structs

```c
scene.bodies.count = crate_count;
scene.bodies.position = UB_FIELD( crates, pos );
scene.bodies.velocity = UB_FIELD( crates, vel );
scene.bodies.half_size = UB_FIELD( crates, half );
```

## An ECS

Keep components in arrays indexed by entity, and pass the packed list of entities that have physics as `list`. That is the dense half of a sparse set, or the result of a query.

```c
static struct { float x, y; } position[256], velocity[256], half_size[256];
static uint32_t generation[256];
static uint32_t has_physics[256]; /* entity numbers, packed */
static int physics_count;

scene.bodies.count = physics_count;
scene.bodies.list = has_physics;
scene.bodies.position = UB_ARRAY( position );
scene.bodies.velocity = UB_ARRAY( velocity );
scene.bodies.half_size = UB_ARRAY( half_size );
scene.bodies.generation = UB_ARRAY( generation );
```

All streams are indexed by the same number. If a component is packed in its own order, so that its entry 5 is not entity 5, it cannot be passed directly.

## Names

Contacts, joints and queries call a body by a 64-bit name: its id in the low half and its generation in the high half.

- With no `id` stream, the id is the index in your arrays. That suits an ECS, where the index is the entity.
- If you remove things by moving the last one into the gap, pass an `id` that stays with each thing. Otherwise the thing that moved takes over the contacts of the one that left.
- If ids get reused, pass a `generation` and add one each time. A new crate 7 is then not mistaken for the old one.

```c
uint64_t name = UB_ID( crates[3].id, crates[3].generation );
uint32_t id = UB_ID_INDEX( name );
```

## Adding and removing

Put a body in the array, or take it out. There is nothing to call. Set `UB_OFF` in its flags to skip one without moving it.
