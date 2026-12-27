/* The same scenes in Unboxed2D and in stock Box2D, side by side.
   make versus BOX2D=/path/to/box2d BOX2D_LIB=/path/to/libbox2d.a */
#include "../unboxed2d.h"
#include "box2d/box2d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DT ( 1.0f / 60 )
#define MAX 2000

typedef struct Crate
{
	ub_vec2 pos, vel, half;
	float angle, spin, radius;
	uint32_t flags;
} Crate;

static Crate crates[MAX];
static b2BodyId bodies[MAX];
static ub_joint joints[MAX];
static ub_shape level[16];
static int crate_count, joint_count, level_count;
static b2WorldId world;
static ub_scene scene;
static ub_surface surface;
static size_t memory_bytes = 32 << 20;
static void *memory;

static double now( void )
{
	struct timespec t;
	clock_gettime( CLOCK_MONOTONIC, &t );
	return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6;
}

static void begin( int sleep )
{
	crate_count = joint_count = level_count = 0;
	memset( memory, 0, memory_bytes );
	memset( &scene, 0, sizeof scene );
	surface = ub_surface_default();
	scene.gravity = ( ub_vec2 ){ 0, -10 };
	scene.no_sleep = !sleep;
	scene.level_shapes = level;
	scene.joints = joints;
	ub_bodies *b = &scene.bodies;
	b->position = UB_FIELD( crates, pos );
	b->velocity = UB_FIELD( crates, vel );
	b->half_size = UB_FIELD( crates, half );
	b->angle = UB_FIELD( crates, angle );
	b->spin = UB_FIELD( crates, spin );
	b->radius = UB_FIELD( crates, radius );
	b->flags = UB_FIELD( crates, flags );
	b->surface = UB_ALL( &surface );
	b2WorldDef def = b2DefaultWorldDef();
	def.gravity.x = 0, def.gravity.y = -10;
	def.enableSleep = sleep;
	world = b2CreateWorld( &def );
}

static void wall( float x, float y, float hx, float hy, float angle )
{
	level[level_count++] = ub_box_turned( ( ub_vec2 ){ x, y }, ( ub_vec2 ){ hx, hy }, angle );
	b2BodyDef def = b2DefaultBodyDef();
	b2BodyId body = b2CreateBody( world, &def );
	b2ShapeDef shape = b2DefaultShapeDef();
	b2Polygon box = b2MakeOffsetBox( hx, hy, ( b2Vec2 ){ x, y }, b2MakeRot( angle ) );
	b2CreatePolygonShape( body, &shape, &box );
}

/* hy 0 makes a ball */
static int crate( float x, float y, float hx, float hy )
{
	int i = crate_count++;
	crates[i] = ( Crate ){ .pos = { x, y } };
	b2BodyDef def = b2DefaultBodyDef();
	def.type = b2_dynamicBody;
	def.position.x = x, def.position.y = y;
	bodies[i] = b2CreateBody( world, &def );
	b2ShapeDef shape = b2DefaultShapeDef();
	if ( hy > 0 )
	{
		crates[i].half = ( ub_vec2 ){ hx, hy };
		b2Polygon box = b2MakeBox( hx, hy );
		b2CreatePolygonShape( bodies[i], &shape, &box );
	}
	else
	{
		crates[i].radius = hx;
		b2Circle ball = { { 0, 0 }, hx };
		b2CreateCircleShape( bodies[i], &shape, &ball );
	}
	return i;
}

static void hinge( int a, int b, ub_vec2 at_a, ub_vec2 at_b )
{
	joints[joint_count++] = ( ub_joint ){ .kind = UB_HINGE, .a = a < 0 ? UB_LEVEL : (uint64_t)a, .b = (uint64_t)b, .anchor_a = at_a, .anchor_b = at_b };
	b2BodyDef pin = b2DefaultBodyDef();
	b2RevoluteJointDef def = b2DefaultRevoluteJointDef();
	def.base.bodyIdA = a < 0 ? b2CreateBody( world, &pin ) : bodies[a];
	def.base.bodyIdB = bodies[b];
	def.base.localFrameA.p = ( b2Vec2 ){ at_a.x, at_a.y };
	def.base.localFrameB.p = ( b2Vec2 ){ at_b.x, at_b.y };
	b2CreateRevoluteJoint( world, &def );
}

