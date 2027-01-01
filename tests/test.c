/* Every promise made in unboxed2d.h, checked. Run with `make test`. */
#include "../unboxed2d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

static int checks, failures;
static const char *test_name;
#define CHECK( cond, ... )                                                                                             \
	do                                                                                                                 \
	{                                                                                                                  \
		++checks;                                                                                                      \
		if ( !( cond ) )                                                                                               \
		{                                                                                                              \
			++failures;                                                                                                \
			printf( "FAIL %s, line %d: %s\n     ", test_name, __LINE__, #cond );                                       \
			printf( __VA_ARGS__ );                                                                                     \
			printf( "\n" );                                                                                            \
		}                                                                                                              \
	} while ( 0 )

#define DT ( 1.0f / 60 )
static ub_vec2 v2( float x, float y ) { return ( ub_vec2 ){ x, y }; }

typedef struct Thing
{
	ub_vec2 pos, vel, half;
	float angle, spin, radius;
	uint32_t id, gen, flags;
	ub_surface surface;
} Thing;

typedef struct Sim
{
	char *mem;
	size_t bytes;
	Thing t[600];
	int n;
	ub_scene scene;
	ub_shape level[64];
	ub_result r;
} Sim;

static Sim *sim_new( void )
{
	Sim *s = calloc( 1, sizeof *s );
	s->bytes = 8 << 20;
	s->mem = calloc( 1, s->bytes );
	s->scene.gravity = v2( 0, -10 );
	s->scene.level_shapes = s->level;
	ub_bodies *b = &s->scene.bodies;
	b->position = UB_FIELD( s->t, pos );
	b->velocity = UB_FIELD( s->t, vel );
	b->half_size = UB_FIELD( s->t, half );
	b->angle = UB_FIELD( s->t, angle );
	b->spin = UB_FIELD( s->t, spin );
	b->radius = UB_FIELD( s->t, radius );
	b->id = UB_FIELD( s->t, id );
	b->generation = UB_FIELD( s->t, gen );
	b->flags = UB_FIELD( s->t, flags );
	b->surface = UB_FIELD( s->t, surface );
	return s;
}

static void sim_free( Sim *s )
{
	free( s->mem );
	free( s );
}

static Thing *add( Sim *s, float x, float y, float hx, float hy )
{
	Thing *t = s->t + s->n;
	memset( t, 0, sizeof *t );
	t->pos = v2( x, y );
	t->half = v2( hx, hy );
	t->id = (uint32_t)s->n++;
	t->surface = ub_surface_default();
	return t;
}

static ub_surface *wall( Sim *s, ub_shape shape )
{
	s->level[s->scene.level_shape_count] = shape;
	return &s->level[s->scene.level_shape_count++].surface;
}

static void step( Sim *s, int times )
{
	for ( int i = 0; i < times; ++i )
	{
		s->scene.bodies.count = s->n;
		s->r = ub_step( s->mem, s->bytes, &s->scene, DT );
		if ( s->r.status != UB_OK )
		{
			CHECK( 0, "status %d: %s", s->r.status, s->r.problem ? s->r.problem : "" );
			return;
		}
	}
}

static const ub_contact *contact_with( const Sim *s, uint32_t id, int flag )
{
	for ( int i = 0; i < s->r.contact_count; ++i )
	{
		const ub_contact *c = s->r.contacts + i;
		if ( ( UB_ID_INDEX( c->a ) == id || ( c->b != UB_LEVEL && UB_ID_INDEX( c->b ) == id ) ) && ( c->flags & flag ) ) return c;
	}
	return NULL;
}

static float rnd( float lo, float hi )
{
	static uint32_t x = 12345;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return lo + ( hi - lo ) * (float)( x >> 8 ) / 16777216.0f;
}

/* ------------------------------------------------------------------ tests */

static Sim *stack( int height )
{
	Sim *s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	for ( int i = 0; i < height; ++i ) add( s, 0, 0.5f + 1.02f * (float)i, 0.5f, 0.5f );
	return s;
}

static void stacks_settle_and_sleep( void )
{
	Sim *s = stack( 12 );
	step( s, 300 );
	CHECK( s->r.awake_count == 0, "%d still awake", s->r.awake_count );
	for ( int i = 0; i < s->n; ++i )
	{
		CHECK( fabsf( s->t[i].pos.y - ( 0.5f + (float)i ) ) < 0.08f, "crate %d at y %f", i, s->t[i].pos.y );
		CHECK( fabsf( s->t[i].pos.x ) < 0.05f, "crate %d at x %f", i, s->t[i].pos.x );
	}
	Thing before[12];
	memcpy( before, s->t, sizeof before );
	step( s, 100 );
	CHECK( memcmp( before, s->t, sizeof before ) == 0, "sleeping bodies were written to" );
	sim_free( s );
}

static void writing_a_position_just_works( void )
{
	Sim *s = stack( 5 );
	step( s, 300 );
	CHECK( s->r.awake_count == 0, "not asleep" );
	s->t[4].pos = v2( 10, 5 ); /* through nothing, no call needed */
	step( s, 1 );
	CHECK( s->r.awake_count > 0, "the teleport was not noticed" );
	CHECK( fabsf( s->t[4].pos.x - 10 ) < 0.01f && s->t[4].pos.y > 4.9f, "%f %f", s->t[4].pos.x, s->t[4].pos.y );
	step( s, 300 );
	CHECK( fabsf( s->t[4].pos.y - 0.5f ) < 0.02f, "did not fall, y %f", s->t[4].pos.y );
	s->t[0].pos.x = -20; /* pull the bottom one out */
	step( s, 300 );
	CHECK( fabsf( s->t[1].pos.y - 0.5f ) < 0.02f, "the rest hung in the air, y %f", s->t[1].pos.y );
	s->t[3].vel.x = 5;
	step( s, 1 );
	CHECK( s->t[3].pos.x > 0.05f, "a shove was ignored" );
	sim_free( s );
}

static void leaving_the_array_is_enough( void )
{
	Sim *s = stack( 6 );
	step( s, 300 );
	CHECK( s->r.awake_count == 0, "not asleep" );
	s->t[0] = s->t[--s->n]; /* swap remove: bottom crate gone, top one moves slot */
	step( s, 1 );
	CHECK( s->r.awake_count > 0, "still asleep on nothing" );
	int ended = 0;
	for ( int i = 0; i < s->r.contact_count; ++i ) ended += ( s->r.contacts[i].flags & UB_ENDED ) != 0;
	CHECK( ended == 2, "%d ended contacts, wanted 2", ended );
	step( s, 400 );
	float low = 100;
	for ( int i = 0; i < s->n; ++i ) low = fminf( low, s->t[i].pos.y );
	CHECK( fabsf( low - 0.5f ) < 0.02f, "lowest crate at %f", low );
	CHECK( s->r.awake_count == 0, "did not settle again" );
	sim_free( s );
}

static void array_order_does_not_matter_to_the_cache( void )
{
	Sim *s = stack( 10 );
	s->scene.no_sleep = 1;
	step( s, 300 );
	float drift = 0;
	for ( int k = 0; k < 200; ++k )
	{
		int a = (int)rnd( 0, 9.99f ), b = (int)rnd( 0, 9.99f );
		Thing t = s->t[a];
		s->t[a] = s->t[b];
		s->t[b] = t;
		step( s, 1 );
		for ( int i = 0; i < s->n; ++i ) drift = fmaxf( drift, fabsf( s->t[i].vel.y ) );
	}
	CHECK( drift < 0.02f, "shuffling the array disturbed the stack by %f", drift );
	sim_free( s );
}

static void reused_ids_need_a_generation( void )
{
	Sim *s = stack( 1 );
	step( s, 60 );
	CHECK( contact_with( s, 0, UB_TOUCHING ) != NULL, "no contact" );
	s->t[0].gen = 1;
	step( s, 1 );
	const ub_contact *c = contact_with( s, 0, UB_BEGAN );
	CHECK( c && c->a == UB_ID( 0, 1 ), "the new body inherited the old contact" );
	CHECK( contact_with( s, 0, UB_ENDED ) != NULL, "the old one never ended" );
	sim_free( s );
}

static void ropes( void )
{
	/* The same rope in metres with y up, and in 32 pixel metres with y down. */
	for ( int px = 0; px < 2; ++px )
	{
		float k = px ? 32.0f : 1.0f, up = px ? -1.0f : 1.0f;
		Sim *s = sim_new();
		s->scene.units_per_meter = k;
		s->scene.gravity = v2( 0, -20 * k * up );
		wall( s, ub_box( v2( 0, -1 * k * up ), v2( 50 * k, 1 * k ) ) );
		ub_surface *rope = wall( s, ub_box( v2( 0, 2.875f * k * up ), v2( 2 * k, 0.125f * k ) ) );
		rope->one_way = v2( 0, up );
		Thing *p = add( s, 0, 0.75f * k * up, 0.4f * k, 0.75f * k );
		p->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP;
		step( s, 30 );
		p->vel.y = 13 * k * up; /* jump */
		float top = 0;
		for ( int i = 0; i < 40; ++i )
		{
			step( s, 1 );
			top = fmaxf( top, p->pos.y * up / k );
			if ( p->vel.y * up > 0.5f * k ) CHECK( contact_with( s, 0, UB_BEGAN ) == NULL || p->pos.y * up / k > 3.6f, "bumped the rope from below" );
		}
		CHECK( top > 4.2f, "the rope blocked the jump, top %f", top );
		step( s, 60 );
		CHECK( fabsf( p->pos.y * up / k - 3.75f ) < 0.03f, "not standing on the rope, y %f", p->pos.y * up / k );
		step( s, 120 );
		CHECK( fabsf( p->pos.y * up / k - 3.75f ) < 0.03f, "sank into the rope, y %f", p->pos.y * up / k );
		p->flags |= UB_DROP; /* press down, for one tick */
		step( s, 1 );
		p->flags &= ~(uint32_t)UB_DROP;
		CHECK( contact_with( s, 0, UB_ENDED ) != NULL, "letting go was not reported" );
		step( s, 90 );
		CHECK( fabsf( p->pos.y * up / k - 0.75f ) < 0.03f, "did not drop through, y %f", p->pos.y * up / k );
		/* However fast it comes down, it must land. */
		for ( float speed = 5; speed <= 160; speed *= 2 )
			for ( int o = 0; o < 7; ++o )
			{
				p->pos = v2( 0, ( 6 + 0.13f * (float)o ) * k * up );
				p->vel = v2( 0, -speed * k * up );
				step( s, 60 );
				CHECK( fabsf( p->pos.y * up / k - 3.75f ) < 0.03f, "fell through at speed %f, y %f", speed, p->pos.y * up / k );
			}
		sim_free( s );
	}
}

static void nothing_tunnels( void )
{
	for ( int kind = 0; kind < 4; ++kind )
		for ( float speed = 10; speed < 390; speed *= 1.37f )
		{
			Sim *s = sim_new();
			s->scene.gravity = v2( 0, 0 );
			if ( kind == 0 ) wall( s, ub_line( v2( 5, -5 ), v2( 5, 5 ) ) );
			else wall( s, ub_box( v2( 5, 0 ), v2( 0.02f, 5 ) ) );
			Thing *t = add( s, 0, 0, 0.1f, 0.1f );
			if ( kind == 2 ) t->half = v2( 0, 0 ), t->radius = 0.1f;
			if ( kind == 3 ) t->half = v2( 0.3f, 0.05f ), t->spin = 20;
			t->vel = v2( speed, 1 );
			step( s, 60 );
			CHECK( t->pos.x < 5.1f, "kind %d went through at %f, x %f", kind, speed, t->pos.x );
			sim_free( s );
		}
	/* A bullet against something that moves, and a box knocked at a wall. */
	Sim *s = sim_new();
	s->scene.gravity = v2( 0, 0 );
	add( s, 5, 0, 0.05f, 2 );
	Thing *b = add( s, 0, 0, 0.05f, 0.05f );
	b->flags = UB_BULLET;
	b->vel.x = 300;
	step( s, 10 );
	CHECK( s->t[0].vel.x > 0.1f && b->pos.x < s->t[0].pos.x, "the bullet missed" );
	sim_free( s );
	s = sim_new();
	s->scene.gravity = v2( 0, 0 );
	wall( s, ub_line( v2( 3, -5 ), v2( 3, 5 ) ) );
	add( s, 1, 0, 0.1f, 0.1f );
	Thing *heavy = add( s, 0, 0, 0.5f, 0.5f );
	heavy->surface.density = 100;
	heavy->vel.x = 250;
	step( s, 30 );
	CHECK( s->t[0].pos.x < 3.1f, "knocked through the wall to %f", s->t[0].pos.x );
	sim_free( s );
}

static void split_step( void )
{
	Sim *s = sim_new();
	wall( s, ub_box( v2( 0, -0.05f ), v2( 50, 0.05f ) ) );
	Thing *ghost = add( s, 0, 3, 0.2f, 0.2f ), *solid = add( s, 5, 3, 0.2f, 0.2f );
	ghost->vel.y = solid->vel.y = -60;
	s->scene.bodies.count = s->n;
	for ( int i = 0; i < 60; ++i )
	{
		ub_result r = ub_find_contacts( s->mem, s->bytes, &s->scene, DT );
		CHECK( r.status == UB_OK, "find failed" );
		for ( int k = 0; k < r.contact_count; ++k )
			if ( UB_ID_INDEX( r.contacts[k].a ) == 0 ) r.contacts[k].flags |= UB_IGNORE;
		r = ub_solve( s->mem, &s->scene );
		CHECK( r.status == UB_OK, "solve failed" );
	}
	CHECK( ghost->pos.y < -5, "an ignored contact stopped a fast body, y %f", ghost->pos.y );
	CHECK( fabsf( solid->pos.y - 0.2f ) < 0.02f, "y %f", solid->pos.y );
	CHECK( ub_solve( s->mem, &s->scene ).status == UB_BAD_INPUT, "solve without find" );

	/* Whole step and two halves are the same thing. */
	Sim *a = stack( 5 ), *b = stack( 5 );
	a->scene.bodies.count = b->scene.bodies.count = 5;
	a->t[2].vel.x = b->t[2].vel.x = 3;
	for ( int i = 0; i < 100; ++i )
	{
		ub_step( a->mem, a->bytes, &a->scene, DT );
		ub_find_contacts( b->mem, b->bytes, &b->scene, DT );
		ub_solve( b->mem, &b->scene );
	}
	CHECK( memcmp( a->t, b->t, sizeof a->t ) == 0, "ub_step differs from its halves" );
	sim_free( a );
	sim_free( b );
	sim_free( s );
}

static void running_out_of_memory( void )
{
	Sim *a = stack( 30 ), *b = stack( 30 );
	b->bytes = 128;
	b->mem = realloc( b->mem, b->bytes );
	memset( b->mem, 0, b->bytes );
	int grew = 0;
	a->scene.bodies.count = b->scene.bodies.count = 30;
	for ( int i = 0; i < 200; ++i )
	{
		step( a, 1 );
		for ( ;; )
		{
			Thing before[30];
			memcpy( before, b->t, sizeof before );
			ub_result r = ub_step( b->mem, b->bytes, &b->scene, DT );
			if ( r.status == UB_OK ) break;
			CHECK( r.status == UB_NEED_MEMORY && r.bytes_needed > b->bytes, "asked for %zu, had %zu", r.bytes_needed, b->bytes );
			CHECK( memcmp( before, b->t, sizeof before ) == 0, "a failed step changed something" );
			b->mem = realloc( b->mem, r.bytes_needed );
			b->bytes = r.bytes_needed;
			if ( ++grew > 50 ) { CHECK( 0, "never satisfied" ); return; }
		}
	}
	CHECK( memcmp( a->t, b->t, sizeof a->t ) == 0, "growing the memory changed the result" );
	CHECK( b->bytes < 1 << 20, "wanted %zu bytes for 30 crates", b->bytes );
	size_t guess = ub_memory_guess( 30, 0 );
	CHECK( guess >= a->r.bytes_needed && guess < 8 * a->r.bytes_needed, "guess %zu, needed %zu", guess, a->r.bytes_needed );
	sim_free( a );
	sim_free( b );
}

static void snapshots_and_wiping( void )
{
	Sim *s = stack( 20 );
	s->t[7].vel.x = 2;
	step( s, 50 );
	size_t bytes = s->bytes;
	char *saved = malloc( bytes );
	Thing then[20], after[20];
	memcpy( saved, s->mem, bytes );
	memcpy( then, s->t, sizeof then );
	step( s, 100 );
	memcpy( after, s->t, sizeof after );
	char *elsewhere = malloc( bytes ); /* and at another address */
	memcpy( elsewhere, saved, bytes );
	free( s->mem );
	s->mem = elsewhere;
	memcpy( s->t, then, sizeof then );
	step( s, 100 );
	CHECK( memcmp( after, s->t, sizeof after ) == 0, "rewinding gave a different future" );
	free( saved );
	sim_free( s );

	s = stack( 8 );
	step( s, 300 );
	memset( s->mem, 0, s->bytes );
	step( s, 200 );
	CHECK( fabsf( s->t[7].pos.y - 7.5f ) < 0.08f && fabsf( s->t[7].pos.x ) < 0.1f, "wiping the cache toppled the stack, %f %f",
	       s->t[7].pos.x, s->t[7].pos.y );
	sim_free( s );
}

static void any_layout( void )
{
	/* Array of structs. */
	Sim *a = stack( 10 );
	a->t[3].vel.x = 1;
	step( a, 200 );

	/* Sparse component arrays with an entity list. */
	enum { MAX = 1000 };
	static struct { ub_vec2 p[MAX], v[MAX], h[MAX]; float a[MAX], w[MAX]; } ecs;
	uint32_t list[10];
	for ( int i = 0; i < 10; ++i )
	{
		int e = 37 + 90 * i;
		list[i] = (uint32_t)e;
		ecs.p[e] = v2( 0, 0.5f + 1.02f * (float)i );
		ecs.h[e] = v2( 0.5f, 0.5f );
	}
	ecs.v[list[3]].x = 1;
	ub_scene s = { 0 };
	s.gravity = v2( 0, -10 );
	s.level_shapes = a->level;
	s.level_shape_count = 1;
	s.bodies.count = 10;
	s.bodies.list = list;
	s.bodies.position = UB_ARRAY( ecs.p );
	s.bodies.velocity = UB_ARRAY( ecs.v );
	s.bodies.half_size = UB_ARRAY( ecs.h );
	s.bodies.angle = UB_ARRAY( ecs.a );
	s.bodies.spin = UB_ARRAY( ecs.w );
	memset( a->mem, 0, a->bytes );
	for ( int i = 0; i < 200; ++i ) CHECK( ub_step( a->mem, a->bytes, &s, DT ).status == UB_OK, "ecs" );
	for ( int i = 0; i < 10; ++i )
		CHECK( memcmp( &ecs.p[list[i]], &a->t[i].pos, 8 ) == 0 && ecs.a[list[i]] == a->t[i].angle, "ecs crate %d differs", i );

	/* Every number in its own array, one size shared by all. */
	float x[10] = { 0 }, y[10], vx[10] = { 0 }, vy[10] = { 0 }, an[10] = { 0 }, sp[10] = { 0 };
	ub_vec2 half = v2( 0.5f, 0.5f );
	for ( int i = 0; i < 10; ++i ) y[i] = 0.5f + 1.02f * (float)i;
	vx[3] = 1;
	s.bodies.list = NULL;
	s.bodies.position = UB_XY( x, y );
	s.bodies.velocity = UB_XY( vx, vy );
	s.bodies.half_size = UB_ALL( &half );
	s.bodies.angle = UB_ARRAY( an );
	s.bodies.spin = UB_ARRAY( sp );
	memset( a->mem, 0, a->bytes );
	for ( int i = 0; i < 200; ++i ) CHECK( ub_step( a->mem, a->bytes, &s, DT ).status == UB_OK, "soa" );
	for ( int i = 0; i < 10; ++i ) CHECK( x[i] == a->t[i].pos.x && y[i] == a->t[i].pos.y, "soa crate %d differs", i );
	sim_free( a );
}

static void upright_boxes_only( void )
{
	Sim *s = sim_new();
	s->scene.bodies.angle.at = s->scene.bodies.spin.at = NULL;
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	add( s, 0, 0.5f, 0.5f, 0.5f );
	add( s, 0.9f, 1.6f, 0.5f, 0.5f ); /* overhangs: would tip if it could turn */
	Thing *push = add( s, -3, 0.5f, 0.5f, 0.5f );
	push->vel.x = 6;
	step( s, 30 );
	CHECK( s->t[0].vel.x > 0, "the push did nothing" );
	step( s, 300 );
	CHECK( fabsf( s->t[1].pos.y - 1.5f ) < 0.03f, "y %f", s->t[1].pos.y );
	sim_free( s );
}

static void units( void )
{
	/* 64 units to the metre, so that nothing is rounded: the same to the bit. */
	Sim *a = stack( 6 ), *b = sim_new();
	b->scene.units_per_meter = 64;
	b->scene.gravity = v2( 0, -640 );
	wall( b, ub_box( v2( 0, -64 ), v2( 3200, 64 ) ) );
	for ( int i = 0; i < 6; ++i ) add( b, 0, 64 * a->t[i].pos.y, 32, 32 );
	a->t[5].vel.x = 2;
	b->t[5].vel.x = 128;
	step( a, 200 );
	step( b, 200 );
	for ( int i = 0; i < 6; ++i )
		CHECK( a->t[i].pos.x * 64 == b->t[i].pos.x && a->t[i].pos.y * 64 == b->t[i].pos.y && a->t[i].angle == b->t[i].angle,
		       "crate %d: %f,%f but %f,%f", i, a->t[i].pos.x * 64, a->t[i].pos.y * 64, b->t[i].pos.x, b->t[i].pos.y );
	ub_shape box = ub_box( v2( 0, 0 ), v2( 50, 50 ) );
	ub_mass_info m = ub_mass( &box, 1, 100 );
	CHECK( fabsf( m.mass - 1 ) < 1e-3f && fabsf( m.inertia - 10000 / 6.0f ) < 1, "mass %f inertia %f", m.mass, m.inertia );
	sim_free( a );
	sim_free( b );
}

static void sensors_and_layers( void )
{
	Sim *s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	ub_surface *zone = wall( s, ub_box( v2( 0, 3 ), v2( 1, 0.5f ) ) );
	zone->flags = UB_SENSOR;
	zone->tag = 77;
	ub_surface *water = wall( s, ub_box( v2( 0, 1.5f ), v2( 1, 0.2f ) ) );
	water->layer = 2;
	Thing *t = add( s, 0, 6, 0.2f, 0.2f );
	t->surface.hits = 1;
	int began = 0, ended = 0;
	for ( int i = 0; i < 200; ++i )
	{
		step( s, 1 );
		for ( int k = 0; k < s->r.contact_count; ++k )
		{
			const ub_contact *c = s->r.contacts + k;
			if ( c->tag_b != 77 ) continue;
			CHECK( c->flags & UB_TRIGGER, "not marked as a trigger" );
			began += ( c->flags & UB_BEGAN ) != 0;
			ended += ( c->flags & UB_ENDED ) != 0;
		}
	}
	CHECK( began == 1 && ended == 1, "began %d ended %d", began, ended );
	CHECK( fabsf( t->pos.y - 0.2f ) < 0.02f, "stopped by a layer it should pass, y %f", t->pos.y );
	sim_free( s );
}

static void moving_platform( void )
{
	Sim *s = sim_new();
	Thing *lift = add( s, 0, 0, 2, 0.2f );
	lift->flags = UB_KINEMATIC;
	add( s, 0, 0.7f, 0.5f, 0.5f );
	step( s, 60 );
	for ( int i = 0; i < 180; ++i )
	{
		float a = (float)i / 60;
		lift->vel = ub_velocity_to( lift->pos, v2( 2 - 2 * cosf( a ), 1 - cosf( a ) ), DT );
		step( s, 1 );
		CHECK( fabsf( lift->pos.x - 2 + 2 * cosf( a ) ) < 1e-3f, "lift at %f", lift->pos.x );
		CHECK( fabsf( s->t[1].pos.x - lift->pos.x ) < 0.05f, "rider slid off, %f from the lift", s->t[1].pos.x - lift->pos.x );
	}
	sim_free( s );
	/* Belts carry things. */
	s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) )->belt = 2;
	add( s, 0, 0.5f, 0.5f, 0.5f );
	step( s, 120 );
	CHECK( fabsf( s->t[0].vel.x - 2 ) < 0.05f, "belt speed %f", s->t[0].vel.x );
	sim_free( s );
}

