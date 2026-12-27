/* A platformer in pixels with y down, on a small entity component system.

   Components live in sparse sets: a packed array of values and a packed array
   saying which entity each belongs to. Transforms are indexed by entity. The
   level is not made of entities at all. It is a tile map, 32x32 tiles cut into
   8x8 cells, where 1 is wall and 2 is rope.

   Unboxed2D never learns what an entity is, and this file never copies a
   position in or out of it. */
#include "../unboxed2d.h"

#include <stdio.h>
#include <string.h>

/* ----------------------------------------------------------- the game's ECS */

#define MAX_ENTITIES 256
typedef struct { float x, y; } Vec;

static Vec position[MAX_ENTITIES], velocity[MAX_ENTITIES], half_size[MAX_ENTITIES];
static uint32_t generation[MAX_ENTITIES], body_flags[MAX_ENTITIES];
static ub_surface surface[MAX_ENTITIES];

/* The physics component is a sparse set. Its dense half is just what
   ub_bodies.list wants. */
static uint32_t physics_dense[MAX_ENTITIES], physics_slot[MAX_ENTITIES];
static int physics_count;

static uint32_t spawn( uint32_t e, float x, float y, float hx, float hy )
{
	position[e] = ( Vec ){ x, y };
	velocity[e] = ( Vec ){ 0, 0 };
	half_size[e] = ( Vec ){ hx, hy };
	surface[e] = ub_surface_default();
	body_flags[e] = UB_FIXED_ROTATION;
	physics_slot[e] = (uint32_t)physics_count;
	physics_dense[physics_count++] = e;
	return e;
}

static void despawn( uint32_t e )
{
	uint32_t last = physics_dense[--physics_count];
	physics_dense[physics_slot[e]] = last;
	physics_slot[last] = physics_slot[e];
	++generation[e]; /* so a new entity 7 is not mistaken for the old one */
}

/* ----------------------------------------------------------- the game's map */

#define CELL 8
#define COLUMNS 80
#define ROWS 30
static unsigned char cells[ROWS][COLUMNS];

/* Turn the grid into as few boxes as is easy: grow right, then down. */
static int boxes_from_cells( ub_shape *out, int max )
{
	static unsigned char done[ROWS][COLUMNS];
	int count = 0;
	memset( done, 0, sizeof done );
	for ( int y = 0; y < ROWS; ++y )
		for ( int x = 0; x < COLUMNS; ++x )
		{
			int kind = cells[y][x], w = 0, h = 1;
			if ( kind == 0 || done[y][x] ) continue;
			while ( x + w < COLUMNS && cells[y][x + w] == kind && !done[y][x + w] ) ++w;
			for ( ; y + h < ROWS; ++h )
			{
				int same = 0;
				while ( same < w && cells[y + h][x + same] == kind && !done[y + h][x + same] ) ++same;
				if ( same < w ) break;
			}
			for ( int j = 0; j < h; ++j ) memset( &done[y + j][x], 1, (size_t)w );
			if ( count == max ) return count;
			ub_vec2 half = { 0.5f * CELL * (float)w, 0.5f * CELL * (float)h };
			ub_shape *s = &out[count++];
			*s = ub_box( ( ub_vec2 ){ CELL * (float)x + half.x, CELL * (float)y + half.y }, half );
			if ( kind == 2 ) s->surface.one_way = ( ub_vec2 ){ 0, -1 }; /* y is down, so up is -1 */
		}
	return count;
}

/* -------------------------------------------------------------------- game */

static _Alignas( 16 ) char physics_memory[256 * 1024], level_memory[64 * 1024];

static int standing_on_something( const ub_result *r, uint32_t e )
{
	uint64_t me = UB_ID( e, generation[e] );
	for ( int i = 0; i < r->contact_count; ++i )
	{
		const ub_contact *c = &r->contacts[i];
		if ( !( c->flags & UB_TOUCHING ) ) continue;
		if ( c->a == me && c->normal.y > 0.7f ) return 1;  /* pointing down, away from me */
		if ( c->b == me && c->normal.y < -0.7f ) return 1;
	}
	return 0;
}

int main( void )
{
	for ( int x = 0; x < COLUMNS; ++x )
		for ( int y = 26; y < ROWS; ++y ) cells[y][x] = 1;  /* floor */
	for ( int y = 0; y < 26; ++y ) cells[y][0] = cells[y][COLUMNS - 1] = 1;
	for ( int x = 10; x < 30; ++x ) cells[18][x] = 2;       /* a rope, 64 pixels up */

	ub_shape shapes[64];
	int shape_count = boxes_from_cells( shapes, 64 );
	ub_space level;
	ub_space_build( &level, level_memory, sizeof level_memory, shapes, shape_count, 32 );
	printf( "%d cells became %d boxes\n", ROWS * COLUMNS, shape_count );

	uint32_t hero = spawn( 7, 150, 190, 10, 16 );
	surface[hero].friction = 0;
	body_flags[hero] |= UB_NEVER_SLEEP;
	for ( uint32_t i = 0; i < 5; ++i ) spawn( 20 + i, 400, 190 - 33 * (float)i, 16, 16 );

	ub_scene scene = { 0 };
	scene.gravity = ( ub_vec2 ){ 0, 900 };
	scene.units_per_meter = 32;
	scene.level = &level;
	scene.bodies.list = physics_dense;
	scene.bodies.position = UB_ARRAY( position );
	scene.bodies.velocity = UB_ARRAY( velocity );
	scene.bodies.half_size = UB_ARRAY( half_size );
	scene.bodies.generation = UB_ARRAY( generation );
	scene.bodies.flags = UB_ARRAY( body_flags );
	scene.bodies.surface = UB_ARRAY( surface );

	int grounded = 0;
	float highest = 1000;
	for ( int tick = 0; tick < 300; ++tick )
	{
		/* Pretend input: jump up through the rope, press down, walk right. */
		int jump = tick == 30, down = tick == 120, right = tick > 180;
		if ( jump && grounded ) velocity[hero].y = -430;
		body_flags[hero] = UB_FIXED_ROTATION | UB_NEVER_SLEEP | ( down ? UB_DROP : 0u );
		velocity[hero].x = right ? 120.0f : 0;
		if ( tick == 240 ) despawn( 22 ); /* pull a crate out of the stack */

		scene.bodies.count = physics_count;
		ub_result r = ub_step( physics_memory, sizeof physics_memory, &scene, 1.0f / 60 );
		if ( r.status != UB_OK ) return printf( "physics: %d %s\n", r.status, r.problem ? r.problem : "" ), 1;
		grounded = standing_on_something( &r, hero );
		if ( position[hero].y < highest ) highest = position[hero].y;

		if ( tick == 29 ) printf( "standing on the floor, feet at %.1f\n", position[hero].y + 16 );
		if ( tick == 119 ) printf( "jumped up through the rope to %.1f, now standing on it, feet at %.1f\n", highest + 16, position[hero].y + 16 );
		if ( tick == 179 ) printf( "pressed down and fell through, feet at %.1f\n", position[hero].y + 16 );
	}
	printf( "walked right to %.1f, and the top crate dropped to %.1f\n", position[hero].x, position[24].y );
	return 0;
}
