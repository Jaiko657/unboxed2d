/* Unboxed2D: 2D physics that works on your data.

   There is no world. You keep positions and velocities wherever you like, and
   once a tick you tell the library where they are:

       static double memory[32 * 1024];        // zeroed, 256 KB, yours

       ub_scene scene = { 0 };
       scene.gravity         = (ub_vec2){ 0, -10 };
       scene.bodies.count    = crate_count;
       scene.bodies.position = UB_FIELD( crates, pos );
       scene.bodies.velocity = UB_FIELD( crates, vel );
       scene.bodies.half_size = UB_FIELD( crates, half );
       ub_step( memory, sizeof memory, &scene, dt );

   Your positions and velocities have now moved. Nothing was registered, so
   nothing needs unregistering: a body exists because it is in the array.

   WHAT THE LIBRARY REMEMBERS
   Only what is in the memory you hand it: how hard things were pressing on each
   other last tick (stacks need it), and what has gone to sleep. It is a cache.
   Zero it and the game carries on. Copy it, along with your own arrays, and you
   have a snapshot. Use two blocks and you have two separate simulations.

   MOVING THINGS YOURSELF
   Just write to your position. That is a teleport: nothing is swept in between,
   and anything asleep there wakes up. To shove something, write its velocity.

   PARTS THAT WORK ALONE
   ub_collide, ub_mass         two shapes, no memory
   ub_space_*, ub_ray, ...     "what is near this?" over many shapes
   ub_slide                    move a character along walls, no simulation
   ub_step                     everything
   ub_find_contacts, ub_solve  ub_step in two halves, so you can edit contacts

   The collision maths, contact solver and joints come from Box2D by Erin Catto.
   See box2d_math.inl for its licence. */

#ifndef UNBOXED2D_H
#define UNBOXED2D_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UB_VERSION "0.4.1"

#ifndef UB_API
#define UB_API
#endif

typedef struct ub_vec2 { float x, y; } ub_vec2;

/* The numbers in your own arrays are floats. If they are doubles, define
   UB_DOUBLE for the whole build, this library included. Only streams change:
   ub_vec2, shapes and the maths inside stay float, so it adds no precision. */
#ifdef UB_DOUBLE
typedef double ub_real;
/* So that a game and a library built differently fail to link. */
#define ub_step ub_step_double
#define ub_find_contacts ub_find_contacts_double
#define ub_solve ub_solve_double
#define ub_space_build_bodies ub_space_build_bodies_double
#else
typedef float ub_real;
#endif

/* What the stream macros further down are made of. UB_KIND says what type a
   value has: 'f' float, 'd' double, 'i' whole number, otherwise its alignment,
   or 0 where the compiler cannot tell. */
#define UB_REALS( p ) ( 1 ? ( p ) : (ub_real *)0 )
#define UB_STREAM_OF( p, stride, y, value ) UB_STREAM_MAKE( p, stride, y, sizeof( value ), UB_KIND( value ) )
#ifdef __cplusplus
#define UB_STREAM_MAKE( p, stride, y, size, kind ) \
	ub_stream{ (void *)( p ), (int)( stride ), (void *)( y ), (int)( size ), (int)( kind ) }