static void seams( void )
{
	/* A floor and wall made of tiles must feel like one piece. */
	for ( int kind = 0; kind < 3; ++kind )
		for ( float speed = 0.5f; speed < 30; speed *= 1.7f )
		{
			Sim *s = sim_new();
			for ( int i = 0; i < 50; ++i ) wall( s, ub_box( v2( 0.5f + (float)i, -0.5f ), v2( 0.5f, 0.5f ) ) )->friction = 0;
			Thing *t = add( s, 0.6f, 0.4f, 0.4f, 0.4f );
			t->surface.friction = 0;
			if ( kind == 1 ) t->half = v2( 0, 0 ), t->radius = 0.4f;
			if ( kind == 2 ) t->half = v2( 0.3f, 0.3f ), t->radius = 0.1f;
			t->flags = UB_NEVER_SLEEP | ( kind == 2 ? 0u : UB_FIXED_ROTATION );
			t->vel.x = speed;
			for ( int i = 0; i < 240 && t->pos.x < 49; ++i )
			{
				step( s, 1 );
				CHECK( fabsf( t->vel.x - speed ) < 0.01f * speed && fabsf( t->pos.y - 0.4f ) < 0.02f,
				       "kind %d at speed %f caught at x %f: vx %f y %f", kind, speed, t->pos.x, t->vel.x, t->pos.y );
				if ( failures > 20 ) return;
			}
			sim_free( s );
		}
	Sim *s = sim_new();
	for ( int i = 0; i < 30; ++i ) wall( s, ub_box( v2( 1, -(float)i ), v2( 0.5f, 0.5f ) ) )->friction = 0;
	Thing *t = add( s, 0.1f, 0, 0.4f, 0.4f );
	t->flags = UB_FIXED_ROTATION;
	float vy = 0;
	for ( int i = 0; i < 60; ++i )
	{
		t->vel.x = 2; /* holding right against the wall */
		step( s, 1 );
		CHECK( t->vel.y < vy, "caught on a wall seam at y %f", t->pos.y );
		vy = t->vel.y;
	}
	sim_free( s );
}

