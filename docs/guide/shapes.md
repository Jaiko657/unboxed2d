---
description: One to eight points and a radius. Boxes, circles, capsules, polygons, compound bodies, friction, layers.
---

# Shapes and surfaces

A shape is one to eight points and a radius. One point is a circle, two are a capsule or a line, and three or more are a convex polygon. The radius rounds all of them.

```c
ub_shape ball = ub_circle( ( ub_vec2 ){ 0, 0 }, 0.5f );
ub_shape pill = ub_capsule( ( ub_vec2 ){ 0, -0.4f }, ( ub_vec2 ){ 0, 0.4f }, 0.3f );
ub_shape crate = ub_box( ( ub_vec2 ){ 0, 0 }, ( ub_vec2 ){ 0.5f, 0.5f } );
ub_vec2 corners[] = { { 0, 0 }, { 2, 0 }, { 0, 1 } };
ub_shape ramp = ub_polygon( corners, 3 );
crate.radius = 0.05f; /* rounded, and that much bigger all round */
```

## Giving a body its shape

- `half_size`: a box around the position.
- `radius`: a circle. With `half_size` as well, a rounded box.
- `shape`: a stream of `ub_shape`, for anything else.
- `scene.parts`: extra shapes for bodies made of several.

```c
ub_part parts[] = {
	{ UB_ID( 7, 0 ), ub_box( ( ub_vec2 ){ 0, 0 }, ( ub_vec2 ){ 1, 0.2f } ) },
	{ UB_ID( 7, 0 ), ub_circle( ( ub_vec2 ){ 0, 0.6f }, 0.4f ) },
};
scene.parts = parts;
scene.part_count = 2;
```

A body can use any mix of them. Mass and the centre of mass come from area and density, unless you pass a `mass` stream.

## Surfaces

Friction, bounce and the rest belong to a surface. The shape functions fill in friction 0.6 and density 1. For `half_size` and `radius` bodies, use the `surface` stream.

```c
crates[0].surface = ub_surface_default();
crates[0].surface.bounce = 0.5f;
scene.bodies.surface = UB_FIELD( crates, surface );
```

::: warning
A zeroed `ub_surface` has no friction and no density. Start from `ub_surface_default()`. If you pass no `surface` stream at all, you get the defaults.
:::

## Who hits whom

`layer` says what something is and `hits` says what it collides with. Two things collide if each one's `layer` is in the other's `hits`. Zero means layer 1 that hits everything.

```c
enum { WORLD = 1, HERO = 2, ENEMY = 4 };
crates[0].surface.layer = ENEMY;
crates[0].surface.hits = WORLD | HERO; /* enemies walk through each other */
```

## Sensors

A surface with the `UB_SENSOR` flag reports [contacts](./contacts) and nothing bumps into it. Sensors do not see other sensors.