#define UB_KIND( value ) ub_kind_of( (decltype( &( value ) ))0 )
extern "C++" {
template <class T> constexpr int ub_kind_of( const volatile T * ) { return (int)alignof( T ); }
constexpr int ub_kind_of( const volatile float * ) { return 'f'; }
constexpr int ub_kind_of( const volatile double * ) { return 'd'; }
constexpr int ub_kind_of( const volatile bool * ) { return 'i'; }
constexpr int ub_kind_of( const volatile char * ) { return 'i'; }
constexpr int ub_kind_of( const volatile signed char * ) { return 'i'; }
constexpr int ub_kind_of( const volatile unsigned char * ) { return 'i'; }
constexpr int ub_kind_of( const volatile short * ) { return 'i'; }
constexpr int ub_kind_of( const volatile unsigned short * ) { return 'i'; }
constexpr int ub_kind_of( const volatile int * ) { return 'i'; }
constexpr int ub_kind_of( const volatile unsigned int * ) { return 'i'; }
constexpr int ub_kind_of( const volatile long * ) { return 'i'; }
constexpr int ub_kind_of( const volatile unsigned long * ) { return 'i'; }
constexpr int ub_kind_of( const volatile long long * ) { return 'i'; }
constexpr int ub_kind_of( const volatile unsigned long long * ) { return 'i'; }
}
#else
#define UB_STREAM_MAKE( p, stride, y, size, kind ) \
	( ub_stream ){ (void *)( p ), (int)( stride ), (void *)( y ), (int)( size ), (int)( kind ) }
#if defined( __clang__ ) || ( defined( __GNUC__ ) && __GNUC__ >= 5 )
#define UB_KIND( value ) __extension__ UB_KIND_OR( value, __alignof__( __typeof__( value ) ) )
#elif defined( __STDC_VERSION__ ) && __STDC_VERSION__ >= 201112L
#define UB_KIND( value ) UB_KIND_OR( value, 0 )
#else
#define UB_KIND( value ) 0
#endif
#define UB_KIND_OR( value, other ) \
	_Generic( ( value ), float: 'f', double: 'd', _Bool: 'i', char: 'i', signed char: 'i', unsigned char: 'i', \
	          short: 'i', unsigned short: 'i', int: 'i', unsigned int: 'i', long: 'i', unsigned long: 'i', \
	          long long: 'i', unsigned long long: 'i', default: (int)( other ) )
#endif

/* ------------------------------------------------------------------ shapes */

#define UB_MAX_POINTS 8

/* Who hits whom: A and B collide if A.layer & B.hits and B.layer & A.hits.
   Leaving layer 0 means layer 1. Leaving hits 0 means everything. */
typedef struct ub_surface {
	float friction;     /* 0 is ice. The two sides are combined as sqrt(a*b) */
	float bounce;       /* 0 none, 1 perfect. The larger side wins */
	float density;      /* kg per square metre. 0 adds no mass */
	float rolling;      /* resistance to rolling, for balls that should stop */
	float belt;         /* conveyor belt speed. With y up, positive carries things
	                       to the right along the top. With y down, left */
	ub_vec2 one_way;    /* non-zero: solid only from the side this points to.
	                       A rope you can jump up through points up. It turns
	                       with the body. Works with y up or y down */
	uint32_t layer, hits;
	uint32_t flags;     /* UB_SENSOR */
	uint32_t tag;       /* yours, handed back in contacts and hits */
} ub_surface;

enum {
	UB_SENSOR = 1,      /* reports contacts but nothing bumps into it */
	UB_CHAIN  = 2       /* set by ub_chain */
};

/* One point is a circle, two is a capsule or a line, three or more is a convex
   polygon. The radius rounds all of them. That is every shape there is. */
typedef struct ub_shape {
	ub_vec2 points[UB_MAX_POINTS];
	int count;
	float radius;
	ub_surface surface;
} ub_shape;

/* These fill in friction 0.6, density 1, everything else 0. */
UB_API ub_surface ub_surface_default( void );
UB_API ub_shape ub_circle( ub_vec2 center, float radius );
UB_API ub_shape ub_capsule( ub_vec2 a, ub_vec2 b, float radius );
UB_API ub_shape ub_line( ub_vec2 a, ub_vec2 b );
UB_API ub_shape ub_box( ub_vec2 center, ub_vec2 half_size );
UB_API ub_shape ub_box_turned( ub_vec2 center, ub_vec2 half_size, float angle );
/* Wraps the points in a convex hull. count is 0 in the result if they are all
   on a line, or if there are more than UB_MAX_POINTS. */