static void smooth_ground( void )
{
	Sim *s = sim_new();
	ub_vec2 p[40];
	for ( int i = 0; i < 40; ++i ) p[i] = v2( 20 - (float)i, 0 );
	s->scene.level_shape_count = ub_chain( s->level, p, 40, 0 );
	for ( int i = 0; i < 39; ++i ) s->level[i].surface.friction = 0;
	Thing *t = add( s, -15, 0.4f, 0.4f, 0.4f );
	t->vel.x = 10;
	step( s, 180 );
	CHECK( fabsf( t->vel.x - 10 ) < 0.05f && fabsf( t->pos.y - 0.4f ) < 0.02f, "vx %f y %f", t->vel.x, t->pos.y );
	/* Solid on one side only. */
	Thing *under = add( s, 0, -3, 0.2f, 0.2f );
	under->vel.y = 12;
	step( s, 25 );
	CHECK( under->pos.y > 0.5f, "blocked from behind, y %f", under->pos.y );
	sim_free( s );
}

static ub_joint joint( ub_joint_kind kind, uint64_t a, uint64_t b, ub_vec2 aa, ub_vec2 ab )
{
	ub_joint j = { 0 };
	j.kind = kind;
	j.a = a;
	j.b = b;
	j.anchor_a = aa;
	j.anchor_b = ab;
	return j;
}

