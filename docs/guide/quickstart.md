---
description: From nothing to a falling stack of crates in one file.
---

# Quickstart

Copy [`single_header/unboxed2d.h`](https://github.com/Jaiko657/unboxed2d/blob/main/single_header/unboxed2d.h) next to this file. Other ways to add the library are in [Install](./install).

```c
#define UNBOXED2D_IMPLEMENTATION /* in one file only */
#include "unboxed2d.h"
#include <stdio.h>

typedef struct Box { ub_vec2 pos, vel, half; float angle, spin; } Box;

int main( void )
{
	static double memory[32 * 1024]; /* zeroed, 256 KB */

	Box boxes[5] = { 0 };
	for ( int i = 0; i < 5; ++i )
	{
		boxes[i].pos = ( ub_vec2 ){ 0, 1 + 1.5f * (float)i };
		boxes[i].half = ( ub_vec2 ){ 0.5f, 0.5f };
	}
	ub_shape ground = ub_box( ( ub_vec2 ){ 0, -1 }, ( ub_vec2 ){ 20, 1 } );

	ub_scene scene = { 0 };
	scene.gravity = ( ub_vec2 ){ 0, -10 };
	scene.level_shapes = &ground;
	scene.level_shape_count = 1;
	scene.bodies.count = 5;
	scene.bodies.position = UB_FIELD( boxes, pos );
	scene.bodies.velocity = UB_FIELD( boxes, vel );
	scene.bodies.half_size = UB_FIELD( boxes, half );
	scene.bodies.angle = UB_FIELD( boxes, angle );
	scene.bodies.spin = UB_FIELD( boxes, spin );

	for ( int tick = 0; tick < 180; ++tick )
	{
		ub_result r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
		if ( r.status != UB_OK ) return 1;
	}
	for ( int i = 0; i < 5; ++i ) printf( "box %d is at height %.2f\n", i, boxes[i].pos.y );
	return 0;
}
```

```sh
cc main.c -lm && ./a.out
```

The boxes end up stacked, half a metre above the ground and then a metre apart.

## What just happened

- `ub_scene` is only the arguments to a call. The library keeps nothing from it.
- [Streams](./your-data) such as `UB_FIELD( boxes, pos )` say where a value lives in your data. The library read and wrote your array directly.
- `memory` is a cache of what was pressing on what, and what has gone to sleep. It must be zeroed the first time. See [Memory](./memory).
- `half_size` was enough to describe the bodies. For anything other than boxes and circles, see [Shapes](./shapes).

## Next

- Walls, tiles and ropes: [Levels](./levels)
- Finding out what hit what: [Contacts](./contacts)
- A jumping character: [Characters](./characters)
- Working in pixels: [Units](./units)
