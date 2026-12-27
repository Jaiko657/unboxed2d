---
description: Hinges, ropes, springs, sliders, wheels, welds and dragging with the mouse, kept in your own array.
---

# Joints

Joints are an array of yours. Add one to make it, leave it out to remove it. If either body is gone the joint is skipped.

```c
joints[joint_count++] = ( ub_joint ){
	.kind = UB_HINGE,
	.a = UB_LEVEL, /* pinned to a point in space */
	.b = UB_ID( 3, 0 ),
	.anchor_a = { 0, 10 },
	.anchor_b = { -0.5f, 0 }, /* from the body's position, turning with it */
};
scene.joints = joints;
scene.joint_count = joint_count;
```

| Kind | What it does |
|---|---|
| `UB_DISTANCE` | A rod of a fixed `length`, a rope or a spring |
| `UB_HINGE` | Keeps two anchors together, free to turn |
| `UB_SLIDER` | `b` slides along `axis` and cannot turn |
| `UB_WELD` | Stuck together. A `spring` makes it bend |
| `UB_WHEEL` | `b` spins freely and is sprung along `axis` |
| `UB_DRAG` | Pulls `anchor_b` to `anchor_a`, no harder than `max_force` |
| `UB_NO_COLLIDE` | Only lets the two overlap |

Joined bodies do not collide with each other unless you set `collide`.

## Rope

```c
ub_joint rope = { .kind = UB_DISTANCE, .a = UB_ID( 1, 0 ), .b = UB_ID( 2, 0 ), .limit = 1, .min = 0, .max = 3 };
```

`limit` keeps the distance between `min` and `max`. Without it, the joint is a rigid rod of `length`.

## Motor

```c
ub_joint fan = { .kind = UB_HINGE, .a = UB_LEVEL, .b = UB_ID( 4, 0 ), .motor_speed = 6, .motor_max = 50 };
```

## Dragging with the mouse

Add this joint only while the button is down.

```c
ub_vec2 mouse = { 3, 4 }, grabbed_at = { 0, 0 };
ub_joint drag = { .kind = UB_DRAG, .a = UB_LEVEL, .b = UB_ID( 5, 0 ), .anchor_a = mouse, .anchor_b = grabbed_at, .max_force = 200 };
```

::: tip
Give it a `max_force`. A joint with unlimited strength can crush things through walls.
:::

## Breaking

Each step writes back how hard the joint pulled.

```c
for ( int i = 0; i < joint_count; ++i )
	if ( joints[i].force > 500 ) joints[i--] = joints[--joint_count];
```