UB_API ub_shape ub_polygon( const ub_vec2 *points, int count );
/* Smooth ground: one line per edge, solid on one side only, with no bumps where
   edges meet. An edge going towards +x is solid on its -y side. So with y up,
   list the ground from right to left. With y down, left to right.
   Writes count shapes if loop, else count - 1 (the ends have no neighbours).
   Returns how many were written. */
UB_API int ub_chain( ub_shape *out, const ub_vec2 *points, int count, int loop );

/* ------------------------------------------------------- shapes, no memory */

typedef struct ub_pose { ub_vec2 at; float angle; } ub_pose;

typedef struct ub_touch {
	int count;           /* 0, 1 or 2 points */
	ub_vec2 normal;      /* from a towards b */
	ub_vec2 points[2];
	float gaps[2];       /* negative is overlap */
} ub_touch;

/* Where do these touch? Points a couple of hundredths of a unit apart count. */
UB_API ub_touch ub_collide( const ub_shape *a, ub_pose pose_a, const ub_shape *b, ub_pose pose_b );
/* Distance between two shapes, 0 if they overlap. Points may be NULL. */
UB_API float ub_distance( const ub_shape *a, ub_pose pose_a, const ub_shape *b, ub_pose pose_b,
                          ub_vec2 *point_a, ub_vec2 *point_b );

typedef struct ub_mass_info { float mass; float inertia; ub_vec2 center; } ub_mass_info;
/* Mass is in kg and density is per square metre, whatever your length unit is.
   inertia is about the centre of mass, in kg times your units squared. */
UB_API ub_mass_info ub_mass( const ub_shape *shapes, int count, float units_per_meter );

/* ----------------------------------------------------------------- streams */

/* Where one property of every body lives: a pointer to the first and the gap in
   bytes to the next. That covers arrays of structs, structs of arrays and ECS
   components. A gap of 0 gives every body the same value.
   For x,y pairs, y is where the first y is. NULL means straight after x.
   The macros fill in size and kind, so that a step can refuse data of the wrong
   type and say so in ub_result.problem. Leave them 0 to skip that. */
typedef struct ub_stream { void *at; int stride; void *y; int size, kind; } ub_stream;

/* UB_ARRAY     an array of the values themselves
   UB_FIELD     a member of an array of structs
   UB_FIELD_XY  the same for x,y pairs, naming both. They can be anywhere in the
                struct: UB_FIELD_XY( crates, x, y ), or ( crates, pos.x, pos.y ).
                The compiler complains if either is not a ub_real
   UB_XY        an array of xs and another of ys, checked in the same way
   UB_ALL       one value for every body
   UB_STREAM    anything else, by hand and with nothing checked */
#define UB_ARRAY( array )          UB_STREAM_OF( ( array ), sizeof *( array ), 0, *( array ) )
#define UB_FIELD( array, member )  UB_STREAM_OF( &( array )->member, sizeof *( array ), 0, ( array )->member )
#define UB_FIELD_XY( array, member_x, member_y ) \
	UB_STREAM_OF( UB_REALS( &( array )->member_x ), sizeof *( array ), UB_REALS( &( array )->member_y ), ( array )->member_x )
#define UB_XY( xs, ys )            UB_STREAM_OF( UB_REALS( xs ), sizeof *( xs ), UB_REALS( ys ), *( xs ) )
#define UB_ALL( pointer )          UB_STREAM_OF( ( pointer ), 0, 0, *( pointer ) )
#define UB_STREAM( p, stride, y )  UB_STREAM_MAKE( p, stride, y, 0, 0 )

/* How contacts, joints and queries name a body: its id in the low half and its
   generation in the high half. */
#define UB_ID( id, generation ) ( (uint64_t)(uint32_t)( id ) | (uint64_t)(uint32_t)( generation ) << 32 )
#define UB_ID_INDEX( name )     ( (uint32_t)( name ) )
/* Names the level, or a fixed point in space when used in a joint. */
#define UB_LEVEL ( ~(uint64_t)0 )