static void run( const char *name, int steps )
{
	double mine = 1e30, theirs = 1e30, t;
	size_t used = 0;
	int contacts = 0;
	double total_mine = 0, total_theirs = 0;
	scene.bodies.count = crate_count;
	scene.level_shape_count = level_count;
	scene.joint_count = joint_count;
	for ( int i = 0; i < steps; ++i )
	{
		t = now();
		ub_result r = ub_step( memory, memory_bytes, &scene, DT );
		t = now() - t;
		total_mine += t;
		if ( t < mine ) mine = t;
		if ( r.status != UB_OK ) printf( "step failed: %d %s\n", r.status, r.problem ? r.problem : "" ), exit( 1 );
		if ( r.bytes_needed > used ) used = r.bytes_needed;
		contacts = r.contact_count;
		t = now();
		b2World_Step( world, DT, 4 );
		t = now() - t;
		total_theirs += t;
		if ( t < theirs ) theirs = t;
	}
	float worst = 0, sum = 0, top_mine = 0, top_theirs = 0;
	for ( int i = 0; i < crate_count; ++i )
	{
		b2Vec2 p = b2ToVec2( b2Body_GetPosition( bodies[i] ) );
		float d = hypotf( p.x - crates[i].pos.x, p.y - crates[i].pos.y );
		worst = fmaxf( worst, d );
		sum += d;
		top_mine = i ? fmaxf( top_mine, crates[i].pos.y ) : crates[i].pos.y;
		top_theirs = i ? fmaxf( top_theirs, p.y ) : p.y;
	}
	printf( "%-26s %5d %5d | %7.3f %7.3f  %4.0f%% | %7.3f %7.3f | %7.3f %7.3f | %5zu\n", name, crate_count, contacts, total_mine / steps,
	        total_theirs / steps, 100 * total_theirs / total_mine, sum / (float)crate_count, worst, top_mine, top_theirs, used / 1024 );
	b2DestroyWorld( world );
}

static void pyramid( int base, int sleep )
{
	begin( sleep );
	wall( 0, -1, 100, 1, 0 );
	for ( int row = 0; row < base; ++row )
		for ( int i = 0; i < base - row; ++i )
			crate( 1.1f * ( (float)i - 0.5f * (float)( base - row - 1 ) ), 0.5f + 1.02f * (float)row, 0.5f, 0.5f );
}

int main( void )
{
	memory = calloc( 1, memory_bytes );
	printf( "%-26s %5s %5s | %-22s | %-15s | %-15s | KB\n", "scene", "body", "cont", "ms/step ub, b2, speed", "apart avg, max", "top ub, b2" );
	begin( 0 );
	wall( 0, -1, 100, 1, 0 );
	for ( int i = 0; i < 10; ++i ) crate( 0, 0.5f + 1.02f * (float)i, 0.5f, 0.5f );
	run( "stack of 10", 300 );

	pyramid( 19, 0 );
	run( "pyramid, 190 crates", 600 );
	pyramid( 40, 0 );
	run( "pyramid, 820 crates", 300 );
	pyramid( 19, 1 );
	run( "pyramid, 190, may sleep", 600 );

	for ( int n = 200; n <= 1000; n += 800 )
	{
		begin( 0 );
		wall( 0, -1, 20, 1, 0 );
		wall( -15, 30, 1, 40, 0 );
		wall( 15, 30, 1, 40, 0 );
		wall( -4, 6, 5, 0.2f, -0.4f );
		wall( 5, 11, 5, 0.2f, 0.4f );
		unsigned x = 1;
		for ( int i = 0; i < n; ++i )
		{
			x = x * 1103515245 + 12345;
			float r = (float)( x >> 16 & 255 ) / 255;
			crate( -12 + 1.25f * (float)( i % 20 ), 14 + 1.3f * (float)( i / 20 ), 0.25f + 0.3f * r, i % 3 ? 0.55f - 0.3f * r : 0 );
		}
		run( n == 200 ? "mixed pile, 200" : "mixed pile, 1000", 600 );
	}

	begin( 0 );
	for ( int i = 0; i < 30; ++i )
	{
		crate( 0.5f + (float)i, 0, 0.5f, 0.1f );
		hinge( i - 1, i, ( ub_vec2 ){ i ? 0.5f : 0, 0 }, ( ub_vec2 ){ -0.5f, 0 } );
	}
	run( "chain of 30 hinges, 1 s", 60 );

	begin( 0 );
	wall( 20, 0, 0.05f, 10, 0 );
	int shot = crate( 0, 3, 0.1f, 0 );
	crates[shot].vel.x = 400;
	b2Body_SetLinearVelocity( bodies[shot], ( b2Vec2 ){ 400, 0 } );
	run( "bullet at a thin wall", 30 );
	printf( "  bullet x: %f and wall at 20\n", crates[shot].pos.x );
	return 0;
}
