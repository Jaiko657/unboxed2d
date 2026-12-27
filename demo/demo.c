/* The browser demo: a small game in pixels with y down. Compiled to WebAssembly
   by `make demo`. Everything the page draws, it reads straight out of things[]. */
#include "../unboxed2d.h"

#include <math.h>

#define PUBLIC __attribute__( ( visibility( "default" ) ) )
#define TILE 32
#define COLUMNS 40
#define ROWS 20
#define DT ( 1.0f / 60 )
#define METER 32

enum { HERO, CRATE, BALL, PLANK, LIFT, WHEEL };

typedef struct Thing
{
	ub_vec2 at, speed, half;
	float angle, spin, radius;
	uint32_t id, flags, look;
	ub_surface surface;
} Thing;

static Thing things[700];
static int thing_count, joint_count, shape_count, dragging;
static uint32_t next_id;
static ub_joint joints[64];
static ub_shape tiles[COLUMNS * ROWS];
static _Alignas( 16 ) char memory[4 << 20], level_memory[512 << 10], query_memory[512 << 10];
static ub_space level;
static ub_scene scene;
static float seconds;
static int on_ground, contact_count, awake_count;
static float ground_speed;
static uint32_t held;     /* id + 1 of what the pointer has hold of */
static ub_vec2 held_at;   /* where on it */

static const char *playground[ROWS] = {
	"########################################",
	"#......................................#",
	"#......................................#",
	"#......................................#",
	"#............................cc........#",
	"#.........................o..cc........#",
	"#..........======........#########.....#",
	"#......................................#",
	"#......................................#",
	"#.......======.........................#",
	"#......................................#",
	"#...======......####........####.......#",
	"#......................................#",
	"#.................................c....#",
	"#.....cc..........................c....#",
	"#.....cc......c................c..c....#",
	"#..P..cc..o..ccc..............cc..c....#",
	"########################...#############",
	"########################ooo#############",
	"########################################",
};

static ub_vec2 v( float x, float y ) { return ( ub_vec2 ){ x, y }; }

static Thing *add( uint32_t look, float x, float y, float hx, float hy, float radius )
{
	if ( thing_count >= 690 ) return &things[699];
	Thing *t = &things[thing_count++];
	*t = ( Thing ){ .at = { x, y }, .half = { hx, hy }, .radius = radius, .id = next_id++, .look = look, .surface = ub_surface_default() };
	return t;
}

static ub_joint *hinge( uint64_t a, uint64_t b, ub_vec2 at_a, ub_vec2 at_b )
{
	joints[joint_count] = ( ub_joint ){ .kind = UB_HINGE, .a = a, .b = b, .anchor_a = at_a, .anchor_b = at_b };
	return &joints[joint_count++];
}

static Thing *find( uint32_t id )
{
	for ( int i = 0; i < thing_count; ++i )
		if ( things[i].id == id ) return &things[i];
	return 0;
}

static void tile( int column, int row, char kind )
{
	if ( kind == '#' ) tiles[shape_count++] = ub_box( v( TILE * ( (float)column + 0.5f ), TILE * ( (float)row + 0.5f ) ), v( 16, 16 ) );
	if ( kind == '=' )
	{
		ub_shape *s = &tiles[shape_count++];
		*s = ub_box( v( TILE * ( (float)column + 0.5f ), TILE * (float)row + 4 ), v( 16, 4 ) );
		s->surface.one_way = v( 0, -1 );
	}
}

