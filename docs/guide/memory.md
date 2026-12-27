---
description: The one block of memory. Sizing it, growing it, saving it, rolling back.
---

# Memory and snapshots

The library never allocates. You pass one block, zeroed the first time and aligned like `malloc`'s. The simplest is a static array.

## How big?

`ub_memory_guess( bodies, joints )` gives a starting size. A pile of 200 bodies uses about 450 KB. If it is too small, the step returns `UB_NEED_MEMORY`, says how much it needs and has changed nothing. Grow the block, keep its contents and call again.

```c
static void *memory;
static size_t size;

static ub_result step_and_grow( void )
{
	ub_result r;
	while ( ( r = ub_step( memory, size, &scene, dt ) ).status == UB_NEED_MEMORY )
	{
		void *bigger = realloc( memory, r.bytes_needed );
		if ( !bigger ) break;
		memset( (char *)bigger + size, 0, r.bytes_needed - size );
		memory = bigger;
		size = r.bytes_needed;
	}
	return r;
}
```

## What is in it

A cache. How hard things were pressing on each other last step, what is asleep, and what each joint was doing. Tall stacks need it to stand still. Zero it and the game carries on, with a small wobble. Do that when you load a new level.

## Snapshots and rollback

There are no pointers in it between steps. Copy the block and your own arrays and you have saved the simulation. Copy them back and it continues exactly the same, on the same machine and build.

## Two simulations

Use two blocks. There are no globals, so they can run on two threads.

## Bad input

A position that is not a number, a shape with no size or two bodies with the same name give `UB_BAD_INPUT`. `problem` says what is wrong in words, `bad_body` says who, and nothing has been changed.
