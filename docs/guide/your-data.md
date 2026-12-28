---
description: Streams. How to point the library at arrays of structs, structs of arrays and ECS components.
---

# Your data

A stream is a pointer to the first value and the gap in bytes to the next. A macro makes one for each way of keeping data.

| Your data | Macro |
|---|---|
| An array of structs | `UB_FIELD( crates, pos )` |
| The same, with x and y as separate members | `UB_FIELD_XY( enemies, x, y )` |
| One array per component | `UB_ARRAY( positions )` |
| Separate arrays of x and y | `UB_XY( xs, ys )` |
| One value for every body | `UB_ALL( &gravity_scale )` |

`position` and `velocity` are required. Everything else is optional, and leaving it out means the default. They are all listed under [`ub_bodies`](/reference/bodies#ub-bodies).

## x and y

A pair can be any type of yours that starts with two floats in a row, such as your own vector type. If yours are not next to each other, or you want the compiler to check them, name both.

```c
typedef struct { int hp; float y; char name[20]; float x; ub_vec2 speed; } Enemy;
static Enemy enemies[100];

scene.bodies.position = UB_FIELD_XY( enemies, x, y );
scene.bodies.velocity = UB_FIELD_XY( enemies, speed.x, speed.y );
```

This works for an array of vectors as well: `UB_FIELD_XY( positions, x, y )`.

## Wrong types

`UB_FIELD_XY` and `UB_XY` are checked by the compiler. A member of the wrong type is a warning in most C compilers and an error in C++.

The other macros note the type they were given, and `ub_step` refuses one that cannot be right. It returns `UB_BAD_INPUT`, moves nothing and says why in `problem`, for example "radius is not a float".

Neither can tell that you named the wrong float. MSVC compiling C without `/std:c11` only lets the step check sizes, so prefer `UB_FIELD_XY` there. `UB_STREAM` is not checked at all.

## Doubles

Streams hold 32-bit floats. If your numbers are doubles, define `UB_DOUBLE` for the whole build, so for your game and `unboxed2d.c` alike. With CMake, set the option `UB_DOUBLE` to `ON`. If the two disagree, the game does not link.

- It applies to every number in a stream: `position`, `angle`, `radius`, `mass` and the rest. You cannot mix the two.
- `ub_vec2`, shapes, joints and queries stay float, so your doubles need a vector type of your own.
- It saves you copying. It does not add precision, because the physics works in floats. What it moves is written back rounded to a float.

Fixed-point numbers are not supported.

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
