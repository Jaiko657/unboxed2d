---
description: Box2D's physics without Box2D's world. A drop-in C library that works on your data.
layout: home
hero:
  name: Unboxed2D
  text: Box2D's physics without Box2D's world
  tagline: You keep your positions and velocities. Once a tick you say where they are, and they move.
  actions:
    - theme: brand
      text: Quickstart
      link: /guide/quickstart
    - theme: alt
      text: Play the demo
      link: /demo/index.html
      target: _self
    - theme: alt
      text: API reference
      link: /reference/
features:
  - title: Your data stays yours
    details: Arrays of structs, structs of arrays, sparse sets. A pointer and a stride describe all of them. Nothing is copied into a world.
    link: /guide/your-data
  - title: Nothing to create or destroy
    details: A body exists because it is in your array. Writing x = 100 is a teleport.
    link: /guide/moving-things
  - title: Take only the part you need
    details: Two shapes, a ray, a sliding character or the whole simulation. Each works without the others.
    link: /guide/queries
  - title: One block of memory
    details: It never allocates. Copy the block and your arrays and you have a snapshot.
    link: /guide/memory
  - title: Ropes are a setting
    details: One-way surfaces, dropping through, belts and sensors are values on a surface, not callbacks.
    link: /guide/levels
  - title: Ready for LLMs
    details: Every page is also Markdown, with llms.txt and llms-full.txt.
    link: /guide/llms
---

```c
static double memory[32 * 1024]; /* 256 KB, zeroed */

ub_scene scene = { 0 };
scene.gravity          = (ub_vec2){ 0, -10 };
scene.bodies.count     = crate_count;
scene.bodies.position  = UB_FIELD( crates, pos );
scene.bodies.velocity  = UB_FIELD( crates, vel );
scene.bodies.half_size = UB_FIELD( crates, half );
ub_step( memory, sizeof memory, &scene, dt );
```