enum { /* ub_bodies.flags. 0 is an ordinary moving body */
	UB_STATIC         = 1,  /* never moves */
	UB_KINEMATIC      = 2,  /* moves by its velocity and nothing can push it */
	UB_FIXED_ROTATION = 4,
	UB_BULLET         = 8,  /* also cannot tunnel through moving bodies */
	UB_NEVER_SLEEP    = 16,
	UB_DROP           = 32, /* let go of any one-way surface and fall through.
	                           One tick is enough */
	UB_OFF            = 64  /* skip this body, as if it were not in the array */
};

typedef struct ub_bodies {
	int count;
	/* Optional. If your arrays have gaps, list which entries to use: the dense
	   half of a sparse set, or the result of an ECS query. */
	const uint32_t *list;

	/* A number means a ub_real, which is a float unless you define UB_DOUBLE.

	   Read and written. position and velocity are required. Without angle and
	   spin nothing turns, which is all a game made of upright boxes needs. */
	ub_stream position;      /* x, y */
	ub_stream velocity;      /* x, y. Of the centre of mass */
	ub_stream angle;         /* number, radians. Never wrapped */
	ub_stream spin;          /* number, radians per second */

	/* Everything below is only read, and optional. */
	ub_stream id;            /* uint32_t. Default: the index in your arrays */
	ub_stream generation;    /* uint32_t. Default 0. If you reuse ids, pass this
	                            or a new body inherits the old one's contacts */
	ub_stream flags;         /* uint32_t */

	/* A body can have any of these, and parts in the scene as well. */
	ub_stream half_size;     /* x, y: a box around the position */
	ub_stream radius;        /* number: a circle, or rounds the box */
	ub_stream shape;         /* ub_shape */
	ub_stream surface;       /* ub_surface for half_size and radius */

	ub_stream mass;          /* number, kg. Default: from area and density */
	ub_stream force;         /* x, y. Applied for the whole step */
	ub_stream torque;        /* number */
	ub_stream gravity_scale; /* number. Default 1 */
	ub_stream drag;          /* number. Slows movement, per second */
	ub_stream spin_drag;     /* number */
	ub_stream step_up;       /* number. While it stands on something, walls and
	                            still bodies up to this high do not stop it. It
	                            climbs them, one-way ones too. Up is against
	                            gravity. Default 0 */
} ub_bodies;

/* An extra shape on a body, for bodies made of several. */
typedef struct ub_part { uint64_t body; ub_shape shape; } ub_part;

/* ------------------------------------------------------------------ joints */

typedef enum ub_joint_kind {
	UB_DISTANCE,    /* rod, rope or spring between two anchors */
	UB_HINGE,       /* anchors stay together, free to turn */
	UB_SLIDER,      /* b slides along a's axis and cannot turn */
	UB_WELD,        /* stuck together. A spring makes it bend */
	UB_WHEEL,       /* b spins freely and moves on a spring along a's axis */
	UB_DRAG,        /* pulls anchor_b to anchor_a no harder than max_force */
	UB_NO_COLLIDE   /* does nothing except let the two overlap */
} ub_joint_kind;

/* Joints are your array too. Remove one by leaving it out. If either body is
   gone the joint is skipped, so nothing dangles. */
typedef struct ub_joint {
	ub_joint_kind kind;
	uint64_t a, b;           /* UB_ID, or UB_LEVEL to pin to a point in space */
	ub_vec2 anchor_a, anchor_b; /* relative to each body, turning with it */
	ub_vec2 axis;            /* slider and wheel: direction, relative to a */
	float angle;             /* angle of b minus angle of a that counts as 0 */
	float length;            /* distance only */

	int limit;               /* non-zero: keep between min and max */
	float min, max;          /* distance, hinge angle or slider travel. For a
	                            rope: limit 1, min 0, max its length */
	float spring;            /* stiffness in cycles per second. 0 is rigid for
	                            distance and weld, and off for the rest */
	float damping;           /* 0 springs forever, 1 does not overshoot */
	float target;            /* hinge and slider: where the spring rests */
	float motor_speed;       /* hinge and wheel: spin. Others: travel speed */
	float motor_max;         /* most force or torque it may use. 0 is off */
	float max_force;         /* drag only. 0 is unlimited */
	float max_torque;        /* drag only: also match angles. 0 is off */
	int collide;             /* non-zero: the two bodies still collide */
	uint32_t key;            /* only if two of the same kind join the same pair */

	float force, torque;     /* written back: how hard it pulled this step.
	                            To make it break, compare and remove */
} ub_joint;

