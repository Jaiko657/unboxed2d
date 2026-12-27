/* A top-down shooter that only wants collision. Nothing is simulated and
   ub_step is never called. Every number is in its own array. */
#include "../unboxed2d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define ZOMBIES 500
static float zombie_x[ZOMBIES], zombie_y[ZOMBIES], zombie_vx[ZOMBIES], zombie_vy[ZOMBIES];

int main( void )
{
	/* The walls, in tiles. Built once. */
	ub_shape walls[] = {
		ub_box( ( ub_vec2 ){ 0, -20 }, ( ub_vec2 ){ 30, 1 } ), ub_box( ( ub_vec2 ){ 0, 20 }, ( ub_vec2 ){ 30, 1 } ),
		ub_box( ( ub_vec2 ){ -30, 0 }, ( ub_vec2 ){ 1, 20 } ), ub_box( ( ub_vec2 ){ 30, 0 }, ( ub_vec2 ){ 1, 20 } ),
		ub_box_turned( ( ub_vec2 ){ 6, 0 }, ( ub_vec2 ){ 0.5f, 6 }, 0.6f ),
	};
	int wall_count = (int)( sizeof walls / sizeof walls[0] );
	ub_space level, crowd;
	size_t bytes = ub_space_bytes( wall_count );
	ub_space_build( &level, malloc( bytes ), bytes, walls, wall_count, 1 );

	for ( int i = 0; i < ZOMBIES; ++i )
	{
		zombie_x[i] = -28 + 32 * (float)( rand() % 1000 ) / 1000;
		zombie_y[i] = -18 + 36 * (float)( rand() % 1000 ) / 1000;
	}
	float zombie_size = 0.4f;
	ub_scene scene = { 0 };
	scene.bodies.count = ZOMBIES;
	scene.bodies.position = UB_XY( zombie_x, zombie_y );
	scene.bodies.velocity = UB_XY( zombie_vx, zombie_vy );
	scene.bodies.radius = UB_ALL( &zombie_size );
	size_t crowd_bytes = ub_space_bytes_bodies( &scene );
	void *crowd_memory = malloc( crowd_bytes );

	ub_vec2 at = { -10, 0 };
	ub_shape body = ub_circle( ( ub_vec2 ){ 0, 0 }, 0.5f );
	for ( int tick = 0; tick < 240; ++tick )
	{
		/* Walk right into the slanted wall and slide along it. */
		ub_slide_result r = ub_slide( &level, &body, ( ub_pose ){ at, 0 }, ( ub_vec2 ){ 5, 0 }, 1.0f / 60, NULL );
		at = r.position;
	}
	printf( "slid along the wall to %.2f, %.2f\n", at.x, at.y );

	/* Who is near whom, for the whole crowd. This is the proximity system. */
	ub_space_build_bodies( &crowd, crowd_memory, crowd_bytes, &scene );
	int pairs = 0, check = 0;
	ub_shape around = ub_circle( ( ub_vec2 ){ 0, 0 }, 3 );
	for ( int i = 0; i < ZOMBIES; ++i )
	{
		ub_hit near[64];
		ub_pose here = { { zombie_x[i], zombie_y[i] }, 0 };
		pairs += ub_overlap( &crowd, &around, here, NULL, near, 64 ) - 1; /* itself */
	}
	for ( int i = 0; i < ZOMBIES; ++i )
		for ( int k = 0; k < ZOMBIES; ++k )
			check += i != k && hypotf( zombie_x[i] - zombie_x[k], zombie_y[i] - zombie_y[k] ) <= 3.4f;
	printf( "%d zombies have %d neighbours between them. The slow way finds %d\n", ZOMBIES, pairs, check );

	/* A gunshot: the first zombie in the way, unless a wall is nearer. */
	crowd.next = &level;
	ub_hit hit;
	if ( ub_ray( &crowd, at, ( ub_vec2 ){ at.x - 60, at.y - 5 }, NULL, &hit ) )
	{
		if ( hit.body == UB_LEVEL ) printf( "shot wall %d\n", hit.shape );
		else printf( "shot zombie %u from %.1f away\n", UB_ID_INDEX( hit.body ), hit.distance );
	}
	free( level.items );
	free( crowd_memory );
	return 0;
}
