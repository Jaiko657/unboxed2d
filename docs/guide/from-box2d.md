---
description: What each Box2D idea is here, from b2World and b2Body to pre-solve callbacks.
---

# Coming from Box2D

The contact solver, joints and collision maths are Box2D's, so things behave the same. What changes is who owns what.

| Box2D | Here |
|---|---|
| `b2CreateWorld` | A zeroed block of memory |
| `b2CreateBody`, `b2DestroyBody` | Add to or remove from your array |
| `b2Body_GetPosition` | Read your own position |
| `b2Body_SetTransform` | Write your own position |
| `b2Body_SetLinearVelocity`, `b2Body_ApplyLinearImpulse` | Write your own velocity |
| `b2Body_ApplyForce` | The `force` and `torque` streams |
| `b2Body_SetTargetTransform` | `ub_velocity_to` |
| `b2_staticBody`, `b2_kinematicBody` | `UB_STATIC`, `UB_KINEMATIC` flags |
| Static bodies for walls | `level` or `level_shapes`. No bodies needed |
| `userData` | The id is yours already. Surfaces have a `tag` |
| `b2Filter` category and mask bits | `layer` and `hits` |
| Contact, sensor and hit events | `r.contacts`, with flags and `hit_speed` |
| Pre-solve callback | A loop between `ub_find_contacts` and `ub_solve` |
| Custom filter callback | `layer` and `hits`, `UB_NO_COLLIDE`, or `UB_IGNORE` |
| Chain shapes | `ub_chain` |
| `b2World_CastRayClosest` | `ub_ray` on a space |
| `b2World_OverlapShape` | `ub_overlap` on a space |
| Mover functions | `ub_slide` |
| Distance, revolute, prismatic, weld, wheel joints | `UB_DISTANCE`, `UB_HINGE`, `UB_SLIDER`, `UB_WELD`, `UB_WHEEL` |
| Motor joint | `UB_DRAG` |
| Filter joint | `UB_NO_COLLIDE` |
| `b2SetLengthUnitsPerMeter` | `scene.units_per_meter` |

`velocity` is of the centre of mass, as in Box2D. `position` is the body's origin. Density has the same default of 1 and friction of 0.6.