PUBLIC void start( int which )
{
	thing_count = joint_count = shape_count = dragging = 0;
	next_id = 0;
	held = 0;
	seconds = 0;
	Thing *hero = add( HERO, 200, 500, 9, 17, 3 );
	hero->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP;
	hero->surface.friction = 0;

	for ( int row = 0; row < ROWS; ++row )
		for ( int c = 0; c < COLUMNS; ++c )
		{
			char kind = playground[row][c];
			float x = TILE * ( (float)c + 0.5f ), y = TILE * ( (float)row + 0.5f );
			if ( which != 0 ) kind = row == 0 || row > 16 || c == 0 || c == COLUMNS - 1 ? '#' : '.';
			tile( c, row, kind );
			if ( kind == 'c' ) add( CRATE, x, y, 16, 16, 0 );
			if ( kind == 'o' ) add( BALL, x, y, 0, 0, 13 )->surface.bounce = 0.6f;
			if ( kind == 'P' ) hero->at = v( x, y );
		}
	ub_space_build( &level, level_memory, sizeof level_memory, tiles, shape_count, METER );

	if ( which == 0 )
	{
		/* A bridge of planks between the two ledges. */
		uint64_t before = UB_LEVEL;
		ub_vec2 from = v( 20 * TILE, 11 * TILE + 6 );
		for ( int i = 0; i < 8; ++i )
		{
			Thing *p = add( PLANK, 20 * TILE + 16 + 32 * (float)i, 11 * TILE + 6, 15, 4, 0 );
			hinge( before, p->id, from, v( -16, 0 ) );
			before = p->id;
			from = v( 16, 0 );
		}
		hinge( before, UB_LEVEL, from, v( 28 * TILE, 11 * TILE + 6 ) );
		/* A seesaw. */
		Thing *saw = add( PLANK, 19.5f * TILE, 16 * TILE + 4, 70, 5, 0 );
		ub_joint *pin = hinge( UB_LEVEL, saw->id, saw->at, v( 0, 0 ) );
		pin->limit = 1;
		pin->min = -0.35f;
		pin->max = 0.35f;
		/* A lift. */
		add( LIFT, 36.5f * TILE, 16.8f * TILE, 44, 5, 0 )->flags = UB_KINEMATIC;
		/* A cart: a box and two sprung wheels. */
		Thing *cart = add( PLANK, 9 * TILE, 10.0f * TILE - 90, 34, 8, 0 );
		for ( int side = -1; side <= 1; side += 2 )
		{
			Thing *w = add( WHEEL, cart->at.x + 24 * (float)side, cart->at.y + 14, 0, 0, 11 );
			joints[joint_count++] = ( ub_joint ){ .kind = UB_WHEEL, .a = cart->id, .b = w->id, .anchor_a = { 24 * (float)side, 14 },
			                                      .axis = { 0, 1 }, .spring = 5, .damping = 0.7f, .limit = 1, .min = -6, .max = 6 };
		}
	}
	if ( which == 1 )
		for ( int row = 0; row < 19; ++row )
			for ( int i = 0; i < 19 - row; ++i )
				add( CRATE, 740 + 25 * ( (float)i - 0.5f * (float)( 18 - row ) ), 17 * TILE - 12 - 24.1f * (float)row, 12, 12, 0 );

	scene = ( ub_scene ){ .gravity = { 0, 1000 }, .units_per_meter = METER, .level = &level, .joints = joints };
	ub_bodies *b = &scene.bodies;
	b->position = UB_FIELD( things, at );
	b->velocity = UB_FIELD( things, speed );
	b->half_size = UB_FIELD( things, half );
	b->angle = UB_FIELD( things, angle );
	b->spin = UB_FIELD( things, spin );
	b->radius = UB_FIELD( things, radius );
	b->id = UB_FIELD( things, id );
	b->flags = UB_FIELD( things, flags );
	b->surface = UB_FIELD( things, surface );
	/* Ids start again from 0, so forget the last game. */
	for ( unsigned i = 0; i < sizeof memory; ++i ) memory[i] = 0;
}

/* Called when the pointer goes down. Tools: 0 pull, 1 place, 2 crate, 3 ball, 4 remove. */
PUBLIC int press( float x, float y, int tool )
{
	held = 0;
	if ( tool == 2 ) held = add( CRATE, x, y, 16, 16, 0 )->id + 1, held_at = v( 0, 0 );
	if ( tool == 3 )
	{
		Thing *t = add( BALL, x, y, 0, 0, 9 + 6 * (float)( next_id * 7 % 5 ) / 4 );
		t->surface.bounce = 0.6f;
		held = t->id + 1, held_at = v( 0, 0 );
	}
	if ( tool == 2 || tool == 3 ) return 1;

	ub_space bodies;
	scene.bodies.count = thing_count;
	if ( !ub_space_build_bodies( &bodies, query_memory, sizeof query_memory, &scene ) ) return 0;
	ub_hit hit;
	if ( !ub_nearest( &bodies, v( x, y ), 14, 0, &hit ) ) return 0;
	Thing *t = find( UB_ID_INDEX( hit.body ) );
	if ( !t || t->look == LIFT ) return 0;
	if ( tool == 4 )
	{
		if ( t->look != HERO ) *t = things[--thing_count];
		return 1;
	}
	held = t->id + 1;
	float c = cosf( t->angle ), s = sinf( t->angle ), dx = x - t->at.x, dy = y - t->at.y;
	held_at = v( c * dx + s * dy, c * dy - s * dx );
	return 1;
}

