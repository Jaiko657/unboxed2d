# Changelog

Versions follow [Semantic Versioning](https://semver.org). Before 1.0 the API may change in any minor version, and each change is listed here.

## 0.2.0

- New `step_up` stream: a body standing on something climbs ledges up to that high instead of stopping.
- A body with a bad value, a broken shape or a repeated id is now left out of the step instead of stopping everything. **Changed:** `status` is `UB_OK` in that case, and the new `skipped_bodies` says how many there were. `UB_BAD_INPUT` is only for scenes that make no sense.
- Changing the level wakes only the sleeping bodies it affects. It used to wake all of them.

A memory block saved with 0.1.0 is treated as empty.

## 0.1.0

First version.

- A full simulation step over your own arrays, with no world to create or keep in sync
- Circles, capsules, lines, boxes, convex polygons, compound bodies and smooth chains
- One-way surfaces, sensors, layers, conveyor belts, friction, bounce and rolling resistance
- Seven kinds of joint, with limits, motors and springs
- Sleeping, and protection against fast bodies going through walls
- Overlap, nearest, ray, shape cast and character sliding, with or without a simulation
- A step in two halves for editing contacts