static void joints( void )
{
	Sim *s = sim_new();
	ub_joint j[40];
	/* Pendulum: keeps its length and its energy. */
	Thing *t = add( s, 2, 5, 0.2f, 0.2f );
	j[0] = joint( UB_HINGE, UB_LEVEL, 0, v2( 0, 5 ), v2( -2, 0 ) );
	s->scene.joints = j;
	s->scene.joint_count = 1;
	float low = 5, far = 0;
	for ( int i = 0; i < 300; ++i )
	{
		step( s, 1 );
		float d = hypotf( t->pos.x, t->pos.y - 5 );
		CHECK( fabsf( d - 2 ) < 0.02f, "pendulum length %f", d );
		low = fminf( low, t->pos.y );
		if ( i > 200 ) far = fmaxf( far, t->pos.y );
	}
	CHECK( low < 3.01f && far > 4.6f, "swings from %f back up to %f", low, far );
	sim_free( s );

	/* Chain of links: the force on the top one is the weight below. */
	s = sim_new();
	for ( int i = 0; i < 10; ++i )
	{
		add( s, 0, -0.5f - (float)i, 0.1f, 0.5f );
		j[i] = joint( UB_HINGE, i ? (uint64_t)( i - 1 ) : UB_LEVEL, (uint64_t)i, i ? v2( 0, -0.5f ) : v2( 0, 0 ), v2( 0, 0.5f ) );
	}
	s->scene.joints = j;
	s->scene.joint_count = 10;
	step( s, 60 );
	CHECK( fabsf( j[0].force - 10 * 0.2f * 10 ) < 0.3f, "top link holds %f, weight is 20", j[0].force );
	step( s, 200 );
	CHECK( s->r.awake_count == 0, "a hanging chain never slept" );
	s->scene.joint_count = 5; /* cut it by leaving joints out */
	step( s, 60 );
	CHECK( s->t[9].pos.y < -12 && fabsf( s->t[4].pos.y + 4.5f ) < 0.05f, "cut: %f %f", s->t[9].pos.y, s->t[4].pos.y );
	s->t[0] = s->t[--s->n]; /* delete a body that joints still mention */
	step( s, 1 );
	CHECK( s->r.skipped_joints == 2, "%d joints skipped", s->r.skipped_joints );
	sim_free( s );

	/* Rod, rope, spring. */
	s = sim_new();
	for ( int i = 0; i < 3; ++i )
	{
		add( s, 5 * (float)i, -1, 0.2f, 0.2f );
		j[i] = joint( UB_DISTANCE, UB_LEVEL, (uint64_t)i, v2( 5 * (float)i, 0 ), v2( 0, 0 ) );
		j[i].length = 1;
	}
	j[1].limit = 1;
	j[1].max = 3;
	j[2].spring = 2;
	j[2].damping = 0.5f;
	s->scene.joints = j;
	s->scene.joint_count = 3;
	step( s, 400 );
	CHECK( fabsf( s->t[0].pos.y + 1 ) < 0.02f, "rod %f", s->t[0].pos.y );
	CHECK( fabsf( s->t[1].pos.y + 3 ) < 0.02f, "rope %f", s->t[1].pos.y );
	/* A 2 Hz spring stretches by g / (2 pi 2)^2. */
	CHECK( fabsf( s->t[2].pos.y + 1 + 10 / 157.91f ) < 0.02f, "spring %f", s->t[2].pos.y );
	sim_free( s );

	/* Slider: stays on its axis, within limits, driven by a motor. */
	s = sim_new();
	add( s, 0, 0, 0.5f, 0.5f );
	j[0] = joint( UB_SLIDER, UB_LEVEL, 0, v2( 0, 0 ), v2( 0, 0 ) );
	j[0].axis = v2( 1, 0 );
	j[0].limit = 1;
	j[0].min = -1;
	j[0].max = 2;
	j[0].motor_speed = 3;
	j[0].motor_max = 100;
	s->scene.joints = j;
	s->scene.joint_count = 1;
	step( s, 20 );
	CHECK( fabsf( s->t[0].vel.x - 3 ) < 0.1f, "slider speed %f", s->t[0].vel.x );
	step( s, 100 );
	CHECK( fabsf( s->t[0].pos.x - 2 ) < 0.02f && fabsf( s->t[0].pos.y ) < 0.02f && fabsf( s->t[0].angle ) < 0.02f,
	       "slider at %f %f turned %f", s->t[0].pos.x, s->t[0].pos.y, s->t[0].angle );
	sim_free( s );

	/* Weld: a plank sticking out of a wall. */
	s = sim_new();
	add( s, 1, 0, 1, 0.1f );
	j[0] = joint( UB_WELD, UB_LEVEL, 0, v2( 0, 0 ), v2( -1, 0 ) );
	s->scene.joints = j;
	s->scene.joint_count = 1;
	step( s, 200 );
	CHECK( fabsf( s->t[0].pos.y ) < 0.05f && fabsf( s->t[0].angle ) < 0.05f, "weld sagged %f", s->t[0].pos.y );
	CHECK( fabsf( j[0].force - 4 ) < 0.1f, "weld force %f, weight is 4", j[0].force );
	sim_free( s );

	/* Hinge limits and motor, starting past a full turn. */
	s = sim_new();
	s->scene.gravity = v2( 0, 0 );
	add( s, 0, 0, 1, 0.1f );
	j[0] = joint( UB_HINGE, UB_LEVEL, 0, v2( 0, 0 ), v2( 0, 0 ) );
	j[0].motor_speed = 4;
	j[0].motor_max = 100;
	s->scene.joints = j;
	s->scene.joint_count = 1;
	step( s, 300 );
	CHECK( fabsf( s->t[0].angle - 20 ) < 0.3f, "turned %f radians, wanted 20", s->t[0].angle );
	s->t[0].angle = 0;
	j[0].limit = 1;
	j[0].min = -0.5f;
	j[0].max = 1;
	step( s, 100 );
	CHECK( fabsf( s->t[0].angle - 1 ) < 0.02f, "limit stopped at %f", s->t[0].angle );
	sim_free( s );

	/* A car. Wheels on springs, driven to the right. */
	s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 100, 1 ) ) );
	add( s, 0, 1, 1, 0.25f );
	for ( int i = 0; i < 2; ++i )
	{
		Thing *w = add( s, i ? 0.8f : -0.8f, 0.4f, 0, 0 );
		w->radius = 0.4f;
		w->surface.friction = 1.5f;
		j[i] = joint( UB_WHEEL, 0, (uint64_t)( i + 1 ), v2( i ? 0.8f : -0.8f, -0.6f ), v2( 0, 0 ) );
		j[i].axis = v2( 0, 1 );
		j[i].spring = 5;
		j[i].damping = 0.7f;
		j[i].motor_speed = -10;
		j[i].motor_max = 5;
	}
	s->scene.joints = j;
	s->scene.joint_count = 2;
	step( s, 240 );
	CHECK( fabsf( s->t[0].vel.x - 4 ) < 0.3f && fabsf( s->t[0].angle ) < 0.2f, "car speed %f, tilt %f", s->t[0].vel.x, s->t[0].angle );
	sim_free( s );

	/* Drag: pulls to a point, but no harder than told. */
	s = sim_new();
	add( s, 0, 0, 0.5f, 0.5f );
	add( s, 5, 0, 0.5f, 0.5f );
	j[0] = joint( UB_DRAG, UB_LEVEL, 0, v2( 2, 2 ), v2( 0, 0 ) );
	j[0].max_force = 100;
	j[1] = joint( UB_DRAG, UB_LEVEL, 1, v2( 5, 2 ), v2( 0, 0 ) );
	j[1].max_force = 5; /* the box weighs 10 */
	s->scene.joints = j;
	s->scene.joint_count = 2;
	step( s, 200 );
	CHECK( hypotf( s->t[0].pos.x - 2, s->t[0].pos.y - 2 ) < 0.1f, "dragged to %f %f", s->t[0].pos.x, s->t[0].pos.y );
	CHECK( s->t[1].pos.y < -5, "a weak hand lifted it, y %f", s->t[1].pos.y );
	sim_free( s );

	/* Joined bodies ignore each other unless told otherwise. */
	for ( int collide = 0; collide < 2; ++collide )
	{
		s = sim_new();
		s->scene.gravity = v2( 0, 0 );
		add( s, 0, 0, 0.5f, 0.5f );
		add( s, 0.8f, 0, 0.5f, 0.5f );
		j[0] = joint( UB_NO_COLLIDE, 0, 1, v2( 0, 0 ), v2( 0, 0 ) );
		j[0].collide = collide;
		s->scene.joints = j;
		s->scene.joint_count = 1;
		step( s, 100 );
		float gap = s->t[1].pos.x - s->t[0].pos.x;
		CHECK( collide ? gap > 0.95f : gap < 0.81f, "collide %d, apart %f", collide, gap );
		sim_free( s );
	}
}

static void momentum_and_bounce( void )
{
	Sim *s = sim_new();
	s->scene.gravity = v2( 0, 0 );
	float px = 0, py = 0;
	for ( int i = 0; i < 60; ++i )
	{
		Thing *t = add( s, rnd( -4, 4 ), rnd( -4, 4 ), rnd( 0.1f, 0.4f ), rnd( 0.1f, 0.4f ) );
		t->vel = v2( rnd( -3, 3 ), rnd( -3, 3 ) );
		float m = 4 * t->half.x * t->half.y;
		px += m * t->vel.x;
		py += m * t->vel.y;
	}
	step( s, 300 );
	float qx = 0, qy = 0;
	for ( int i = 0; i < 60; ++i )
	{
		float m = 4 * s->t[i].half.x * s->t[i].half.y;
		qx += m * s->t[i].vel.x;
		qy += m * s->t[i].vel.y;
	}
	CHECK( fabsf( px - qx ) < 1e-2f && fabsf( py - qy ) < 1e-2f, "momentum %f %f became %f %f", px, py, qx, qy );
	sim_free( s );

	s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	Thing *t = add( s, 0, 4, 0, 0 );
	t->radius = 0.25f;
	t->surface.bounce = 0.8f;
	float top = 0, speed = 0;
	for ( int i = 0; i < 100; ++i )
	{
		step( s, 1 );
		if ( contact_with( s, 0, UB_BEGAN ) && speed == 0 ) speed = 1;
		const ub_contact *c = contact_with( s, 0, UB_TOUCHING );
		if ( c && c->hit_speed > speed ) speed = c->hit_speed;
		if ( t->vel.y > 0 ) top = fmaxf( top, t->pos.y );
	}
	CHECK( top > 2.3f && top < 2.8f, "bounced to %f, about 2.65 is right", top );
	CHECK( fabsf( speed - 8.66f ) < 0.4f, "hit speed %f, 8.66 is right", speed );
	sim_free( s );
}

static void compound_bodies( void )
{
	Sim *s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	Thing *t = add( s, 0, 3, 0, 0 );
	ub_part parts[3] = { { 0, ub_box( v2( 0, 0 ), v2( 1, 0.1f ) ) }, { 0, ub_box( v2( 0.9f, 0.6f ), v2( 0.1f, 0.5f ) ) },
	                     { 99, ub_circle( v2( 0, 0 ), 1 ) } }; /* the last one's body is gone */
	parts[1].shape.surface.tag = 5;
	s->scene.parts = parts;
	s->scene.part_count = 3;
	step( s, 300 );
	CHECK( fabsf( t->pos.y - 0.1f ) < 0.03f && fabsf( t->angle ) < 0.03f, "L shape rests at %f turned %f", t->pos.y, t->angle );
	CHECK( s->r.awake_count == 0, "never slept" );
	Thing *b = add( s, 0, 0.5f, 0, 0 );
	b->radius = 0.2f;
	b->vel.x = 4;
	b->id = 7;
	float hit = 0;
	for ( int i = 0; i < 40; ++i )
	{
		step( s, 1 );
		const ub_contact *c = contact_with( s, 7, UB_BEGAN );
		if ( !c || c->tag_a != 5 ) continue;
		hit = 1;
		CHECK( c->shape_a == 3, "part number %d", c->shape_a );
	}
	CHECK( hit == 1, "never touched the upright" );
	sim_free( s );
}

static void queries_match_brute_force( void )
{
	enum { N = 300 };
	static ub_shape shapes[N];
	for ( int i = 0; i < N; ++i )
	{
		ub_vec2 c = v2( rnd( -20, 20 ), rnd( -20, 20 ) );
		int kind = i % 4;
		if ( kind == 0 ) shapes[i] = ub_box_turned( c, v2( rnd( 0.1f, 1 ), rnd( 0.1f, 1 ) ), rnd( 0, 6 ) );
		if ( kind == 1 ) shapes[i] = ub_circle( c, rnd( 0.1f, 1 ) );
		if ( kind == 2 ) shapes[i] = ub_capsule( c, v2( c.x + rnd( -1, 1 ), c.y + rnd( -1, 1 ) ), rnd( 0.1f, 0.5f ) );
		if ( kind == 3 )
		{
			ub_vec2 p[6];
			for ( int k = 0; k < 6; ++k ) p[k] = v2( c.x + rnd( -1, 1 ), c.y + rnd( -1, 1 ) );
			shapes[i] = ub_polygon( p, 6 );
		}
	}
	size_t bytes = ub_space_bytes( N );
	char *memory = malloc( bytes + 1 );
	ub_space space;
	CHECK( ub_space_build( &space, memory + 1, bytes, shapes, N, 1 ), "did not fit in what ub_space_bytes said" );
	CHECK( !ub_space_build( &space, memory, bytes / 2, shapes, N, 1 ), "claims to fit in half" );
	ub_space_build( &space, memory, bytes, shapes, N, 1 );
	ub_pose zero = { { 0, 0 }, 0 };
	for ( int q = 0; q < 300; ++q )
	{
		ub_shape me = q & 1 ? ub_circle( v2( 0, 0 ), 2 ) : ub_box( v2( 0, 0 ), v2( 1, 2 ) );
		ub_pose pose = { { rnd( -20, 20 ), rnd( -20, 20 ) }, rnd( 0, 6 ) };
		int count = 0, best = -1;
		float near = 1e9f;
		ub_shape point = ub_circle( v2( 0, 0 ), 1e-6f );
		for ( int i = 0; i < N; ++i )
		{
			count += ub_distance( shapes + i, zero, &me, pose, NULL, NULL ) <= 0;
			float d = ub_distance( shapes + i, zero, &point, pose, NULL, NULL );
			if ( d < near ) near = d, best = i;
		}
		ub_hit hits[N], hit;
		int got = ub_overlap( &space, &me, pose, NULL, hits, N );
		CHECK( got == count, "overlap found %d, brute force %d", got, count );
		bool found = ub_nearest( &space, pose.at, 50, NULL, &hit );
		CHECK( found && ( hit.shape == best || fabsf( hit.distance - near ) < 1e-4f ), "nearest %d at %f, wanted %d at %f", hit.shape, hit.distance, best, near );
		/* A ray, against the same ray over a space of one shape at a time. */
		ub_vec2 to = v2( rnd( -20, 20 ), rnd( -20, 20 ) );
		float first = 2, first_cast = 2;
		for ( int i = 0; i < N; ++i )
		{
			char small[2048];
			ub_space one;
			ub_hit h;
			CHECK( ub_space_build( &one, small, sizeof small, shapes + i, 1, 1 ), "small" );
			if ( ub_ray( &one, pose.at, to, NULL, &h ) ) first = fminf( first, h.fraction );
			if ( ub_cast( &one, &me, pose, v2( to.x - pose.at.x, to.y - pose.at.y ), NULL, &h ) ) first_cast = fminf( first_cast, h.fraction );
		}
		found = ub_ray( &space, pose.at, to, NULL, &hit );
		CHECK( found == ( first <= 1 ) && ( !found || fabsf( hit.fraction - first ) < 1e-5f ), "ray %f, wanted %f", hit.fraction, first );
		found = ub_cast( &space, &me, pose, v2( to.x - pose.at.x, to.y - pose.at.y ), NULL, &hit );
		CHECK( found == ( first_cast <= 1 ) && ( !found || fabsf( hit.fraction - first_cast ) < 1e-3f ), "cast %f, wanted %f", hit.fraction, first_cast );
	}
	free( memory );
}

