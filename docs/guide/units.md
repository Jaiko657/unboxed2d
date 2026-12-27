---
description: Metres, pixels, y up or down, time steps and substeps.
---

# Units and tuning

## Length

Use any unit, and say how many of yours make a metre.

```c
scene.units_per_meter = 32; /* pixels, with a person about 60 tall */
scene.gravity = ( ub_vec2 ){ 0, 900 }; /* pixels per second squared, y down */
```

Everything you pass or get is in your units. The library needs to know the scale because its tolerances suit things between 0.1 and 10 metres. Overlaps of half a centimetre are allowed, for example. If your game has tiny things, such as pool balls, pretend they are bigger. The [pool example](/examples/pool_table) does.

Mass is in kilograms and density per square metre, whatever your length unit is.

## y up or down

Both work. Point gravity the way you want. Two things depend on it: which way `one_way` points, and the order of points in a [chain](./levels#smooth-ground).

## Time

Use a fixed `dt`, usually 1/60 of a second. Collect real time and take as many steps as fit.

```c
static double memory[32 * 1024];
static float owed;
float frame_time = 0.017f;
owed += frame_time;
if ( owed > 0.1f ) owed = 0.1f; /* do not try to catch up after a long pause */
for ( ; owed >= dt; owed -= dt ) ub_step( memory, sizeof memory, &scene, dt );
```

## Substeps

`scene.substeps` is 4 unless you set it. More makes stacks and joints stiffer, and costs about as much more time as you would expect. Raise it before making `dt` smaller.
