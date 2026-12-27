---
description: Who is near me, rays, shape casts and nearest point, over the level, the bodies or both. No simulation needed.
---

# Queries

A `ub_space` is a set of shapes arranged for fast lookup. Build one from level shapes or from bodies, then ask it things. None of this needs `ub_step`.

| Question | Function |
|---|---|
| What overlaps this shape? | `ub_overlap` |
| What is closest to this point? | `ub_nearest` |
| What does this line hit first? | `ub_ray` |
| What would this shape hit if it moved? | `ub_cast` |

## Who is near me?

Build a space from the bodies once a tick, then ask as often as you like. This replaces comparing everything with everything.

```c
static double memory[32 * 1024];
ub_space crowd;
if ( ub_space_build_bodies( &crowd, memory, sizeof memory, &scene ) )
{
	ub_shape around = ub_circle( ( ub_vec2 ){ 0, 0 }, 3 );
	ub_hit near[32];
	int count = ub_overlap( &crowd, &around, ( ub_pose ){ crates[0].pos, 0 }, NULL, near, 32 );
	if ( count > 32 ) count = 32; /* it returns how many there are, even if they did not fit */
	for ( int i = 0; i < count; ++i ) printf( "crate %u\n", UB_ID_INDEX( near[i].body ) );
}
```

`ub_space_bytes_bodies` says how much memory that takes. A space is a copy of where things were, so build it again after they move.

## Rays through several spaces

Set `next` and a query carries on into another space.

```c
static double memory[32 * 1024];
ub_space bodies;
ub_space_build_bodies( &bodies, memory, sizeof memory, &scene );
bodies.next = &level;
ub_hit hit;
if ( ub_ray( &bodies, ( ub_vec2 ){ 0, 1 }, ( ub_vec2 ){ 50, 1 }, NULL, &hit ) )
	printf( "hit something %.1f away\n", hit.distance );
```

## Filters

```c
ub_filter filter = { .layer = 1, .hits = 2 | 4, .ignore = &hero, .ignore_count = 1 };
ub_hit hit;
ub_nearest( &level, ( ub_vec2 ){ 0, 0 }, 10, &filter, &hit );
```

`NULL` hits everything except sensors.

## Two shapes

`ub_collide` says where two shapes touch and `ub_distance` how far apart they are. They need no space and no memory.