/* ------------------------------------------------------------------ spaces */

/* A set of shapes arranged for fast lookup. Build one for your level when it
   loads and reuse it. Build one from moving bodies whenever you want to ask
   about them. It copies what it needs, so your shapes can be thrown away. */
typedef struct ub_space {
	void *items, *nodes;
	int item_count, node_count;
	float units_per_meter;
	uint32_t stamp;
	const struct ub_space *next; /* queries carry on into this one, if set */
} ub_space;

typedef struct ub_filter {       /* NULL or zeroes: hit everything solid */
	uint32_t layer, hits;        /* same rule as ub_surface */
	const uint64_t *ignore;      /* bodies to skip, such as the one asking */
	int ignore_count;
	int sensors;                 /* non-zero: include sensors */
	int drop;                    /* non-zero: pass through one-way surfaces */
} ub_filter;

typedef struct ub_hit {
	uint64_t body;               /* UB_LEVEL for level shapes */
	int shape;                   /* index in the array you built from */
	uint32_t tag;
	ub_vec2 point, normal;       /* normal points out of what was hit */
	float fraction;              /* how far along the motion, 0 to 1 */
	float distance;
} ub_hit;

struct ub_scene;

UB_API size_t ub_space_bytes( int shape_count );
/* Shapes are in world positions. Returns 0 if memory is too small. */
UB_API int ub_space_build( ub_space *space, void *memory, size_t bytes, const ub_shape *shapes, int count,
                           float units_per_meter );
/* All the scene's bodies where they are now. Not its level. */
UB_API size_t ub_space_bytes_bodies( const struct ub_scene *scene );
UB_API int ub_space_build_bodies( ub_space *space, void *memory, size_t bytes, const struct ub_scene *scene );

/* Everything overlapping a shape. For "who is near me?" pass a circle.
   Returns how many there are, which may be more than max. */
UB_API int ub_overlap( const ub_space *space, const ub_shape *shape, ub_pose pose, const ub_filter *filter,
                       ub_hit *hits, int max );
/* The closest thing within range. */
UB_API int ub_nearest( const ub_space *space, ub_vec2 point, float range, const ub_filter *filter, ub_hit *hit );
/* The first thing on the way from one point to another. */
UB_API int ub_ray( const ub_space *space, ub_vec2 from, ub_vec2 to, const ub_filter *filter, ub_hit *hit );
/* The first thing a moving shape would touch. */
UB_API int ub_cast( const ub_space *space, const ub_shape *shape, ub_pose pose, ub_vec2 motion,
                    const ub_filter *filter, ub_hit *hit );

typedef struct ub_slide_result {
	ub_vec2 position, velocity;
	ub_hit hits[4];          /* what it ran into. Check normals for the ground */
	int hit_count;
} ub_slide_result;
/* Move a shape through a space, sliding along what it hits. Enough for a whole
   platformer or top-down game with no simulation. */
UB_API ub_slide_result ub_slide( const ub_space *space, const ub_shape *shape, ub_pose pose, ub_vec2 velocity,
                                 float dt, const ub_filter *filter );

/* -------------------------------------------------------------- simulation */

