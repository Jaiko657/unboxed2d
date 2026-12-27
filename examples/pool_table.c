/* Pool, seen from above. One plain array of structs in metres, no gravity, no
   ECS, and nothing in the struct is there for the library's sake. */
#include "../unboxed2d.h"

#include <math.h>
#include <stdio.h>

typedef struct Ball
{
	ub_vec2 at;
	int number;
	ub_vec2 speed;
	int potted;
} Ball;

int main( void )
{
	static double memory[8192];
	static float radius = 0.0286f, mass = 0.17f, drag = 0.6f;
	static ub_surface felt;
	felt = ub_surface_default();
	felt.bounce = 0.95f;
	felt.friction = 0.05f;

	/* These balls are small, so tell the library a unit is a tenth of a metre. */
	const float scale = 0.1f;

	Ball balls[16] = { { { -0.6f, 0.004f }, 0, { 7, 0 }, 0 } };
	int count = 1;
	for ( int row = 0; row < 5; ++row )
		for ( int i = 0; i <= row; ++i, ++count )
			balls[count] = ( Ball ){ .at = { 0.6f + 0.0505f * (float)row, 0.0582f * ( (float)i - 0.5f * (float)row ) }, .number = count };

	ub_shape table[10];
	int shapes = 0;
	table[shapes++] = ub_box( ( ub_vec2 ){ 0, 0.735f }, ( ub_vec2 ){ 1.27f, 0.1f } );
	table[shapes++] = ub_box( ( ub_vec2 ){ 0, -0.735f }, ( ub_vec2 ){ 1.27f, 0.1f } );
	table[shapes++] = ub_box( ( ub_vec2 ){ 1.37f, 0 }, ( ub_vec2 ){ 0.1f, 0.635f } );
	table[shapes++] = ub_box( ( ub_vec2 ){ -1.37f, 0 }, ( ub_vec2 ){ 0.1f, 0.635f } );
	for ( int i = 0; i < shapes; ++i ) table[i].surface.bounce = 0.8f;
	for ( int i = 0; i < 6; ++i )
	{
		ub_vec2 at = { 1.27f * (float)( i % 3 - 1 ), i < 3 ? -0.635f : 0.635f };
		table[shapes] = ub_circle( at, 0.05f );
		table[shapes].surface.flags = UB_SENSOR;
		table[shapes++].surface.tag = (uint32_t)i + 1;
	}

	ub_scene scene = { 0 };
	scene.units_per_meter = scale;
	scene.level_shapes = table;
	scene.level_shape_count = shapes;
	scene.bodies.position = UB_FIELD( balls, at );
	scene.bodies.velocity = UB_FIELD( balls, speed );
	scene.bodies.id = UB_FIELD( balls, number ); /* so the array can be reordered */
	scene.bodies.radius = UB_ALL( &radius );
	scene.bodies.surface = UB_ALL( &felt );
	scene.bodies.mass = UB_ALL( &mass );
	scene.bodies.drag = UB_ALL( &drag );

	int clicks = 0;
	float loudest = 0;
	for ( int tick = 0; tick < 60 * 12; ++tick )
	{
		scene.bodies.count = count;
		ub_result r = ub_step( memory, sizeof memory, &scene, 1.0f / 60 );
		if ( r.status != UB_OK ) return printf( "physics: %d, needs %zu bytes. %s\n", r.status, r.bytes_needed, r.problem ? r.problem : "" ), 1;
		for ( int i = 0; i < r.contact_count; ++i )
		{
			const ub_contact *c = &r.contacts[i];
			if ( !( c->flags & UB_BEGAN ) ) continue;
			if ( c->b != UB_LEVEL )
			{
				++clicks;
				loudest = fmaxf( loudest, c->hit_speed );
			}
			else if ( c->tag_b )
				for ( int k = 0; k < count; ++k )
					if ( balls[k].number == (int)UB_ID_INDEX( c->a ) ) balls[k].potted = (int)c->tag_b;
		}
		for ( int k = 0; k < count; ++k )
			if ( balls[k].potted )
			{
				printf( "%4.1f s: ball %d in pocket %d\n", tick / 60.0, balls[k].number, balls[k].potted );
				balls[k--] = balls[--count]; /* that is all it takes to remove it */
			}
	}
	printf( "%d clicks, the loudest at %.1f m/s, %d balls left on the table\n", clicks, loudest, count );
	return 0;
}
