---
description: Walls and floors without entities. Tiles without seams, ropes you can jump through and drop through, smooth ground, conveyor belts.
---

# Levels, tiles and ropes

Walls do not need to be bodies. A level is an array of shapes in world positions.

```c
walls[0] = ub_box( ( ub_vec2 ){ 0, -1 }, ( ub_vec2 ){ 20, 1 } );
walls[1] = ub_box( ( ub_vec2 ){ -20, 5 }, ( ub_vec2 ){ 1, 5 } );
scene.level_shapes = walls;
scene.level_shape_count = 2;
```

That array is indexed again every step, so you can change it at any time. Sleeping bodies only wake if the ground they rest on, or the space they are in, is different. For a big level that rarely changes, build a space once and pass that instead.

```c
size_t bytes = ub_space_bytes( wall_count );
ub_space_build( &level, malloc( bytes ), bytes, walls, wall_count, 1 );
scene.level = &level;
```

The last argument is `units_per_meter` and must match the scene's. Keep the memory for as long as you use the space.

## Tiles

One box per tile is fine. Where solid tiles of the same `layer` and `hits` sit side by side, the sides that touch are ignored, so nothing catches on the seams. Merging tiles into bigger boxes makes the level faster to search. The [platformer example](/examples/ecs_platformer) has a short function that does it.

## Ropes and one-way platforms

Set `one_way` to the direction the solid side faces.

```c
ub_shape rope = ub_box( ( ub_vec2 ){ 5, 3 }, ( ub_vec2 ){ 2, 0.1f } );
rope.surface.one_way = ( ub_vec2 ){ 0, 1 }; /* y up. With y down use 0, -1 */
```

You can jump up through it and stand on top. If you build a bridge from tiles of slightly different heights, give the character a [`step_up`](./characters#small-ledges), or it falls through where the next tile is higher. To drop through, set `UB_DROP` in the body's flags for one step.

```c
int down_pressed = 1;
crates[0].flags = UB_FIXED_ROTATION | ( down_pressed ? UB_DROP : 0 );
```

## Smooth ground

For hills, use a chain: one line per edge, solid on one side, with no bumps where edges meet.

```c
ub_vec2 hill[] = { { 20, 0 }, { 10, 2 }, { 0, 0 }, { -20, 0 } };
wall_count += ub_chain( &walls[wall_count], hill, 4, 0 );
```

An edge going towards +x is solid on its -y side. So with y up, list the ground from right to left. With y down, left to right.

## Conveyor belts

`surface.belt` is a speed along the surface. With y up, positive carries things to the right along the top. With y down it is the left.

## Telling walls apart

`surface.tag` is yours. It comes back in contacts as `tag_a` or `tag_b` and in query hits as `tag`.
