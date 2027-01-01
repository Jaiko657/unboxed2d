---
description: Two ways to make a character, with and without the simulation. Jumping, ground checks, ropes.
---

# Characters

The library does not know what a player is. There are two good ways to make one.

## As a body you steer

It pushes crates, rides lifts and stands on ropes without extra work. This is what the demo does.

- `UB_FIXED_ROTATION`, so it stays upright, and `UB_NEVER_SLEEP`.
- Friction 0, so it does not stick to walls. You set its speed yourself.
- A little `radius` on its box to round the corners.

```c
Crate *me = &crates[0];
int left = 0, right = 1, jump = 0, down = 0, on_ground = 1;

me->vel.x = 6 * (float)( right - left );
if ( jump && on_ground ) me->vel.y = 8;
me->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP | ( down ? UB_DROP : 0 );
```

### Small ledges

A box stops dead at a ledge one pixel high. Say how high it may step, in your units, and it climbs instead without losing speed.

```c
static float step_up = 0.3f;
scene.bodies.step_up = UB_ALL( &step_up ); /* or a stream, one for each body */
```

It works on the level, static bodies and platforms, while the character is standing on something. A wall built from small tiles is still a wall, and it does not step up where there is no room.

Ropes and one-way platforms are climbed as well, if their top is no higher than that above its feet. Jumping up through one and `UB_DROP` work as before.

### On the ground?

Find out whether it is on the ground from the [contacts](./contacts#whose-contact-is-it).

## Without a simulation

`ub_slide` moves a shape through a space and slides along what it hits. It is enough for a whole platformer or top-down game.

```c
static ub_vec2 at, speed;
ub_shape body = ub_capsule( ( ub_vec2 ){ 0, -0.4f }, ( ub_vec2 ){ 0, 0.4f }, 0.3f );

speed.y -= 20 * dt;
ub_slide_result moved = ub_slide( &level, &body, ( ub_pose ){ at, 0 }, speed, dt, NULL );
at = moved.position;
speed = moved.velocity; /* what is left after hitting things */

int on_ground = 0;
for ( int i = 0; i < moved.hit_count; ++i ) on_ground |= moved.hits[i].normal.y > 0.7f;
```

`step_up` is part of the simulation, so `ub_slide` does not use it. To drop through a rope, pass a filter with `drop` set. To collide with bodies as well as the level, chain two spaces with [`next`](./queries#rays-through-several-spaces) and put the character itself in `ignore`.