PUBLIC void release( void ) { held = 0; }

PUBLIC int tick( int left, int right, int jump, int down, float x, float y, int tool )
{
	Thing *hero = find( 0 ), *lift = 0;
	for ( int i = 0; i < thing_count; ++i )
		if ( things[i].look == LIFT ) lift = &things[i];
	seconds += DT;
	if ( lift )
	{
		float to = ( 11.6f - 5.2f * cosf( -0.7f * seconds ) * -1 ) * TILE;
		lift->speed = ub_velocity_to( lift->at, v( lift->at.x, to ), DT );
	}

	/* The hero is an ordinary body that we happen to steer. */
	float want = ground_speed + 190 * (float)( right - left ), most = on_ground ? 60 : 30;
	float change = want - hero->speed.x;
	hero->speed.x += change > most ? most : change < -most ? -most : change;
	if ( jump && on_ground ) hero->speed.y = -520;
	hero->flags = UB_FIXED_ROTATION | UB_NEVER_SLEEP | ( down ? UB_DROP : 0 );

	/* Placing writes the position. Pulling is a joint that is only in the array
	   while the button is down. */
	Thing *grabbed = held ? find( held - 1 ) : 0;
	int used = joint_count;
	if ( grabbed && tool == 0 )
	{
		float area = grabbed->half.x > 0 ? 4 * ( grabbed->half.x + grabbed->radius ) * ( grabbed->half.y + grabbed->radius )
		                                 : 3.14f * grabbed->radius * grabbed->radius;
		joints[used++] = ( ub_joint ){ .kind = UB_DRAG, .a = UB_LEVEL, .b = grabbed->id, .anchor_a = { x, y }, .anchor_b = held_at,
		                               .spring = 6, .damping = 0.8f, .max_force = area / ( METER * METER ) * 9000, .collide = 1 };
	}
	else if ( grabbed )
	{
		grabbed->at = v( x - held_at.x, y - held_at.y );
		grabbed->speed = v( 0, 0 );
	}

	scene.bodies.count = thing_count;
	scene.joint_count = used;
	ub_result r = ub_step( memory, sizeof memory, &scene, DT );
	if ( r.status != UB_OK ) return 0;

	on_ground = 0;
	ground_speed = 0;
	for ( int i = 0; i < r.contact_count; ++i )
	{
		const ub_contact *c = &r.contacts[i];
		int first = c->a == 0;
		if ( !( c->flags & UB_TOUCHING ) || ( !first && c->b != 0 ) ) continue;
		if ( ( first ? c->normal.y : -c->normal.y ) < 0.6f ) continue;
		on_ground = 1;
		uint64_t under = first ? c->b : c->a;
		Thing *t = under == UB_LEVEL ? 0 : find( UB_ID_INDEX( under ) );
		if ( t ) ground_speed = t->speed.x;
	}
	contact_count = r.contact_count;
	awake_count = r.awake_count;
	return 1;
}

PUBLIC void *get_things( void ) { return things; }
PUBLIC int get_thing_size( void ) { return (int)sizeof( Thing ); }
PUBLIC int get_count( void ) { return thing_count; }
PUBLIC int get_contacts( void ) { return contact_count; }
PUBLIC int get_awake( void ) { return awake_count; }
PUBLIC int get_grounded( void ) { return on_ground; }
PUBLIC int get_tile( int which, int column, int row )
{
	if ( which == 0 ) return playground[row][column];
	return row == 0 || row > 16 || column == 0 || column == COLUMNS - 1 ? '#' : '.';
}