static void body_queries_and_chained_spaces( void )
{
	Sim *s = stack( 3 );
	step( s, 100 );
	char level_mem[4096], body_mem[1 << 16];
	ub_space level, bodies;
	CHECK( ub_space_build( &level, level_mem, sizeof level_mem, s->level, 1, 1 ), "level" );
	CHECK( ub_space_bytes_bodies( &s->scene ) <= sizeof body_mem, "%zu", ub_space_bytes_bodies( &s->scene ) );
	CHECK( ub_space_build_bodies( &bodies, body_mem, ub_space_bytes_bodies( &s->scene ), &s->scene ), "bodies" );
	level.next = &bodies;
	ub_hit hit;
	CHECK( ub_ray( &level, v2( 0, 10 ), v2( 0, -5 ), NULL, &hit ) && hit.body == 2 && hit.normal.y > 0.99f, "hit %d", (int)hit.body );
	uint64_t skip[3] = { 0, 1, 2 };
	ub_filter f = { 0 };
	f.ignore = skip;
	f.ignore_count = 3;
	CHECK( ub_ray( &level, v2( 0, 10 ), v2( 0, -5 ), &f, &hit ) && hit.body == UB_LEVEL && fabsf( hit.distance - 10 ) < 1e-3f, "missed the floor" );
	sim_free( s );
}

static void sliding_characters( void )
{
	ub_shape level[4] = { ub_box( v2( 0, -1 ), v2( 20, 1 ) ), ub_box( v2( 5, 2 ), v2( 0.5f, 2 ) ), ub_box( v2( -4, 2.9f ), v2( 2, 0.1f ) ),
	                      ub_box_turned( v2( -12, 0 ), v2( 3, 0.5f ), 0.5f ) };
	level[2].surface.one_way = v2( 0, 1 );
	char memory[8192];
	ub_space space;
	CHECK( ub_space_build( &space, memory, sizeof memory, level, 4, 1 ), "level" );
	ub_shape me = ub_box( v2( 0, 0 ), v2( 0.3f, 0.8f ) );
	ub_vec2 p = v2( 0, 3 ), v = v2( 4, 0 );
	bool ground = false;
	for ( int i = 0; i < 200; ++i )
	{
		v.x = 4;
		v.y -= 20 * DT;
		ub_slide_result r = ub_slide( &space, &me, ( ub_pose ){ p, 0 }, v, DT, NULL );
		p = r.position;
		v = r.velocity;
		ground = false;
		for ( int k = 0; k < r.hit_count; ++k ) ground |= r.hits[k].normal.y > 0.7f;
	}
	CHECK( fabsf( p.x - 4.2f ) < 0.02f && fabsf( p.y - 0.8f ) < 0.02f && ground, "in the corner at %f %f, on ground %d", p.x, p.y, ground );
	/* Up through the rope, stand on it, then drop. */
	p = v2( -4, 0.81f );
	v = v2( 0, 12 );
	float top = 0;
	for ( int i = 0; i < 120; ++i )
	{
		v.y -= 20 * DT;
		ub_slide_result r = ub_slide( &space, &me, ( ub_pose ){ p, 0 }, v, DT, NULL );
		p = r.position;
		v = r.velocity;
		top = fmaxf( top, p.y );
	}
	CHECK( top > 4 && fabsf( p.y - 3.8f ) < 0.02f, "top %f, standing at %f", top, p.y );
	ub_filter drop = { 0 };
	drop.drop = 1;
	for ( int i = 0; i < 120; ++i )
	{
		v.y -= 20 * DT;
		ub_slide_result r = ub_slide( &space, &me, ( ub_pose ){ p, 0 }, v, DT, i < 5 ? &drop : NULL );
		p = r.position;
		v = r.velocity;
	}
	CHECK( fabsf( p.y - 0.8f ) < 0.02f, "dropped to %f", p.y );
	/* Never ends up inside anything, whatever it is asked to do. */
	for ( int i = 0; i < 3000; ++i )
	{
		v = v2( rnd( -40, 40 ), rnd( -40, 40 ) );
		if ( p.x < -18 || p.x > 18 || p.y > 15 ) p = v2( 0, 3 );
		p = ub_slide( &space, &me, ( ub_pose ){ p, 0 }, v, DT, NULL ).position;
		for ( int k = 0; k < 4; ++k )
		{
			if ( k == 2 ) continue;
			ub_touch t = ub_collide( level + k, ( ub_pose ){ { 0, 0 }, 0 }, &me, ( ub_pose ){ p, 0 } );
			for ( int n = 0; n < t.count; ++n ) CHECK( t.gaps[n] > -0.03f, "slid %f into wall %d", t.gaps[n], k );
		}
	}
}

static void collide_is_symmetric( void )
{
	ub_shape kinds[5] = { ub_circle( v2( 0.1f, 0 ), 0.5f ), ub_capsule( v2( -0.5f, 0 ), v2( 0.5f, 0.1f ), 0.2f ), ub_box( v2( 0, 0.1f ), v2( 0.6f, 0.4f ) ),
	                      ub_line( v2( -1, 0 ), v2( 1, 0 ) ) };
	ub_vec2 tri[3] = { { 0, 0 }, { 1, 0 }, { 0.3f, 0.9f } };
	kinds[4] = ub_polygon( tri, 3 );
	kinds[4].radius = 0.1f;
	for ( int n = 0; n < 4000; ++n )
	{
		int i = n % 5, k = ( n / 5 ) % 5;
		if ( i == 3 && k == 3 ) continue;
		ub_pose a = { { rnd( -1, 1 ), rnd( -1, 1 ) }, rnd( 0, 6 ) }, b = { { rnd( -1, 1 ), rnd( -1, 1 ) }, rnd( 0, 6 ) };
		ub_touch x = ub_collide( kinds + i, a, kinds + k, b ), y = ub_collide( kinds + k, b, kinds + i, a );
		/* Two flat sides at the same depth may pick either one, so only compare
		   where the shapes are clearly on one side of each other. */
		float gx = 1, gy = 1;
		for ( int p = 0; p < x.count; ++p ) gx = fminf( gx, x.gaps[p] );
		for ( int p = 0; p < y.count; ++p ) gy = fminf( gy, y.gaps[p] );
		CHECK( ( x.count > 0 ) == ( y.count > 0 ), "%d vs %d touch one way only", i, k );
		if ( x.count && y.count ) CHECK( fabsf( gx - gy ) < 0.02f, "%d vs %d: depth %f or %f", i, k, gx, gy );
		float d = ub_distance( kinds + i, a, kinds + k, b, NULL, NULL );
		if ( d > 0.05f ) CHECK( x.count == 0, "%d vs %d touch at distance %f", i, k, d );
		if ( d == 0 && i != 3 && k != 3 ) CHECK( x.count > 0, "%d vs %d overlap but do not touch", i, k );
	}
}

static void bad_input_is_explained( void )
{
	Sim *s = stack( 3 );
	s->scene.bodies.count = 3;
	Thing before[3];
#define EXPECT_BAD( what )                                                                                             \
	do                                                                                                                 \
	{                                                                                                                  \
		memcpy( before, s->t, sizeof before );                                                                         \
		ub_result r = ub_step( s->mem, s->bytes, &s->scene, DT );                                                      \
		CHECK( r.status == UB_BAD_INPUT && r.problem, what " was accepted" );                                          \
		CHECK( memcmp( before, s->t, sizeof before ) == 0, what " changed something" );                                \
	} while ( 0 )
	s->scene.bodies.position.stride = 0;
	EXPECT_BAD( "a shared position" );
	s->scene.bodies.position = UB_FIELD( s->t, pos );
	CHECK( ub_step( s->mem, s->bytes, &s->scene, 0 ).status == UB_BAD_INPUT, "dt 0" );
	s->t[0].flags = UB_OFF;
	s->t[0].pos.y = 100;
	step( s, 5 );
	CHECK( s->t[0].pos.y == 100, "a body that is off moved" );
	s->n = 0;
	step( s, 3 ); /* nothing at all */
	sim_free( s );
}

