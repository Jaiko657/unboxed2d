---
description: Measured against Box2D, and the known limits.
---

# Speed and limits

## Compared with Box2D

One thread of a 2.1 GHz Xeon, gcc -O2, all bodies awake, 4 substeps. Milliseconds per step:

| Scene | Unboxed2D | Box2D with AVX2 | Box2D without SIMD |
|---|---|---|---|
| Stack of 10 | 0.013 | 0.006 | 0.010 |
| Pyramid of 190 crates | 0.40 | 0.06 | 0.15 |
| Mixed pile of 200 | 0.38 | 0.10 | 0.20 |
| Mixed pile of 1000 | 2.0 | 0.44 | 0.95 |
| 30 hinges | 0.030 | 0.016 | 0.016 |

It is slower: usually two to three times when neither uses SIMD, and four to seven times when Box2D uses AVX2. 200 busy bodies take about 2% of a 60 Hz frame on that machine. If you need thousands of moving bodies, use Box2D.

After ten seconds the 190-crate pyramid was within 7 mm of Box2D's on average, and the hinge chain matched to under a millimetre. You can run the comparison yourself with `make versus`.

## Limits

- One thread, no SIMD.
- Every body is read each step, even a sleeping one. That suits hundreds of bodies, not tens of thousands.
- Polygons have at most 8 points. Use several parts for more.
- Never run on a real Wii. The tests pass on an emulated processor of the same family. Speed there is unknown.
- Results repeat exactly on one machine and build. Different compilers or processors may drift apart.
- Not carried over from Box2D yet: its newest joints (motion lock, mover and pogo), recording and replay, and the explosion helper. For an explosion, use `ub_overlap` and a loop that writes velocities.