typedef struct ub_scene {
	ub_bodies bodies;
	const ub_part *parts;
	int part_count;
	ub_joint *joints;
	int joint_count;

	/* Walls and floors. No entities needed. Either a space you built, or a
	   plain array of shapes that is indexed again every step. */
	const ub_space *level;
	const ub_shape *level_shapes;
	int level_shape_count;

	ub_vec2 gravity;
	float units_per_meter;   /* 0 means 1. If a person is 60 pixels tall, use
	                            about 32. Everything you pass or get is in your
	                            units. Tolerances are tuned for things between
	                            0.1 and 10 metres */
	int substeps;            /* 0 means 4. More is stiffer and slower */
	int no_sleep;
	int no_continuous;       /* turn off tunnelling protection */
} ub_scene;

enum { /* ub_contact.flags */
	UB_TOUCHING = 1,
	UB_BEGAN    = 2,    /* was not touching last step */
	UB_ENDED    = 4,    /* was touching last step. Listed once, then gone */
	UB_IGNORE   = 8,    /* set this between ub_find_contacts and ub_solve */
	UB_TRIGGER  = 16    /* one side is a sensor */
};

typedef struct ub_contact_point {
	ub_vec2 at;
	float gap;               /* negative is overlap */
	float impulse;           /* how hard it pushed during the step */
	/* solver memory */
	float warm_normal, warm_tangent;
	ub_vec2 arm_a, arm_b;
	uint32_t id;
} ub_contact_point;

typedef struct ub_contact {
	uint64_t a, b;           /* b may be UB_LEVEL. a never is */
	uint32_t tag_a, tag_b;
	int shape_a, shape_b;    /* for the level, the index in your array. For a
	                            body: 0 its half_size or radius, 1 its shape,
	                            2 and up its parts in order */
	uint32_t flags;
	ub_vec2 normal;          /* from a towards b */
	int count;
	ub_contact_point points[2];
	float hit_speed;         /* how fast they came together, for sounds */
	float friction, bounce, belt, rolling; /* yours to change before solving */
	/* solver memory */
	float warm_roll;
	uint32_t state;
	int32_t body_a, body_b, item_a, item_b;
} ub_contact;

typedef enum ub_status {
	UB_OK = 0,
	UB_NEED_MEMORY,  /* nothing was changed. Grow to bytes_needed, keeping the
	                    contents, and call again */
	UB_BAD_INPUT     /* the scene makes no sense, such as a dt of 0. Nothing was
	                    changed. See problem */
} ub_status;

typedef struct ub_result {
	ub_status status;
	size_t bytes_needed;     /* what this step used, or needs */
	const char *problem;     /* in words. NULL if all is well */
	int skipped_bodies;      /* left out and not changed, because a value was not
	                            a number, a shape was broken or an id was taken.
	                            The rest carry on, and status is still UB_OK */
	uint64_t bad_body;       /* the first of them. problem says what is wrong */
	/* In your memory block, until the next call. */
	ub_contact *contacts;
	int contact_count;
	int awake_count;
	int skipped_joints;      /* one of their bodies was not there */
} ub_result;

/* Memory must be zeroed the first time and aligned like malloc. It holds no
   pointers between steps, so it can be moved, copied or saved. */
UB_API ub_result ub_step( void *memory, size_t bytes, const ub_scene *scene, float dt );

/* The same step in two halves. In between, look at contacts and set UB_IGNORE,
   friction and so on. A contact with count 0 is something a fast body may reach
   this step, and ignoring it counts too. You may change velocities in between,
   but do not add, remove or move bodies. */
UB_API ub_result ub_find_contacts( void *memory, size_t bytes, const ub_scene *scene, float dt );
UB_API ub_result ub_solve( void *memory, const ub_scene *scene );

/* A guess to start from. ub_step says exactly. */
UB_API size_t ub_memory_guess( int bodies, int joints );

/* The velocity that gets a kinematic body to a place in one step. Moving a
   platform by writing its position would teleport it out from under its riders. */
UB_API ub_vec2 ub_velocity_to( ub_vec2 from, ub_vec2 to, float dt );

#ifdef __cplusplus
}
#endif
#endif
