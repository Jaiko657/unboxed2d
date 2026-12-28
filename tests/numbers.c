/* The same game built with float and with UB_DOUBLE. It prints where everything
   ended up, and both must print the same: make test compares them. */

#include "../unboxed2d.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define COUNT 24
#define CHECK( ok ) \
	if ( !( ok ) ) return printf( "line %d: " #ok "\n", __LINE__ ), 1

typedef struct Crate { int hp; ub_real y, x; ub_vec2 unrelated; } Crate;

static Crate crates[COUNT];
static struct { ub_real x, y; } velocity[COUNT];
static ub_real angle[COUNT], spin[COUNT], half_x[COUNT], half_y[COUNT];
static double memory[32 * 1024];

int main( void )
{
	ub_shape ground = ub_box( ( ub_vec2 ){ 0, -1 }, ( ub_vec2 ){ 50, 1 } );
	ub_real drag = (ub_real)0.01;
	for ( int i = 0; i < COUNT; ++i )
	{
		/* Tenths, which no float or double holds exactly. */
		crates[i] = ( Crate ){ .hp = i, .x = (ub_real)( i % 6 * 1.1 ), .y = (ub_real)( 0.7 + i / 6 * 1.3 ) };
		half_x[i] = half_y[i] = (ub_real)( 0.3 + i % 3 * 0.1 );
	}
	velocity[20].x = (ub_real)-7.7;
	spin[21] = (ub_real)3.3;
	uint32_t flags[COUNT] = { [5] = UB_STATIC };

	ub_scene scene = { 0 };
	scene.gravity = ( ub_vec2 ){ 0, -10 };
	scene.level_shapes = &ground;
	scene.level_shape_count = 1;
	scene.bodies.count = COUNT;
	scene.bodies.position = UB_FIELD_XY( crates, x, y );
	scene.bodies.velocity = UB_ARRAY( velocity );
	scene.bodies.angle = UB_ARRAY( angle );
	scene.bodies.spin = UB_ARRAY( spin );
	scene.bodies.half_size = UB_XY( half_x, half_y );
	scene.bodies.drag = UB_ALL( &drag );
	scene.bodies.flags = UB_ARRAY( flags );

	ub_real still = crates[5].x;
	ub_result r = { 0 };
	for ( int i = 0; i < 900; ++i )
	{
		r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
		CHECK( r.status == UB_OK && !r.problem );
		if ( i % 100 == 0 ) printf( "%d %.9g %.9g\n", i, (double)crates[20].x, (double)crates[20].y );
	}
	for ( int i = 0; i < COUNT; ++i )
	{
		CHECK( crates[i].hp == i );
		if ( i != 5 ) printf( "%d: %.9g %.9g %.9g\n", i, (double)crates[i].x, (double)crates[i].y, (double)angle[i] );
	}
	CHECK( crates[5].x == still ); /* what does not move keeps every digit */
	CHECK( r.awake_count == 0 );

	/* Moving a sleeping crate wakes it. Putting numbers there that a float cannot
	   hold does not look like a second move once it has been seen. */
	crates[23].x = (ub_real)20.1;
	crates[23].y = half_y[23];
	r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
	CHECK( r.awake_count > 0 );
	for ( int i = 0; i < 300; ++i ) r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
	CHECK( r.awake_count == 0 );
	crates[23].x += (ub_real)1e-12; /* less than the physics can see */
	still = crates[23].x;
	r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
	CHECK( r.awake_count == 0 && crates[23].x == still );

	/* The other type is refused, and too big for a float counts as a bad value. */
#ifdef UB_DOUBLE
	static float other[COUNT];
	static struct { float x, y, z, w; } others[COUNT];
	crates[0].x = 1e300;
	r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
	CHECK( r.status == UB_OK && r.skipped_bodies == 1 && crates[0].x == 1e300 );
	crates[0].x = 0;
	ub_vec2 half = { 1, 1 };
	scene.bodies.half_size = UB_ALL( &half );
	CHECK( ub_step( memory, sizeof memory, &scene, 1.0f / 60 ).status == UB_BAD_INPUT );
#else
	static double other[COUNT];
	static struct { double x, y; } others[COUNT];
#endif
	scene.bodies.half_size = UB_XY( half_x, half_y );
	if ( UB_ARRAY( other ).kind )
	{
		scene.bodies.angle = UB_ARRAY( other );
		CHECK( ub_step( memory, sizeof memory, &scene, 1.0f / 60 ).status == UB_BAD_INPUT );
		scene.bodies.angle = UB_ARRAY( angle );
	}
	if ( UB_ARRAY( others ).kind == ( sizeof( ub_real ) == 8 ? 4 : 8 ) )
	{
		scene.bodies.velocity = UB_ARRAY( others );
		CHECK( ub_step( memory, sizeof memory, &scene, 1.0f / 60 ).status == UB_BAD_INPUT );
	}
	return 0;
}