static void only_the_right_types( void )
{
	/* x and y can be anywhere in a struct, and in either order. */
	typedef struct { double score; float y; int hp; float vx, x; char name[7]; struct { float side, up; } speed; } Enemy;
	Sim *s = stack( 3 );
	Enemy enemies[3];
	memset( enemies, 0x5a, sizeof enemies );
	for ( int i = 0; i < 3; ++i )
	{
		enemies[i].x = s->t[i].pos.x;
		enemies[i].y = s->t[i].pos.y;
		enemies[i].speed.side = enemies[i].speed.up = 0;
	}
	Enemy before = enemies[2];
	Sim *other = stack( 3 ); /* for everything but position and velocity */
	ub_scene scene = other->scene;
	scene.bodies.count = 3;
	scene.bodies.position = UB_FIELD_XY( enemies, x, y );
	scene.bodies.velocity = UB_FIELD_XY( enemies, speed.side, speed.up );
	static double memory[16 * 1024];
	step( s, 100 );
	for ( int i = 0; i < 100; ++i )
	{
		ub_result r = ub_step( memory, sizeof memory, &scene, DT );
		CHECK( r.status == UB_OK, "%s", r.problem );
	}
	for ( int i = 0; i < 3; ++i )
		CHECK( enemies[i].x == s->t[i].pos.x && enemies[i].y == s->t[i].pos.y && enemies[i].speed.up == s->t[i].vel.y, "enemy %d differs", i );
	before.x = enemies[2].x;
	before.y = enemies[2].y;
	before.speed = enemies[2].speed;
	CHECK( memcmp( &before, enemies + 2, sizeof before ) == 0, "something else in the struct was written" );
	sim_free( other );

	/* Everything a macro can tell is wrong is refused, by name. */
	static float f[20];
	static double d[20];
	static int32_t whole[20];
	static uint32_t u[20];
	static uint64_t u64s[20];
	static uint8_t bytes[80];
	static struct { double x, y; } doubles[4];
	static struct { double x, y, z; } doubles3[4];
	static struct { float x, y, z; } floats3[4];
	static struct { float x, y, z, w; } floats4[4];
	static struct { float x, y; } floats2[4];
	static float pairs[4][2];
	static ub_shape shapes[4];
	static ub_surface surfaces[4];
	bool kinds = UB_ARRAY( f ).kind != 0;         /* false on compilers that cannot tell */
	bool aligned = UB_ARRAY( floats2 ).kind == 4 && UB_ARRAY( doubles ).kind == 8;
	Thing saved[3];
	memcpy( saved, s->t, sizeof saved );
	scene = s->scene;
#define REFUSED( when, member, ... )                                                                                   \
	do                                                                                                                 \
	{                                                                                                                  \
		ub_scene t = scene;                                                                                            \
		t.bodies.member = __VA_ARGS__;                                                                                 \
		if ( !( when ) ) break;                                                                                        \
		ub_result r = ub_step( s->mem, s->bytes, &t, DT );                                                             \
		CHECK( r.status == UB_BAD_INPUT && r.problem && strncmp( r.problem, #member, strlen( #member ) ) == 0,         \
		       "%s = %s: %s", #member, #__VA_ARGS__, r.problem ? r.problem : "accepted" );                             \
	} while ( 0 )
#define ACCEPTED( member, ... )                                                                                        \
	do                                                                                                                 \
	{                                                                                                                  \
		ub_scene t = scene;                                                                                            \
		t.bodies.member = __VA_ARGS__;                                                                                 \
		static double m[16 * 1024];                                                                                    \
		memset( m, 0, sizeof m );                                                                                      \
		ub_result r = ub_find_contacts( m, sizeof m, &t, DT );                                                         \
		CHECK( r.status == UB_OK, "%s = %s: %s", #member, #__VA_ARGS__, r.problem );                                   \
	} while ( 0 )
	REFUSED( true, position, UB_ARRAY( f ) );     /* the y is missing */
	REFUSED( kinds, position, UB_ARRAY( whole ) );
	REFUSED( kinds, velocity, UB_FIELD( doubles, x ) );
	REFUSED( aligned, position, UB_ARRAY( doubles ) );
	REFUSED( aligned, velocity, UB_ARRAY( doubles3 ) );
	REFUSED( aligned, half_size, UB_ALL( doubles ) );
	REFUSED( kinds, force, UB_FIELD( s->t, id ) );
	REFUSED( kinds, angle, UB_ARRAY( d ) );
	REFUSED( kinds, spin, UB_ARRAY( u ) );
	REFUSED( kinds, radius, UB_ALL( whole ) );
	REFUSED( kinds, step_up, UB_ALL( d ) );
	REFUSED( true, mass, UB_ARRAY( bytes ) );
	REFUSED( kinds, id, UB_ARRAY( f ) );
	REFUSED( kinds, id, UB_ARRAY( u64s ) );
	REFUSED( true, generation, UB_ARRAY( bytes ) );
	REFUSED( true, flags, UB_ARRAY( bytes ) );
	REFUSED( true, surface, UB_ARRAY( f ) );
	REFUSED( true, shape, UB_ARRAY( surfaces ) );
	CHECK( memcmp( saved, s->t, sizeof saved ) == 0, "a refused step moved something" );

	ACCEPTED( position, UB_ARRAY( floats2 ) );
	ACCEPTED( position, UB_ARRAY( floats3 ) );
	ACCEPTED( position, UB_ARRAY( floats4 ) );
	ACCEPTED( position, UB_ARRAY( pairs ) );
	ACCEPTED( position, UB_FIELD( floats4, x ) );  /* y follows it */
	ACCEPTED( position, UB_FIELD_XY( floats3, x, z ) );
	ACCEPTED( position, UB_XY( f, f + 10 ) );
	ACCEPTED( position, UB_STREAM( f, 8, 0 ) );
	ACCEPTED( half_size, UB_ALL( f ) );
	ACCEPTED( radius, UB_ALL( f ) );
	ACCEPTED( angle, UB_FIELD( floats3, z ) );
	ACCEPTED( flags, UB_ARRAY( whole ) );
	ACCEPTED( shape, UB_ARRAY( shapes ) );
	ACCEPTED( surface, UB_ARRAY( surfaces ) );
	ACCEPTED( surface, UB_FIELD( shapes, surface ) );
	/* A query says no as well. */
	ub_space space;
	scene.bodies.position = UB_ARRAY( f );
	CHECK( !ub_space_build_bodies( &space, memory, sizeof memory, &scene ), "a query took it" );
	sim_free( s );
}

static void bad_bodies_are_left_out( void )
{
	for ( int kind = 0; kind < 4; ++kind )
	{
		/* Two stacks side by side. Something in the first one goes wrong. */
		Sim *s = stack( 3 );
		for ( int i = 0; i < 3; ++i ) add( s, 5, 3 + 1.02f * (float)i, 0.5f, 0.5f );
		if ( kind == 1 ) step( s, 200 ); /* asleep */
		Thing *t = &s->t[1];
		if ( kind < 2 ) t->pos.x = NAN;
		if ( kind == 2 ) t->id = 0;
		if ( kind == 3 ) t->radius = -1;
		Thing before = *t;
		s->scene.bodies.count = s->n;
		for ( int i = 0; i < 200; ++i )
		{
			ub_result r = ub_step( s->mem, s->bytes, &s->scene, DT );
			CHECK( r.status == UB_OK && r.skipped_bodies == 1 && r.problem, "kind %d: status %d, %d skipped", kind, r.status, r.skipped_bodies );
			CHECK( r.bad_body == ( kind == 2 ? 0u : 1u ), "kind %d: blamed %u", kind, UB_ID_INDEX( r.bad_body ) );
			for ( int k = 0; k < r.contact_count; ++k ) CHECK( r.contacts[k].a != UB_LEVEL, "a contact with nobody" );
		}
		CHECK( memcmp( &before, t, sizeof before ) == 0, "kind %d: the bad body was written to", kind );
		CHECK( fabsf( s->t[2].pos.y - 1.5f ) < 0.03f, "kind %d: the crate above should have dropped by one, y %f", kind, s->t[2].pos.y );
		CHECK( fabsf( s->t[5].pos.y - 2.5f ) < 0.03f, "kind %d: the other stack did not carry on, y %f", kind, s->t[5].pos.y );
		/* Mend it and it is back. */
		t->pos = v2( 0, 5 );
		t->id = 1;
		t->radius = 0;
		step( s, 200 );
		CHECK( s->r.skipped_bodies == 0 && !s->r.problem && fabsf( t->pos.y - 2.5f ) < 0.03f, "kind %d: y %f once mended", kind, t->pos.y );
		sim_free( s );
	}
	/* A joint to a body that is left out is skipped too, and does not pin the other. */
	Sim *s = sim_new();
	add( s, 0, 0, 0.5f, 0.5f );
	add( s, 2, 0, 0.5f, 0.5f );
	ub_joint j = joint( UB_WELD, 0, 1, v2( 1, 0 ), v2( -1, 0 ) );
	s->scene.joints = &j;
	s->scene.joint_count = 1;
	step( s, 5 );
	s->t[0].vel.y = INFINITY;
	step( s, 30 );
	CHECK( s->r.skipped_joints == 1 && s->t[1].pos.y < -1, "y %f", s->t[1].pos.y );
	/* A bad velocity written between the two halves. */
	s->t[0].vel = v2( 0, 0 );
	ub_find_contacts( s->mem, s->bytes, &s->scene, DT );
	s->t[0].vel.x = NAN;
	ub_result r = ub_solve( s->mem, &s->scene );
	CHECK( r.status == UB_OK && r.skipped_bodies == 1 && isfinite( s->t[0].vel.x ), "bad velocity in the middle" );
	/* Queries leave it out as well. */
	s->t[0].pos.x = NAN;
	ub_space space;
	static double memory[4096];
	CHECK( ub_space_build_bodies( &space, memory, sizeof memory, &s->scene ) && space.item_count == 1, "space of %d", space.item_count );
	sim_free( s );
}

/* Hold right for a while and say how far it got. */
static float walk_right( Sim *s, Thing *t, float speed, int ticks )
{
	for ( int i = 0; i < ticks; ++i )
	{
		t->vel.x = speed;
		step( s, 1 );
	}
	return t->pos.x;
}

static void stepping_up( void )
{
	for ( int kind = 0; kind < 3; ++kind )         /* upright box, rounded box, circle */
		for ( float speed = 1; speed < 14; speed *= 2 )
			for ( float height = 1 / 32.0f; height < 0.5f; height *= 1.9f )
				for ( int allowed = 0; allowed < 2; ++allowed )
				{
					float steps[2] = { allowed ? height : height - 0.02f, 0 };
					Sim *s = sim_new();
					s->scene.bodies.step_up = UB_ARRAY( steps );
					wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
					wall( s, ub_box( v2( 22, height - 1 ), v2( 20, 1 ) ) ); /* from x 2 */
					Thing *t = add( s, 0, 0.5f, 0.4f, 0.5f );
					t->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP;
					t->surface.friction = 0;
					if ( kind == 1 ) t->half = v2( 0.35f, 0.45f ), t->radius = 0.05f;
					if ( kind == 2 ) t->half = v2( 0, 0 ), t->radius = 0.5f;
					step( s, 5 );
					int ticks = (int)( 5 / speed * 60 );
					float x = walk_right( s, t, speed, ticks );
					if ( allowed )
					{
						CHECK( x > 0.9f * speed * (float)ticks / 60, "kind %d speed %g height %g: held up at %f", kind, speed, height, x );
						CHECK( fabsf( t->pos.y - 0.5f - height ) < 0.02f, "kind %d speed %g height %g: y %f", kind, speed, height, t->pos.y );
						CHECK( fabsf( t->vel.y ) < 0.2f, "kind %d speed %g height %g: thrown up at %f", kind, speed, height, t->vel.y );
					}
					/* Round ones can roll over small things without help. */
					else if ( kind == 0 ) CHECK( x < 1.65f && t->pos.y < 0.55f, "speed %g height %g: climbed too high a step, %f %f", speed, height, x, t->pos.y );
					sim_free( s );
				}

	float step_up = 0.3f;
	/* A wall made of small cells is a wall, even though each cell is low. */
	Sim *s = sim_new();
	s->scene.bodies.step_up = UB_ALL( &step_up );
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	for ( int i = 0; i < 8; ++i ) wall( s, ub_box( v2( 2.125f, 0.125f + 0.25f * (float)i ), v2( 0.125f, 0.125f ) ) );
	Thing *t = add( s, 0, 0.5f, 0.4f, 0.5f );
	t->flags = UB_FIXED_ROTATION;
	float x = walk_right( s, t, 6, 60 );
	CHECK( x < 1.65f && fabsf( t->pos.y - 0.5f ) < 0.02f, "climbed a wall of cells: %f %f", x, t->pos.y );
	/* No room above the ledge. */
	s->scene.level_shape_count = 1;
	wall( s, ub_box( v2( 3, 0.1f ), v2( 1, 0.1f ) ) );
	wall( s, ub_box( v2( 3, 1.6f ), v2( 1, 0.5f ) ) );
	t->pos = v2( 0, 0.5f );
	x = walk_right( s, t, 6, 60 );
	CHECK( x < 1.65f && fabsf( t->pos.y - 0.5f ) < 0.02f, "squeezed under a ceiling: %f %f", x, t->pos.y );
	/* Falling past a ledge does not grab it. */
	s->scene.level_shape_count = 1;
	wall( s, ub_box( v2( 3, 2.5f ), v2( 1, 2.5f ) ) );
	t->pos = v2( 1.55f, 5.3f );
	t->surface.friction = 0;
	t->vel = v2( 0, 0 );
	x = walk_right( s, t, 2, 90 );
	CHECK( t->pos.y < 0.55f, "grabbed a ledge in the air, y %f", t->pos.y );
	sim_free( s );

	/* A slope is still a slope: no faster and no hopping. */
	float at[2];
	for ( int on = 0; on < 2; ++on )
	{
		s = sim_new();
		if ( on ) s->scene.bodies.step_up = UB_ALL( &step_up );
		ub_vec2 ramp[3] = { { 1, 0 }, { 7, 0 }, { 7, 3 } };
		wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
		wall( s, ub_polygon( ramp, 3 ) );
		t = add( s, 0, 0.5f, 0, 0 );
		t->radius = 0.5f;
		t->flags = UB_FIXED_ROTATION;
		walk_right( s, t, 3, 60 );
		at[on] = t->pos.y;
		sim_free( s );
	}
	CHECK( at[0] > 1 && fabsf( at[0] - at[1] ) < 0.05f, "on a slope: %f without and %f with", at[0], at[1] );

	/* Stairs of cells, in pixels with y down, then a still body and a lift. */
	s = sim_new();
	float pixels = 9;
	s->scene.units_per_meter = 32;
	s->scene.gravity = v2( 0, 900 );
	s->scene.bodies.step_up = UB_ALL( &pixels );
	wall( s, ub_box( v2( 0, 32 ), v2( 2000, 32 ) ) );
	for ( int i = 0; i < 8; ++i )
		for ( int k = 0; k <= i; ++k ) wall( s, ub_box( v2( 104 + 8 * (float)i, -4 - 8 * (float)k ), v2( 4, 4 ) ) );
	t = add( s, 0, -16, 10, 16 );
	t->flags = UB_FIXED_ROTATION;
	t->surface.friction = 0;
	Thing *block = add( s, 300, -4, 40, 4 );
	block->flags = UB_STATIC;
	x = walk_right( s, t, 90, 78 ); /* to about 117 + */
	CHECK( x > 105 && t->pos.y < -30, "stuck on the stairs at %f %f", x, t->pos.y );
	x = walk_right( s, t, 90, 130 );
	CHECK( x > 270 && fabsf( t->pos.y + 24 ) < 1, "did not step onto the block: %f %f", x, t->pos.y );
	sim_free( s );
}

static Thing *walker( Sim *s, float *step_up, int kind, float x, float y )
{
	s->scene.bodies.step_up = UB_ALL( step_up );
	Thing *t = add( s, x, y + 0.5f, 0.4f, 0.5f );
	t->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP;
	t->surface.friction = 0;
	if ( kind == 1 ) t->half = v2( 0.35f, 0.45f ), t->radius = 0.05f;
	if ( kind == 2 ) t->half = v2( 0, 0 ), t->radius = 0.5f;
	return t;
}

static void rope( Sim *s, ub_shape shape )
{
	wall( s, shape )->one_way = v2( 0, 1 );
}

static void stepping_up_ropes( void )
{
	float step_up = 0.3f;
	/* From one rope to the next, which is higher, thick or thin or a line. */
	for ( int kind = 0; kind < 3; ++kind )
		for ( float speed = 1; speed < 14; speed *= 2 )
			for ( float rise = 0.002f; rise < 0.31f; rise = rise * 1.7f + 0.004f )
				for ( int shape = 0; shape < 4; ++shape )
				{
					Sim *s = sim_new();
					float thick[3] = { 0.5f, 0.1f, 0.02f };
					if ( shape < 3 )
					{
						rope( s, ub_box( v2( -4, -thick[shape] ), v2( 6, thick[shape] ) ) );
						rope( s, ub_box( v2( 22, rise - thick[shape] ), v2( 20, thick[shape] ) ) );
					}
					else
					{
						rope( s, ub_line( v2( -10, 0 ), v2( 2, 0 ) ) );
						rope( s, ub_line( v2( 2, rise ), v2( 42, rise ) ) );
					}
					Thing *t = walker( s, &step_up, kind, 0, 0 );
					step( s, 5 );
					int ticks = (int)( 5 / speed * 60 );
					float x = walk_right( s, t, speed, ticks );
					CHECK( fabsf( t->pos.y - 0.5f - rise ) < 0.02f && x > 0.9f * speed * (float)ticks / 60 && fabsf( t->vel.y ) < 0.2f,
					       "kind %d speed %g rise %g shape %d: at %f %f, rising at %f", kind, speed, rise, shape, x, t->pos.y, t->vel.y );
					/* And back down again. */
					walk_right( s, t, -speed, (int)( 7 / speed * 60 ) );
					CHECK( fabsf( t->pos.y - 0.5f ) < 0.02f, "kind %d speed %g rise %g shape %d: y %f going back", kind, speed, rise, shape, t->pos.y );
					sim_free( s );
				}

	/* A bridge drawn a tile at a time, in pixels with y down, both ways. */
	Sim *s = sim_new();
	float pixels = 8;
	s->scene.units_per_meter = 32;
	s->scene.gravity = v2( 0, 900 );
	int up_down[8] = { 0, 1, 3, 2, 5, 9, 8, 3 };
	for ( int i = 0; i < 60; ++i ) wall( s, ub_box( v2( 16 * (float)i, 4 - (float)up_down[i % 8] ), v2( 8, 4 ) ) )->one_way = v2( 0, -1 );
	Thing *t = walker( s, &pixels, 0, 20, 0 );
	t->half = v2( 6, 15 );
	t->pos.y = -19;
	step( s, 20 );
	for ( int i = 0; i < 1200; ++i )
	{
		t->vel.x = i < 600 ? 80 : -80;
		step( s, 1 );
		CHECK( t->pos.y < -14 && t->pos.y > -26, "step %d: fell off the bridge at %f %f", i, t->pos.x, t->pos.y );
		if ( failures > 20 ) break;
	}
	sim_free( s );

	/* Too high, no step_up, in the air, or from below: it goes through. */
	for ( int kind = 0; kind < 3; ++kind )
	{
		s = sim_new();
		wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
		float none = 0;
		rope( s, ub_box( v2( 12, kind == 1 ? 0.1f : 0.3f ), v2( 10, 0.1f ) ) ); /* top at 0.2 or 0.4 */
		t = walker( s, kind == 1 ? &none : &step_up, 0, 0, 0 );
		if ( kind == 2 ) s->level[1] = ub_box( v2( 0, 1.5f ), v2( 10, 0.1f ) ), s->level[1].surface.one_way = v2( 0, 1 );
		step( s, 5 );
		if ( kind == 2 )
		{
			t->vel.y = 9;
			for ( int i = 0; i < 20; ++i )
			{
				float was = t->vel.y;
				step( s, 1 );
				CHECK( fabsf( was - t->vel.y - 10 * DT ) < 1e-3f, "something touched it on the way up" );
			}
			step( s, 120 );
			CHECK( fabsf( t->pos.y - 2.1f ) < 0.02f, "did not land on the rope, y %f", t->pos.y );
		}
		else
		{
			float x = walk_right( s, t, 3, 120 );
			CHECK( x > 5.5f && fabsf( t->pos.y - 0.5f ) < 0.02f, "kind %d: %f %f", kind, x, t->pos.y );
		}
		sim_free( s );
	}

	/* Dropping through a rope that hangs a step above the floor stays down, until
	   it has walked out and back in. */
	s = sim_new();
	wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
	rope( s, ub_box( v2( 0, 0.15f ), v2( 2, 0.05f ) ) ); /* top at 0.2 */
	t = walker( s, &step_up, 0, 0, 0.2f );
	step( s, 30 );
	CHECK( fabsf( t->pos.y - 0.7f ) < 0.02f, "not on the rope, y %f", t->pos.y );
	t->flags |= UB_DROP;
	step( s, 1 );
	t->flags &= ~(uint32_t)UB_DROP;
	step( s, 60 );
	CHECK( fabsf( t->pos.y - 0.5f ) < 0.02f, "did not stay down, y %f", t->pos.y );
	walk_right( s, t, 3, 70 );
	CHECK( fabsf( t->pos.y - 0.5f ) < 0.02f, "y %f", t->pos.y );
	walk_right( s, t, -3, 60 );
	CHECK( fabsf( t->pos.y - 0.7f ) < 0.02f, "did not step back onto the rope, y %f", t->pos.y );
	/* Holding drop walks under it. */
	t->pos = v2( -4, 0.5f );
	t->flags |= UB_DROP;
	float x = walk_right( s, t, 3, 80 );
	CHECK( x > -0.5f && fabsf( t->pos.y - 0.5f ) < 0.02f, "stepped up while dropping: %f %f", x, t->pos.y );
	sim_free( s );

	/* A rope that is a body: one that never moves, and one that is carried along. */
	for ( int moving = 0; moving < 2; ++moving )
	{
		s = sim_new();
		wall( s, ub_box( v2( 0, -1 ), v2( 50, 1 ) ) );
		t = walker( s, &step_up, 0, 0, 0 );
		Thing *board = add( s, 5, 0.1f, 3, 0.1f );
		board->flags = moving ? UB_KINEMATIC : UB_STATIC;
		board->surface.one_way = v2( 0, 1 );
		board->vel.x = moving ? -1.0f : 0;
		step( s, 5 );
		walk_right( s, t, 3, 90 );
		CHECK( fabsf( t->pos.y - 0.7f ) < 0.02f, "moving %d: not on the board, y %f", moving, t->pos.y );
		sim_free( s );
	}
}

static void editing_the_level( void )
{
	for ( int prebuilt = 0; prebuilt < 2; ++prebuilt )
	{
		/* A floor of ten tiles, with a stack of two crates over every other seam. */
		Sim *s = sim_new();
		static double memory[8192];
		ub_space space;
#define CHANGED()                                                                                                      \
	do                                                                                                                 \
	{                                                                                                                  \
		if ( !prebuilt ) break;                                                                                        \
		CHECK( ub_space_build( &space, memory, sizeof memory, s->level, s->scene.level_shape_count, 1 ), "space" );    \
		s->scene.level = &space;                                                                                       \
	} while ( 0 )
		for ( int i = 0; i < 10; ++i ) wall( s, ub_box( v2( 2 * (float)i + 1, -1 ), v2( 1, 1 ) ) );
		for ( int i = 0; i < 4; ++i )
			for ( int k = 0; k < 2; ++k ) add( s, 2 + 4 * (float)i, 0.5f + (float)k, 0.5f, 0.5f );
		CHANGED();
		step( s, 200 );
		CHECK( s->r.awake_count == 0, "%d awake", s->r.awake_count );

		wall( s, ub_box( v2( 30, 5 ), v2( 1, 1 ) ) )->tag = 9; /* far away */
		CHANGED();
		step( s, 1 );
		CHECK( s->r.awake_count == 0, "a far tile woke %d", s->r.awake_count );
		wall( s, ub_box( v2( 3.5f, 0.5f ), v2( 0.5f, 0.5f ) ) ); /* close, but not touching */
		CHANGED();
		step( s, 1 );
		CHECK( s->r.awake_count == 0, "a tile beside it woke %d", s->r.awake_count );

		/* The same ground cut up in another way, and in another order. */
		s->scene.level_shape_count = 0;
		wall( s, ub_box( v2( 15, -1 ), v2( 5, 1 ) ) )->tag = 3;
		wall( s, ub_box( v2( 5, -1 ), v2( 5, 1 ) ) )->tag = 4;
		CHANGED();
		step( s, 1 );
		CHECK( s->r.awake_count == 0, "merging tiles woke %d", s->r.awake_count );
		int seen = 0;
		for ( int i = 0; i < s->r.contact_count; ++i )
		{
			const ub_contact *c = s->r.contacts + i;
			if ( c->b != UB_LEVEL ) continue;
			++seen;
			CHECK( ( c->tag_b == 3 && c->shape_b == 0 ) || ( c->tag_b == 4 && c->shape_b == 1 ), "tag %u shape %d is out of date", c->tag_b, c->shape_b );
		}
		CHECK( seen == 8, "%d contacts with the floor", seen ); /* two each, from before */

		/* A hole under half of the second stack. */
		s->scene.level_shape_count = 0;
		wall( s, ub_box( v2( 3, -1 ), v2( 3, 1 ) ) );
		wall( s, ub_box( v2( 14, -1 ), v2( 6, 1 ) ) );
		CHANGED();
		step( s, 1 );
		CHECK( s->r.awake_count == 2, "a hole woke %d", s->r.awake_count );
		step( s, 200 );
		CHECK( s->t[1].pos.y > 1.4f && s->t[5].pos.y > 1.4f, "the wrong ones fell" );

		/* Something new inside a sleeping crate, and a floor that turns to a belt. */
		wall( s, ub_box( v2( 2.6f, 0.5f ), v2( 0.3f, 0.3f ) ) );
		CHANGED();
		step( s, 1 );
		CHECK( s->r.awake_count >= 2 && s->t[5].vel.x == 0 && s->t[5].vel.y == 0, "a tile in a crate woke %d", s->r.awake_count );
		step( s, 200 );
		s->level[1].surface.belt = 1;
		CHANGED();
		step( s, 30 );
		CHECK( s->t[4].vel.x > 0.5f && s->t[6].vel.x > 0.5f, "the belt did not wake them" );
#undef CHANGED
		sim_free( s );
	}

	/* A sensor that appears around a sleeping crate, and goes again. */
	Sim *s = stack( 1 );
	step( s, 200 );
	wall( s, ub_box( v2( 0, 0.5f ), v2( 2, 2 ) ) )->flags = UB_SENSOR;
	s->level[1].surface.tag = 5;
	step( s, 1 );
	CHECK( contact_with( s, 0, UB_TRIGGER ) && contact_with( s, 0, UB_TRIGGER )->flags & UB_BEGAN, "a new sensor was missed" );
	step( s, 200 );
	CHECK( s->r.awake_count == 0, "awake in a sensor" );
	wall( s, ub_box( v2( 30, 0 ), v2( 1, 1 ) ) );
	step( s, 1 );
	CHECK( s->r.awake_count == 0, "awake in a sensor after a far change" );
	s->scene.level_shape_count = 1;
	step( s, 1 );
	CHECK( contact_with( s, 0, UB_TRIGGER ) && contact_with( s, 0, UB_TRIGGER )->flags & UB_ENDED, "a removed sensor did not end" );
	sim_free( s );
}

static void random_scenes_survive( void )
{
	for ( int round = 0; round < 40; ++round )
	{
		Sim *s = sim_new();
		ub_joint j[30];
		wall( s, ub_box( v2( 0, -1 ), v2( 12, 1 ) ) );
		wall( s, ub_box( v2( -12, 10 ), v2( 1, 20 ) ) );
		wall( s, ub_box( v2( 12, 10 ), v2( 1, 20 ) ) );
		wall( s, ub_box( v2( 0, 31 ), v2( 13, 1 ) ) );
		wall( s, ub_box( v2( rnd( -8, 8 ), 4 ), v2( 2, 0.1f ) ) )->one_way = v2( 0, 1 );
		uint32_t next = 0;
		s->scene.joints = j;
		for ( int i = 0; i < 300; ++i )
		{
			if ( s->n < 100 && rnd( 0, 1 ) < 0.6f )
			{
				Thing *t = add( s, rnd( -9, 9 ), rnd( 2, 20 ), rnd( 0.1f, 0.8f ), rnd( 0.1f, 0.8f ) );
				t->id = next++;
				if ( rnd( 0, 1 ) < 0.3f ) t->half = v2( 0, 0 ), t->radius = rnd( 0.1f, 0.7f );
				t->surface.bounce = rnd( 0, 1 ) < 0.2f ? rnd( 0, 1 ) : 0;
				t->surface.density = rnd( 0.1f, 5 );
				t->flags = rnd( 0, 1 ) < 0.1f ? UB_BULLET : rnd( 0, 1 ) < 0.05f ? UB_KINEMATIC : 0;
				t->angle = rnd( -9, 9 );
			}
			if ( s->n > 10 && rnd( 0, 1 ) < 0.2f )
			{
				int k = (int)rnd( 0, (float)s->n - 0.01f );
				s->t[k] = s->t[--s->n];
			}
			Thing *kick = s->t + (int)rnd( 0, (float)s->n - 0.01f );
			/* Not the kinematic ones: those may rightly crush things through walls. */
			if ( s->n > 0 && rnd( 0, 1 ) < 0.2f && kick->flags != UB_KINEMATIC ) kick->vel = v2( rnd( -90, 90 ), rnd( -90, 90 ) );
			if ( round % 2 && s->n > 4 && i % 10 == 0 && s->scene.joint_count < 30 )
			{
				int a = (int)rnd( 0, (float)s->n - 0.01f ), b = (int)rnd( 0, (float)s->n - 0.01f );
				ub_joint *k = j + s->scene.joint_count++;
				*k = joint( (ub_joint_kind)( s->scene.joint_count % 7 ), s->t[a].id, s->t[b].id, v2( rnd( -1, 1 ), 0 ), v2( 0, rnd( -1, 1 ) ) );
				k->length = 2;
				k->axis = v2( 0, 1 );
				k->spring = rnd( 0, 1 ) < 0.5f ? 3.0f : 0;
				k->limit = rnd( 0, 1 ) < 0.5f;
				k->min = -1;
				k->max = 1;
				k->motor_max = rnd( 0, 1 ) < 0.3f ? 10.0f : 0;
			}
			step( s, 1 );
			for ( int k = 0; k < s->n; ++k )
			{
				Thing *t = s->t + k;
				CHECK( isfinite( t->pos.x + t->pos.y + t->angle + t->vel.x + t->vel.y + t->spin ), "round %d body %d blew up", round, k );
				/* A joint with unlimited strength can crush things into walls, so only
				   promise this without joints. */
				if ( round % 2 == 0 && t->flags != UB_KINEMATIC ) CHECK( t->pos.y > -0.5f && fabsf( t->pos.x ) < 11.5f, "round %d step %d: body %d got out to %f %f, going %f %f", round, i, t->id, t->pos.x, t->pos.y, t->vel.x, t->vel.y );
			}
			if ( failures > 20 ) return;
		}
		sim_free( s );
	}
}

/* Pass part of a name to run only the tests that contain it. */
int main( int argc, char **argv )
{
#define RUN( f )                                                                                                       \
	if ( argc < 2 || strstr( #f, argv[1] ) ) test_name = #f, f()
	RUN( stacks_settle_and_sleep );
	RUN( writing_a_position_just_works );
	RUN( leaving_the_array_is_enough );
	RUN( array_order_does_not_matter_to_the_cache );
	RUN( reused_ids_need_a_generation );
	RUN( ropes );
	RUN( nothing_tunnels );
	RUN( split_step );
	RUN( running_out_of_memory );
	RUN( snapshots_and_wiping );
	RUN( any_layout );
	RUN( upright_boxes_only );
	RUN( units );
	RUN( sensors_and_layers );
	RUN( moving_platform );
	RUN( seams );
	RUN( smooth_ground );
	RUN( joints );
	RUN( momentum_and_bounce );
	RUN( compound_bodies );
	RUN( queries_match_brute_force );
	RUN( body_queries_and_chained_spaces );
	RUN( sliding_characters );
	RUN( collide_is_symmetric );
	RUN( bad_input_is_explained );
	RUN( only_the_right_types );
	RUN( bad_bodies_are_left_out );
	RUN( stepping_up );
	RUN( stepping_up_ropes );
	RUN( editing_the_level );
	RUN( random_scenes_survive );
	printf( "%d checks, %d failed\n", checks, failures );
	return failures != 0;
}
