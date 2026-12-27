---
description: What hit what, how hard, when it began and ended, and how to change or ignore a contact before it is solved.
---

# Contacts

`ub_step` returns an array of contacts. It lives in your memory block and is valid until the next call.

```c
static double memory[32 * 1024];
r = ub_step( memory, sizeof memory, &scene, dt );
for ( int i = 0; i < r.contact_count; ++i )
{
	const ub_contact *c = &r.contacts[i];
	if ( ( c->flags & UB_BEGAN ) && c->hit_speed > 2 ) play_sound( c->hit_speed );
}
```

| Flag | Meaning |
|---|---|
| `UB_TOUCHING` | They are touching |
| `UB_BEGAN` | They were not last step |
| `UB_ENDED` | They were last step and are not now. Listed once |
| `UB_TRIGGER` | One of them is a sensor |

## Whose contact is it?

`a` and `b` are [names](./your-data#names), and `normal` points from `a` to `b`. `b` may be `UB_LEVEL`; `a` never is. The order depends on the names, so check both.

```c
static int is_on_ground( ub_result r, uint64_t me )
{
	for ( int i = 0; i < r.contact_count; ++i )
	{
		const ub_contact *c = &r.contacts[i];
		if ( !( c->flags & UB_TOUCHING ) || ( c->flags & UB_TRIGGER ) ) continue;
		if ( c->a == me && c->normal.y < -0.7f ) return 1; /* y up: down is away from me */
		if ( c->b == me && c->normal.y > 0.7f ) return 1;
	}
	return 0;
}
```

With y down, swap the signs.

## Sensors

```c
for ( int i = 0; i < r.contact_count; ++i )
{
	const ub_contact *c = &r.contacts[i];
	if ( ( c->flags & UB_BEGAN ) && ( ( c->a == hero && c->b == door ) || ( c->a == door && c->b == hero ) ) ) open_door();
}
```

## Changing contacts before they are solved

Where Box2D has a pre-solve callback, here the step comes in two halves and you write a loop in between.

```c
static double memory[32 * 1024];
r = ub_find_contacts( memory, sizeof memory, &scene, dt );
if ( r.status == UB_OK )
{
	for ( int i = 0; i < r.contact_count; ++i )
		if ( r.contacts[i].tag_b == 5 ) r.contacts[i].flags |= UB_IGNORE; /* ghosts today */
	r = ub_solve( memory, &scene );
}
```

You can change `friction`, `bounce`, `belt` and `rolling` too, and the velocities of bodies. Do not add, remove or move bodies between the two calls. A contact with `count` 0 is something a fast body may reach during this step. Ignoring it works too.
