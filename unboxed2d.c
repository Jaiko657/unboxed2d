/* Unboxed2D. See unboxed2d.h.

   How a step works:
     gather     read your arrays into small local bodies, in metres
     remember   match them against the cache by id; wake whatever you changed
     pairs      find shapes that may touch this step, and work out where
     (you)      edit the contacts, if you called the two halves separately
     solve      Box2D's soft step solver, on the local bodies
     sweep      stop fast bodies at the first thing they would have hit
     scatter    write positions and velocities back to your arrays, once
   Nothing of yours is written before scatter, and scatter cannot fail. */

#include "unboxed2d.h"

#include <float.h>
#include <stdbool.h>

/* Everything used from the standard library. Define your own to replace any. If
   you replace all of a group, its header is not included. */
#if !defined( UB_SQRTF ) || !defined( UB_SINF ) || !defined( UB_COSF ) || !defined( UB_ATAN2F )
#include <math.h>
#endif
#if !defined( UB_MEMCPY ) || !defined( UB_MEMMOVE ) || !defined( UB_MEMSET ) || !defined( UB_MEMCMP )
#include <string.h>
#endif
#ifndef UB_SQRTF
#define UB_SQRTF( x ) sqrtf( x )
#endif
#ifndef UB_SINF
#define UB_SINF( x ) sinf( x )
#endif
#ifndef UB_COSF
#define UB_COSF( x ) cosf( x )
#endif
#ifndef UB_ATAN2F
#define UB_ATAN2F( y, x ) atan2f( y, x )
#endif
#ifndef UB_MEMCPY
#define UB_MEMCPY( to, from, bytes ) memcpy( to, from, bytes )
#endif
#ifndef UB_MEMMOVE
#define UB_MEMMOVE( to, from, bytes ) memmove( to, from, bytes )
#endif
#ifndef UB_MEMSET
#define UB_MEMSET( to, value, bytes ) memset( to, value, bytes )
#endif
#ifndef UB_MEMCMP
#define UB_MEMCMP( a, b, bytes ) memcmp( a, b, bytes )
#endif

#if defined( __GNUC__ ) || defined( __clang__ )
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wconversion"
#endif
#if defined( __GNUC__ ) && !defined( __clang__ )
/* Proxies are copied whole, including points past their count. */
#pragma GCC diagnostic ignored "-Wuninitialized"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
#include "box2d_math.inl"
#if defined( __GNUC__ ) || defined( __clang__ )
#pragma GCC diagnostic pop
#endif

#define SLOP B2_LINEAR_SLOP
#define MAX_SPEED 400.0f          /* metres per second */
#define PUSH_SPEED 3.0f           /* fastest that overlap is pushed apart */
#define BOUNCE_SPEED 1.0f         /* slower hits than this do not bounce */
#define SLEEP_SPEED 0.05f
#define TIME_TO_SLEEP 0.5f
#define CORE_FRACTION 0.25f
#define MAGIC 0x55423245u /* changes with the layout of what is kept */

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;

static b2Vec2 V( ub_vec2 v, float k ) { return ( b2Vec2 ){ v.x * k, v.y * k }; }
static ub_vec2 U( b2Vec2 v, float k ) { return ( ub_vec2 ){ v.x * k, v.y * k }; }
static b2Rot turn( float angle ) { return ( b2Rot ){ UB_COSF( angle ), UB_SINF( angle ) }; }
/* Looks at the bits, so that -ffast-math cannot remove it. */
static bool finite1( float x )
{
	u32 bits;
	UB_MEMCPY( &bits, &x, 4 );
	return ( bits & 0x7f800000u ) != 0x7f800000u;
}
static bool finite2( b2Vec2 v ) { return finite1( v.x ) && finite1( v.y ); }

static u32 hash_words( u32 h, const void *data, int words )
{
	const u8 *p = data;
	for ( int i = 0; i < words; ++i, p += 4 )
	{
		u32 w;
		UB_MEMCPY( &w, p, 4 );
		h = ( h ^ w ) * 0x9E3779B1u;
		h ^= h >> 15;
	}
	return h;
}

/* ================================================================== shapes */

ub_surface ub_surface_default( void )
{
	ub_surface s = { 0 };
	s.friction = 0.6f;
	s.density = 1.0f;
	return s;
}

static ub_shape blank_shape( int count, float radius )
{
	ub_shape s = { 0 };
	s.count = count;
	s.radius = radius;
	s.surface = ub_surface_default();
	return s;
}

ub_shape ub_circle( ub_vec2 center, float radius )
{
	ub_shape s = blank_shape( 1, radius );
	s.points[0] = center;
	return s;
}

ub_shape ub_capsule( ub_vec2 a, ub_vec2 b, float radius )
{
	ub_shape s = blank_shape( 2, radius );
	s.points[0] = a;
	s.points[1] = b;
	return s;
}

ub_shape ub_line( ub_vec2 a, ub_vec2 b ) { return ub_capsule( a, b, 0 ); }

ub_shape ub_box_turned( ub_vec2 c, ub_vec2 h, float angle )
{
	ub_shape s = blank_shape( 4, 0 );
	b2Transform xf = { { c.x, c.y }, turn( angle ) };
	b2Vec2 p[4] = { { -h.x, -h.y }, { h.x, -h.y }, { h.x, h.y }, { -h.x, h.y } };
	for ( int i = 0; i < 4; ++i ) s.points[i] = U( b2TransformPoint( xf, p[i] ), 1 );
	return s;
}

ub_shape ub_box( ub_vec2 c, ub_vec2 h )
{
	ub_shape s = blank_shape( 4, 0 );
	s.points[0] = ( ub_vec2 ){ c.x - h.x, c.y - h.y };
	s.points[1] = ( ub_vec2 ){ c.x + h.x, c.y - h.y };
	s.points[2] = ( ub_vec2 ){ c.x + h.x, c.y + h.y };
	s.points[3] = ( ub_vec2 ){ c.x - h.x, c.y + h.y };
	return s;
}

ub_shape ub_polygon( const ub_vec2 *points, int count )
{
	ub_shape s = blank_shape( 0, 0 );
	if ( count < 3 || count > UB_MAX_POINTS ) return s;
	b2Vec2 p[UB_MAX_POINTS];
	for ( int i = 0; i < count; ++i ) p[i] = V( points[i], 1 );
	b2Hull hull = b2ComputeHull( p, count );
	s.count = hull.count;
	for ( int i = 0; i < hull.count; ++i ) s.points[i] = U( hull.points[i], 1 );
	return s;
}

int ub_chain( ub_shape *out, const ub_vec2 *p, int count, int loop )
{
	if ( count < 2 ) return 0;
	int n = loop ? count : count - 1;
	for ( int i = 0; i < n; ++i )
	{
		ub_vec2 a = p[i], b = p[( i + 1 ) % count];
		ub_shape s = ub_line( a, b );
		s.surface.flags = UB_CHAIN;
		/* The neighbours' far ends. An open end continues straight on. */
		s.points[2] = i > 0 || loop ? p[( i + count - 1 ) % count] : ( ub_vec2 ){ 2 * a.x - b.x, 2 * a.y - b.y };
		s.points[3] = i + 1 < n || loop ? p[( i + 2 ) % count] : ( ub_vec2 ){ 2 * b.x - a.x, 2 * b.y - a.y };
		out[i] = s;
	}
	return n;
}

/* A shape ready for use: metres, normals worked out, zeroes filled in. */
typedef struct item
{
	b2Polygon hull;     /* count 1 and 2 only use vertices and radius */
	b2Vec2 ghost[2];    /* chains */
	b2AABB box;
	ub_surface surface;
	float min_extent;   /* how far the middle is from the nearest side */
	u64 name;
	int body, shape;
} item;

static bool chained( const item *it ) { return ( it->surface.flags & UB_CHAIN ) != 0; }
static bool sensor( const item *it ) { return ( it->surface.flags & UB_SENSOR ) != 0; }
static bool one_way_pair( const item *it ) { return it->surface.one_way.x != 0 || it->surface.one_way.y != 0; }

static bool make_item( item *it, const ub_shape *shape, float to_m )
{
	UB_MEMSET( it, 0, sizeof *it );
	int n = shape->count;
	if ( n < 1 || n > UB_MAX_POINTS || !( shape->radius >= 0 ) ) return false;
	b2Vec2 p[UB_MAX_POINTS];
	for ( int i = 0; i < n; ++i )
	{
		p[i] = V( shape->points[i], to_m );
		if ( !finite2( p[i] ) ) return false;
	}
	float radius = shape->radius * to_m;

	if ( n == 2 && b2DistanceSquared( p[0], p[1] ) < SLOP * SLOP ) n = 1;
	if ( n >= 3 )
	{
		float area = 0;
		for ( int i = 0; i < n; ++i ) area += b2Cross( b2Sub( p[i], p[0] ), b2Sub( p[( i + 1 ) % n], p[0] ) );
		if ( area < 0 )
			for ( int i = 0; i < n / 2; ++i )
			{
				b2Vec2 t = p[i];
				p[i] = p[n - 1 - i];
				p[n - 1 - i] = t;
			}
		bool convex = true;
		for ( int i = 0; i < n; ++i )
		{
			b2Vec2 e = b2Sub( p[( i + 1 ) % n], p[i] ), f = b2Sub( p[( i + 2 ) % n], p[( i + 1 ) % n] );
			if ( !( b2Cross( e, f ) > 0 ) || b2LengthSquared( e ) < 1e-8f ) convex = false;
		}
		b2Hull hull = { { { 0 } }, n };
		UB_MEMCPY( hull.points, p, sizeof p[0] * (size_t)n );
		if ( !convex ) hull = b2ComputeHull( p, n );
		if ( hull.count < 3 ) return false;
		it->hull = b2MakePolygon( &hull, radius );
		float extent = FLT_MAX;
		for ( int i = 0; i < hull.count; ++i )
			extent = b2MinFloat( extent, b2Dot( it->hull.normals[i], b2Sub( it->hull.vertices[i], it->hull.centroid ) ) );
		it->min_extent = extent + radius;
	}
	else
	{
		if ( n == 1 && radius <= 0 ) return false;
		it->hull.count = n;
		it->hull.radius = radius;
		it->hull.vertices[0] = p[0];
		it->hull.vertices[1] = n == 2 ? p[1] : p[0];
		it->hull.centroid = b2Lerp( it->hull.vertices[0], it->hull.vertices[1], 0.5f );
		it->min_extent = radius;
	}
	it->surface = shape->surface;
	it->surface.belt *= to_m;
	if ( it->surface.layer == 0 ) it->surface.layer = 1;
	if ( it->surface.hits == 0 ) it->surface.hits = ~0u;
	if ( n == 2 && chained( it ) )
	{
		it->ghost[0] = V( shape->points[2], to_m );
		it->ghost[1] = V( shape->points[3], to_m );
	}
	else it->surface.flags &= ~(u32)UB_CHAIN;
	if ( one_way_pair( it ) )
	{
		b2Vec2 w = b2Normalize( V( it->surface.one_way, 1 ) );
		it->surface.one_way = U( w, 1 );
	}
	return true;
}

static b2MassData item_mass( const item *it )
{
	const b2Polygon *h = &it->hull;
	float density = b2MaxFloat( it->surface.density, 0 );
	b2MassData none = { 0 };
	if ( density == 0 || sensor( it ) ) return none;
	if ( h->count == 1 ) return b2ComputeCircleMass( &( b2Circle ){ h->vertices[0], h->radius }, density );
	if ( h->count == 2 )
	{
		if ( h->radius <= 0 ) return none;
		return b2ComputeCapsuleMass( &( b2Capsule ){ h->vertices[0], h->vertices[1], h->radius }, density );
	}
	return b2ComputePolygonMass( h, density );
}

static float item_reach( const item *it, b2Vec2 from )
{
	float d = 0;
	for ( int i = 0; i < it->hull.count; ++i ) d = b2MaxFloat( d, b2DistanceSquared( it->hull.vertices[i], from ) );
	return UB_SQRTF( d ) + it->hull.radius;
}

static b2AABB hull_box( const b2Polygon *h, b2Transform xf )
{
	b2Vec2 lo = b2TransformPoint( xf, h->vertices[0] ), hi = lo;
	for ( int i = 1; i < h->count; ++i )
	{
		b2Vec2 p = b2TransformPoint( xf, h->vertices[i] );
		lo = b2Min( lo, p );
		hi = b2Max( hi, p );
	}
	b2Vec2 r = { h->radius, h->radius };
	return ( b2AABB ){ b2Sub( lo, r ), b2Add( hi, r ) };
}

static b2AABB fatten( b2AABB b, float m )
{
	return ( b2AABB ){ { b.lowerBound.x - m, b.lowerBound.y - m }, { b.upperBound.x + m, b.upperBound.y + m } };
}

/* A shape placed in the world. */
static item place( const item *it, b2Transform xf )
{
	item w = *it;
	int n = it->hull.count;
	for ( int i = 0; i < b2MaxInt( n, 2 ); ++i )
	{
		w.hull.vertices[i] = b2TransformPoint( xf, it->hull.vertices[i] );
		w.hull.normals[i] = b2RotateVector( xf.q, it->hull.normals[i] );
	}
	w.hull.centroid = b2TransformPoint( xf, it->hull.centroid );
	w.ghost[0] = b2TransformPoint( xf, it->ghost[0] );
	w.ghost[1] = b2TransformPoint( xf, it->ghost[1] );
	w.surface.one_way = U( b2RotateVector( xf.q, V( it->surface.one_way, 1 ) ), 1 );
	w.box = hull_box( &w.hull, b2Transform_identity );
	return w;
}

static b2ShapeProxy proxy_of( const b2Polygon *h ) { return b2MakeProxy( h->vertices, h->count, h->radius ); }

/* Points and normal in A's frame. */
static b2LocalManifold collide_ordered( const item *a, const item *b, b2Transform xf )
{
	const b2Polygon *ha = &a->hull, *hb = &b->hull;
	b2LocalManifold none = { 0 };
	if ( chained( a ) )
	{
		b2ChainSegment s = { a->ghost[0], { ha->vertices[0], ha->vertices[1] }, a->ghost[1], 0 };
		if ( chained( b ) ) return none;
		if ( hb->count == 1 )
			return b2CollideChainSegmentAndCircle( &s, &( b2Circle ){ hb->vertices[0], hb->radius }, xf );
		b2SimplexCache cache = { 0 };
		if ( hb->count == 2 )
		{
			b2Polygon c = b2MakeCapsule( hb->vertices[0], hb->vertices[1], hb->radius );
			return b2CollideChainSegmentAndPolygon( &s, &c, xf, &cache );
		}
		return b2CollideChainSegmentAndPolygon( &s, hb, xf, &cache );
	}
	if ( hb->count == 1 )
	{
		b2Circle c = { hb->vertices[0], hb->radius };
		if ( ha->count == 1 ) return b2CollideCircles( &( b2Circle ){ ha->vertices[0], ha->radius }, &c, xf );
		if ( ha->count == 2 )
			return b2CollideCapsuleAndCircle( &( b2Capsule ){ ha->vertices[0], ha->vertices[1], ha->radius }, &c, xf );
		return b2CollidePolygonAndCircle( ha, &c, xf );
	}
	if ( hb->count == 2 )
	{
		if ( ha->count == 2 )
		{
			if ( ha->radius + hb->radius <= 0 ) return none;
			return b2CollideCapsules( &( b2Capsule ){ ha->vertices[0], ha->vertices[1], ha->radius },
			                          &( b2Capsule ){ hb->vertices[0], hb->vertices[1], hb->radius }, xf );
		}
		b2Polygon c = b2MakeCapsule( hb->vertices[0], hb->vertices[1], hb->radius );
		return b2CollidePolygons( ha, &c, xf );
	}
	return b2CollidePolygons( ha, hb, xf );
}

typedef struct touch
{
	b2Vec2 normal;      /* world, a to b */
	int count;
	b2Vec2 point[2];    /* world directions, relative to a's origin */
	float gap[2];
	u32 id[2];
} touch;

static touch collide_shapes( const item *a, b2Transform xa, const item *b, b2Transform xb )
{
	touch t;
	UB_MEMSET( &t, 0, sizeof t );
	/* Box2D has one function per pair of shape types, in a fixed order. */
	bool swap = !chained( a ) && ( chained( b ) || b->hull.count > a->hull.count );
	if ( a->hull.count >= 3 && b->hull.count >= 3 ) swap = false;
	if ( swap )
	{
		const item *i = a;
		a = b;
		b = i;
		b2Transform x = xa;
		xa = xb;
		xb = x;
	}
	b2LocalManifold m = collide_ordered( a, b, b2InvMulTransforms( xa, xb ) );
	t.count = m.pointCount;
	t.normal = b2RotateVector( xa.q, m.normal );
	b2Vec2 shift = swap ? b2Sub( xa.p, xb.p ) : b2Vec2_zero;
	for ( int i = 0; i < m.pointCount; ++i )
	{
		t.point[i] = b2Add( b2RotateVector( xa.q, m.points[i].point ), shift );
		t.gap[i] = m.points[i].separation;
		t.id[i] = m.points[i].id;
	}
	if ( swap ) t.normal = b2Neg( t.normal );
	return t;
}

static b2DistanceOutput distance_between( const b2Polygon *a, b2Transform xa, const b2Polygon *b, b2Transform xb )
{
	b2DistanceInput in = { proxy_of( a ), proxy_of( b ), b2InvMulTransforms( xa, xb ), true };
	b2SimplexCache cache = { 0 };
	return b2ComputeShapeDistance( &in, &cache, NULL, 0 );
}

ub_touch ub_collide( const ub_shape *a, ub_pose pa, const ub_shape *b, ub_pose pb )
{
	ub_touch out = { 0 };
	item ia, ib;
	if ( !make_item( &ia, a, 1 ) || !make_item( &ib, b, 1 ) ) return out;
	b2Transform xa = { V( pa.at, 1 ), turn( pa.angle ) }, xb = { V( pb.at, 1 ), turn( pb.angle ) };
	touch t = collide_shapes( &ia, xa, &ib, xb );
	out.count = t.count;
	out.normal = U( t.normal, 1 );
	for ( int i = 0; i < t.count; ++i )
	{
		out.points[i] = U( b2Add( xa.p, t.point[i] ), 1 );
		out.gaps[i] = t.gap[i];
	}
	return out;
}

float ub_distance( const ub_shape *a, ub_pose pa, const ub_shape *b, ub_pose pb, ub_vec2 *point_a, ub_vec2 *point_b )
{
	item ia, ib;
	if ( !make_item( &ia, a, 1 ) || !make_item( &ib, b, 1 ) ) return FLT_MAX;
	b2Transform xa = { V( pa.at, 1 ), turn( pa.angle ) }, xb = { V( pb.at, 1 ), turn( pb.angle ) };
	b2DistanceOutput d = distance_between( &ia.hull, xa, &ib.hull, xb );
	if ( point_a ) *point_a = U( b2TransformPoint( xa, d.pointA ), 1 );
	if ( point_b ) *point_b = U( b2TransformPoint( xa, d.pointB ), 1 );
	return d.distance;
}

typedef struct mass_sum { float mass, inertia; b2Vec2 center; } mass_sum;

static mass_sum sum_mass( const item *items, int count )
{
	mass_sum s = { 0 };
	float about_origin = 0;
	for ( int i = 0; i < count; ++i )
	{
		b2MassData m = item_mass( items + i );
		s.mass += m.mass;
		s.center = b2MulAdd( s.center, m.mass, m.center );
		about_origin += m.rotationalInertia + m.mass * b2LengthSquared( m.center );
	}
	if ( s.mass > 0 )
	{
		s.center = b2MulSV( 1 / s.mass, s.center );
		s.inertia = b2MaxFloat( about_origin - s.mass * b2LengthSquared( s.center ), 0 );
	}
	return s;
}

ub_mass_info ub_mass( const ub_shape *shapes, int count, float units_per_meter )
{
	float upm = units_per_meter > 0 ? units_per_meter : 1;
	ub_mass_info out = { 0 };
	b2Vec2 c = { 0 };
	float about_origin = 0;
	for ( int i = 0; i < count; ++i )
	{
		item it;
		if ( !make_item( &it, shapes + i, 1 / upm ) ) continue;
		b2MassData m = item_mass( &it );
		out.mass += m.mass;
		c = b2MulAdd( c, m.mass, m.center );
		about_origin += m.rotationalInertia + m.mass * b2LengthSquared( m.center );
	}
	if ( out.mass > 0 )
	{
		c = b2MulSV( 1 / out.mass, c );
		out.inertia = ( about_origin - out.mass * b2LengthSquared( c ) ) * upm * upm;
		out.center = U( c, upm );
	}
	return out;
}

/* ==================================================================== tree */

/* A plain bounding box tree, built from scratch in one go. A child is always
   later in the array than its parent, and siblings are next to each other. */
typedef struct node { b2AABB box; int child; int item; } node;

#define TREE_STACK 64

typedef struct builder { node *nodes; int *order; const b2AABB *boxes; int box_stride; int used; } builder;

static const b2AABB *box_at( const builder *b, int i )
{
	return (const b2AABB *)( (const char *)b->boxes + (size_t)i * (size_t)b->box_stride );
}

static float box_key( const builder *b, int i, int axis )
{
	const b2AABB *x = box_at( b, i );
	return axis ? x->lowerBound.y + x->upperBound.y : x->lowerBound.x + x->upperBound.x;
}

static void build_node( builder *b, int at, int first, int count )
{
	node *n = b->nodes + at;
	n->box = *box_at( b, b->order[first] );
	if ( count == 1 )
	{
		n->child = -1;
		n->item = b->order[first];
		return;
	}
	b2AABB centers = { { FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX } };
	for ( int i = first; i < first + count; ++i )
	{
		int o = b->order[i];
		n->box = b2AABB_Union( n->box, *box_at( b, o ) );
		b2Vec2 c = { box_key( b, o, 0 ), box_key( b, o, 1 ) };
		centers.lowerBound = b2Min( centers.lowerBound, c );
		centers.upperBound = b2Max( centers.upperBound, c );
	}
	/* Split at the median along the longer side, so depth is log2(count). */
	b2Vec2 size = b2Sub( centers.upperBound, centers.lowerBound );
	int axis = size.y > size.x, k = first + count / 2, lo = first, hi = first + count - 1;
	while ( lo < hi )
	{
		float pivot = box_key( b, b->order[( lo + hi ) / 2], axis );
		int i = lo, j = hi;
		while ( i <= j )
		{
			while ( box_key( b, b->order[i], axis ) < pivot ) ++i;
			while ( box_key( b, b->order[j], axis ) > pivot ) --j;
			if ( i <= j )
			{
				int t = b->order[i];
				b->order[i++] = b->order[j];
				b->order[j--] = t;
			}
		}
		if ( k <= j ) hi = j;
		else if ( k >= i ) lo = i;
		else break;
	}
	int child = b->used;
	b->used += 2;
	n->child = child;
	n->item = -1;
	build_node( b, child, first, k - first );
	build_node( b, child + 1, k, first + count - k );
}

static int build_tree( node *nodes, int *order, const b2AABB *boxes, int box_stride, int count )
{
	if ( count == 0 ) return 0;
	builder b = { nodes, order, boxes, box_stride, 1 };
	for ( int i = 0; i < count; ++i ) order[i] = i;
	build_node( &b, 0, 0, count );
	return b.used;
}

typedef struct walk { const node *nodes; b2AABB box; int stack[TREE_STACK]; int depth; } walk;

static void walk_begin( walk *w, const node *nodes, int count, b2AABB box )
{
	w->nodes = nodes;
	w->box = box;
	w->depth = 0;
	if ( count > 0 ) w->stack[w->depth++] = 0;
}

static int walk_next( walk *w )
{
	while ( w->depth > 0 )
	{
		const node *n = w->nodes + w->stack[--w->depth];
		if ( !b2AABB_Overlaps( n->box, w->box ) ) continue;
		if ( n->child < 0 ) return n->item;
		w->stack[w->depth++] = n->child + 1;
		w->stack[w->depth++] = n->child;
	}
	return -1;
}

/* =================================================================== arena */

typedef struct arena { char *base; size_t used, size; bool full; } arena;

/* Keeps counting after it runs out, so the caller can be told how much. */
static void *take( arena *a, size_t bytes )
{
	bytes = ( bytes + 15 ) & ~(size_t)15;
	size_t at = a->used;
	a->used += bytes;
	if ( a->used > a->size )
	{
		a->full = true;
		return NULL;
	}
	return a->base + at;
}

#define TAKE( arena, type, count ) ( (type *)take( arena, sizeof( type ) * (size_t)( count ) ) )

/* ================================================================== spaces */

size_t ub_space_bytes( int count )
{
	size_t n = (size_t)( count > 0 ? count : 1 );
	return n * ( sizeof( item ) + 2 * sizeof( node ) + sizeof( int ) ) + 64;
}

static u32 stamp_shape( u32 h, const ub_shape *s )
{
	int n = s->count < 0 ? 0 : s->count > UB_MAX_POINTS ? UB_MAX_POINTS : s->count;
	if ( s->surface.flags & UB_CHAIN ) n = 4;
	h = hash_words( h, s->points, 2 * n );
	h = hash_words( h, &s->count, 2 );
	return hash_words( h, &s->surface, (int)( sizeof( ub_surface ) / 4 ) );
}

static bool space_finish( ub_space *space, arena *a, float upm, u32 stamp )
{
	int n = space->item_count;
	item *items = space->items;
	node *nodes = TAKE( a, node, 2 * n + 1 );
	int *order = TAKE( a, int, n + 1 );
	if ( a->full ) return false;
	space->nodes = nodes;
	space->node_count = build_tree( nodes, order, &items[0].box, sizeof( item ), n );
	space->units_per_meter = upm;
	space->stamp = stamp;
	return true;
}

static bool space_from_shapes( ub_space *space, arena *a, const ub_shape *shapes, int count, float upm )
{
	UB_MEMSET( space, 0, sizeof *space );
	item *items = TAKE( a, item, count );
	if ( a->full ) return false;
	u32 stamp = 1;
	int n = 0;
	for ( int i = 0; i < count; ++i )
	{
		stamp = stamp_shape( stamp, shapes + i );
		item *it = items + n;
		if ( !make_item( it, shapes + i, 1 / upm ) ) continue;
		it->name = UB_LEVEL;
		it->shape = i;
		it->box = hull_box( &it->hull, b2Transform_identity );
		++n;
	}
	space->items = items;
	space->item_count = n;
	return space_finish( space, a, upm, stamp );
}

/* Callers of these may hand us any address, so align it first. */
static arena arena_over( void *memory, size_t bytes )
{
	size_t skip = ( 16 - ( (uintptr_t)memory & 15 ) ) & 15;
	arena a = { (char *)memory + skip, 0, bytes > skip ? bytes - skip : 0, false };
	return a;
}

int ub_space_build( ub_space *space, void *memory, size_t bytes, const ub_shape *shapes, int count, float upm )
{
	arena a = arena_over( memory, bytes );
	return space_from_shapes( space, &a, shapes, count, upm > 0 ? upm : 1 );
}

static bool layers_meet( const ub_surface *a, const ub_surface *b )
{
	return ( a->layer & b->hits ) != 0 && ( b->layer & a->hits ) != 0;
}

static bool wanted( const item *it, const ub_filter *f )
{
	if ( sensor( it ) && !( f && f->sensors ) ) return false;
	if ( !f ) return true;
	if ( f->drop && one_way_pair( it ) ) return false;
	u32 layer = f->layer ? f->layer : 1, hits = f->hits ? f->hits : ~0u;
	if ( ( it->surface.layer & hits ) == 0 || ( layer & it->surface.hits ) == 0 ) return false;
	for ( int i = 0; i < f->ignore_count; ++i )
		if ( f->ignore[i] == it->name ) return false;
	return true;
}

static float top_along( const b2Polygon *h, b2Transform xf, b2Vec2 n )
{
	b2Vec2 local = b2InvRotateVector( xf.q, n );
	float d = -FLT_MAX;
	for ( int i = 0; i < h->count; ++i ) d = b2MaxFloat( d, b2Dot( h->vertices[i], local ) );
	return d + h->radius + b2Dot( xf.p, n );
}

/* How far something has sunk below a one-way surface's solid side. */
static float one_way_depth( const item *surface, b2Transform xs, const b2Polygon *other, b2Transform xo, b2Vec2 up )
{
	return top_along( &surface->hull, xs, up ) + top_along( other, xo, b2Neg( up ) );
}

static ub_hit hit_on( const item *it )
{
	ub_hit h = { 0 };
	h.body = it->name;
	h.shape = it->shape;
	h.tag = it->surface.tag;
	return h;
}

int ub_overlap( const ub_space *space, const ub_shape *shape, ub_pose pose, const ub_filter *filter, ub_hit *hits, int max )
{
	int found = 0;
	for ( const ub_space *s = space; s; s = s->next )
	{
		float upm = s->units_per_meter;
		item me;
		if ( !make_item( &me, shape, 1 / upm ) ) return 0;
		me = place( &me, ( b2Transform ){ V( pose.at, 1 / upm ), turn( pose.angle ) } );
		const item *items = s->items;
		walk w;
		walk_begin( &w, s->nodes, s->node_count, me.box );
		for ( int i; ( i = walk_next( &w ) ) >= 0; )
		{
			const item *it = items + i;
			if ( !wanted( it, filter ) ) continue;
			b2DistanceOutput d = distance_between( &it->hull, b2Transform_identity, &me.hull, b2Transform_identity );
			if ( d.distance > 0 ) continue;
			if ( found < max )
			{
				ub_hit h = hit_on( it );
				h.point = U( d.pointA, upm );
				h.normal = U( d.normal, 1 );
				hits[found] = h;
			}
			++found;
		}
	}
	return found;
}

int ub_nearest( const ub_space *space, ub_vec2 point, float range, const ub_filter *filter, ub_hit *hit )
{
	bool found = false;
	float best = range;
	for ( const ub_space *s = space; s; s = s->next )
	{
		float upm = s->units_per_meter;
		const item *items = s->items;
		b2Polygon me = { 0 };
		me.count = 1;
		me.vertices[0] = V( point, 1 / upm );
		b2AABB box = { me.vertices[0], me.vertices[0] };
		walk w;
		walk_begin( &w, s->nodes, s->node_count, fatten( box, best / upm ) );
		for ( int i; ( i = walk_next( &w ) ) >= 0; )
		{
			const item *it = items + i;
			if ( !wanted( it, filter ) ) continue;
			b2DistanceOutput d = distance_between( &it->hull, b2Transform_identity, &me, b2Transform_identity );
			if ( d.distance * upm > best || ( found && d.distance * upm == best ) ) continue;
			best = d.distance * upm;
			found = true;
			w.box = fatten( box, d.distance );
			if ( hit )
			{
				*hit = hit_on( it );
				hit->point = U( d.pointA, upm );
				hit->normal = U( d.normal, 1 );
				hit->distance = best;
			}
		}
	}
	return found;
}

static b2CastOutput ray_item( const item *it, b2Vec2 from, b2Vec2 motion, float limit )
{
	const b2Polygon *h = &it->hull;
	b2RayCastInput in = { from, motion, limit };
	if ( h->count == 1 ) return b2CastRayCircle( &( b2Circle ){ h->vertices[0], h->radius }, &in );
	if ( h->count == 2 && h->radius > 0 )
		return b2CastRayCapsule( &( b2Capsule ){ h->vertices[0], h->vertices[1], h->radius }, &in );
	if ( h->count == 2 ) return b2CastRaySegment( &( b2Segment ){ h->vertices[0], h->vertices[1] }, &in, chained( it ) );
	return b2CastRayPolygon( h, &in );
}

/* Shared by rays (me is NULL) and shape casts. Everything in metres. */
static bool sweep_space( const ub_space *s, const item *me, b2Vec2 from, b2Vec2 motion, const ub_filter *filter,
                         float *limit, ub_hit *hit )
{
	const item *items = s->items;
	float upm = s->units_per_meter;
	bool found = false;
	b2Vec2 end = b2MulAdd( from, *limit, motion );
	b2AABB box = me ? me->box : ( b2AABB ){ from, from };
	b2AABB swept = { b2Min( box.lowerBound, b2Add( box.lowerBound, b2Sub( end, from ) ) ),
	                 b2Max( box.upperBound, b2Add( box.upperBound, b2Sub( end, from ) ) ) };
	walk w;
	walk_begin( &w, s->nodes, s->node_count, fatten( swept, 2 * SLOP ) );
	for ( int i; ( i = walk_next( &w ) ) >= 0; )
	{
		const item *it = items + i;
		if ( !wanted( it, filter ) ) continue;
		if ( one_way_pair( it ) )
		{
			b2Vec2 up = V( it->surface.one_way, 1 );
			b2Polygon point = { 0 };
			point.count = 1;
			point.vertices[0] = from;
			if ( b2Dot( motion, up ) >= 0 ) continue;
			if ( one_way_depth( it, b2Transform_identity, me ? &me->hull : &point, b2Transform_identity, up ) > 2 * SLOP ) continue;
		}
		b2CastOutput out;
		if ( me )
		{
			if ( chained( it ) )
			{
				b2Vec2 e = b2Sub( it->hull.vertices[1], it->hull.vertices[0] );
				if ( b2Cross( b2Sub( me->hull.centroid, it->hull.vertices[0] ), e ) < 0 ) continue;
			}
			b2ShapeCastPairInput in = { proxy_of( &it->hull ), proxy_of( &me->hull ), b2Transform_identity, motion, *limit, false };
			out = b2CastShape( &in );
			if ( out.hit && out.fraction == 0 )
			{
				/* Already touching. That only stops us if we are pressing in. */
				b2DistanceOutput d = distance_between( &it->hull, b2Transform_identity, &me->hull, b2Transform_identity );
				touch t = collide_shapes( it, b2Transform_identity, me, b2Transform_identity );
				out.normal = t.count > 0 ? t.normal : d.normal;
				if ( b2Dot( motion, out.normal ) >= 0 && out.normal.x * out.normal.x + out.normal.y * out.normal.y > 0 ) continue;
				out.point = d.pointA;
			}
		}
		else out = ray_item( it, from, motion, *limit );
		if ( !out.hit || out.fraction > *limit || ( found && out.fraction == *limit ) ) continue;
		*limit = out.fraction;
		found = true;
		if ( hit )
		{
			*hit = hit_on( it );
			hit->point = U( out.point, upm );
			hit->normal = U( out.normal, 1 );
			hit->fraction = out.fraction;
			hit->distance = out.fraction * b2Length( motion ) * upm;
		}
	}
	return found;
}

int ub_ray( const ub_space *space, ub_vec2 from, ub_vec2 to, const ub_filter *filter, ub_hit *hit )
{
	float limit = 1;
	bool found = false;
	for ( const ub_space *s = space; s; s = s->next )
	{
		b2Vec2 a = V( from, 1 / s->units_per_meter ), b = V( to, 1 / s->units_per_meter );
		found |= sweep_space( s, NULL, a, b2Sub( b, a ), filter, &limit, hit );
	}
	return found;
}

int ub_cast( const ub_space *space, const ub_shape *shape, ub_pose pose, ub_vec2 motion, const ub_filter *filter, ub_hit *hit )
{
	float limit = 1;
	bool found = false;
	for ( const ub_space *s = space; s; s = s->next )
	{
		float k = 1 / s->units_per_meter;
		item me;
		if ( !make_item( &me, shape, k ) ) return 0;
		me = place( &me, ( b2Transform ){ V( pose.at, k ), turn( pose.angle ) } );
		found |= sweep_space( s, &me, V( pose.at, k ), V( motion, k ), filter, &limit, hit );
	}
	return found;
}

/* Push a shape out of anything it overlaps. Metres. */
static b2Vec2 push_out( const ub_space *space, const item *me, b2Vec2 at, b2Rot q, const ub_filter *filter )
{
	for ( int round = 0; round < 4; ++round )
	{
		bool moved = false;
		for ( const ub_space *s = space; s; s = s->next )
		{
			const item *items = s->items;
			b2Transform xf = { at, q };
			walk w;
			walk_begin( &w, s->nodes, s->node_count, hull_box( &me->hull, xf ) );
			for ( int i; ( i = walk_next( &w ) ) >= 0; )
			{
				const item *it = items + i;
				if ( !wanted( it, filter ) ) continue;
				xf.p = at;
				if ( one_way_pair( it ) &&
				     one_way_depth( it, b2Transform_identity, &me->hull, xf, V( it->surface.one_way, 1 ) ) > 2 * SLOP )
					continue;
				touch t = collide_shapes( it, b2Transform_identity, me, xf );
				float gap = 0;
				for ( int k = 0; k < t.count; ++k ) gap = b2MinFloat( gap, t.gap[k] );
				if ( gap >= -0.5f * SLOP ) continue;
				at = b2MulAdd( at, -gap, t.normal );
				moved = true;
			}
		}
		if ( !moved ) break;
	}
	return at;
}

ub_slide_result ub_slide( const ub_space *space, const ub_shape *shape, ub_pose pose, ub_vec2 velocity, float dt, const ub_filter *filter )
{
	ub_slide_result r = { 0 };
	r.position = pose.at;
	r.velocity = velocity;
	if ( !space ) return r;
	float upm = space->units_per_meter, k = 1 / upm;
	item local;
	if ( !make_item( &local, shape, k ) ) return r;
	b2Rot q = turn( pose.angle );
	b2Vec2 start = V( pose.at, k ), v = V( velocity, k ), left = b2MulSV( dt, v );
	b2Vec2 at = push_out( space, &local, start, q, filter );
	b2Vec2 walls[4];
	int wall_count = 0;
	for ( int round = 0; round < 4 && b2LengthSquared( left ) > 0; ++round )
	{
		item me = place( &local, ( b2Transform ){ at, q } );
		ub_hit hit = { 0 };
		float limit = 1;
		bool found = false;
		for ( const ub_space *s = space; s; s = s->next ) found |= sweep_space( s, &me, at, left, filter, &limit, &hit );
		if ( !found )
		{
			at = b2Add( at, left );
			break;
		}
		b2Vec2 n = V( hit.normal, 1 );
		at = b2MulAdd( at, limit, left );
		left = b2MulSV( 1 - limit, left );
		if ( r.hit_count < 4 ) r.hits[r.hit_count++] = hit;
		if ( b2LengthSquared( n ) == 0 ) break; /* deep inside something */
		walls[wall_count++] = n;
		/* Remove what goes into this wall. If that runs into an earlier one we
		   are in a corner, and stay. */
		left = b2MulSub( left, b2MinFloat( b2Dot( left, n ), 0 ), n );
		v = b2MulSub( v, b2MinFloat( b2Dot( v, n ), 0 ), n );
		for ( int i = 0; i + 1 < wall_count; ++i )
		{
			if ( b2Dot( left, walls[i] ) < -1e-6f ) left = b2Vec2_zero;
			if ( b2Dot( v, walls[i] ) < -1e-6f ) v = b2Vec2_zero;
		}
	}
	/* Add the difference, so that not moving leaves your numbers untouched. */
	r.position.x += ( at.x - start.x ) * upm;
	r.position.y += ( at.y - start.y ) * upm;
	r.velocity = U( v, upm );
	return r;
}

/* ================================================================== bodies */

typedef struct mover
{
	u64 name;
	int index;               /* in the caller's arrays */
	u32 flags;
	bool moves;              /* dynamic: contacts can push it */
	bool active;             /* takes part this step: awake, or moved by hand */
	bool changed;            /* the caller touched it since we last wrote it */
	bool toi;                /* was stopped early by the sweep last step */
	bool sweep;              /* near a one-way surface, so always sweep */
	bool queried;
	b2Transform xf;
	b2Vec2 center, local_center;
	float inv_mass, inv_inertia;
	b2Vec2 force;
	float torque, gravity_scale, drag, spin_drag;
	float step_up;
	bool grounded;           /* something was holding it up last step */
	bool placed;             /* the caller moved it since */
	float min_extent, max_extent;
	int first_item, item_count;
	u32 hash;
	float sleep_time;
	u32 island;              /* non-zero: asleep, together with others of this number */
	int parent;              /* union-find */
	float in_pos[2], in_vel[2], in_angle, in_spin;  /* exactly what was read */
	b2AABB reach;            /* where we expected it could get to */
} mover;

/* The part the solver touches, as in Box2D. */
typedef struct velocities { b2Vec2 v; float w; float pad; b2Vec2 dp; b2Rot dq; } velocities;

static const void *stream_at( ub_stream s, int i ) { return (const char *)s.at + (ptrdiff_t)i * s.stride; }

static float load( const void *p )
{
	ub_real x;
	UB_MEMCPY( &x, p, sizeof x );
#ifdef UB_DOUBLE
	if ( x > FLT_MAX || x < -FLT_MAX ) /* converting it is undefined */
	{
		const u32 infinity = 0x7f800000u;
		float f;
		UB_MEMCPY( &f, &infinity, 4 );
		return f;
	}
#endif
	return (float)x;
}

static void store( void *p, float value )
{
	ub_real x = value;
	UB_MEMCPY( p, &x, sizeof x );
}

static void read2( ub_stream s, int i, float out[2] )
{
	const char *x = stream_at( s, i );
	out[0] = load( x );
	out[1] = load( s.y ? (const char *)s.y + (ptrdiff_t)i * s.stride : x + sizeof( ub_real ) );
}

static void write2( ub_stream s, int i, float x, float y )
{
	char *p = (char *)s.at + (ptrdiff_t)i * s.stride;
	store( p, x );
	store( s.y ? (char *)s.y + (ptrdiff_t)i * s.stride : p + sizeof( ub_real ), y );
}

static float read1( ub_stream s, int i, float otherwise ) { return s.at ? load( stream_at( s, i ) ) : otherwise; }

static u32 read_u32( ub_stream s, int i, u32 otherwise )
{
	if ( s.at ) UB_MEMCPY( &otherwise, stream_at( s, i ), 4 );
	return otherwise;
}

static void write1( ub_stream s, int i, float x ) { store( (char *)s.at + (ptrdiff_t)i * s.stride, x ); }

/* Does a stream point at the right type of thing? This only refuses what cannot
   be right. A struct that starts with the right thing is fine. */
#ifdef UB_DOUBLE
#define REAL "double"
enum { REAL_KIND = 'd' };
#else
#define REAL "float"
enum { REAL_KIND = 'f' };
#endif
enum { REAL_SIZE = sizeof( ub_real ) };

static bool is_number( ub_stream s ) { return s.kind == 'f' || s.kind == 'd' || s.kind == 'i'; }

static bool wrong_number( ub_stream s ) { return s.at && is_number( s ) && s.kind != REAL_KIND; }

static bool wrong_real( ub_stream s )
{
	if ( !s.at || !s.size ) return false;
	/* A struct as big and as aligned as a pointer has no float in it. */
	return wrong_number( s ) || s.size < REAL_SIZE || ( REAL_SIZE == 4 && s.kind == 8 && s.size == 8 );
}

static bool wrong_pair( ub_stream s )
{
	if ( !s.at || !s.size || s.y || is_number( s ) ) return wrong_number( s );
	struct with_double { char c; double d; };
	bool of_floats = s.kind == 4 && offsetof( struct with_double, d ) == 8;
	bool of_doubles = s.kind == 8 && ( s.size == 16 || s.size == 24 );
	return s.size < 2 * REAL_SIZE || ( REAL_SIZE == 4 ? of_doubles : of_floats );
}

static bool lone_number( ub_stream s )
{
	return s.at && !s.y && s.stride != 0 && s.stride < 2 * REAL_SIZE && s.stride > -2 * REAL_SIZE;
}

static bool wrong_u32( ub_stream s )
{
	return s.at && s.size && ( s.kind == 'f' || s.kind == 'd' || s.size < 4 || ( s.kind == 'i' && s.size != 4 ) );
}

static bool wrong_struct( ub_stream s, size_t size )
{
	return s.at && s.size && ( is_number( s ) || (size_t)s.size < size );
}

static const char *wrong_type( const ub_bodies *b )
{
#define PAIR( name )                                                                                                   \
	if ( lone_number( b->name ) ) return #name " needs a y as well as an x. Use UB_XY or UB_FIELD_XY";                 \
	if ( wrong_pair( b->name ) ) return #name " does not look like two " REAL "s. Use UB_FIELD_XY to name x and y, "   \
	                                    "and see UB_DOUBLE if they are doubles"
#define NUMBER( name ) \
	if ( wrong_real( b->name ) ) return #name " is not a " REAL ". See UB_DOUBLE if your numbers are doubles"
#define WHOLE( name ) \
	if ( wrong_u32( b->name ) ) return #name " is not a uint32_t"
	PAIR( position );
	PAIR( velocity );
	PAIR( half_size );
	PAIR( force );
	NUMBER( angle );
	NUMBER( spin );
	NUMBER( radius );
	NUMBER( mass );
	NUMBER( torque );
	NUMBER( gravity_scale );
	NUMBER( drag );
	NUMBER( spin_drag );
	NUMBER( step_up );
	WHOLE( id );
	WHOLE( generation );
	WHOLE( flags );
	if ( wrong_struct( b->shape, sizeof( ub_shape ) ) ) return "shape is not a ub_shape";
	if ( wrong_struct( b->surface, sizeof( ub_surface ) ) ) return "surface is not a ub_surface";
	return NULL;
#undef PAIR
#undef NUMBER
#undef WHOLE
}

static u32 hash_name( u64 name )
{
	name ^= name >> 32;
	name *= 0x9E3779B97F4A7C15ull;
	return (u32)( name >> 32 );
}

typedef struct name_map { int *slots; u32 mask; } name_map;

static int table_size( int count )
{
	int n = 16;
	while ( n < 2 * count ) n *= 2;
	return n;
}

static bool map_make( name_map *m, arena *a, int count )
{
	int n = table_size( count );
	m->slots = TAKE( a, int, n );
	m->mask = (u32)n - 1;
	if ( a->full ) return false;
	UB_MEMSET( m->slots, 0xff, sizeof( int ) * (size_t)n );
	return true;
}

static int find_body( const name_map *m, const mover *bodies, u64 name )
{
	for ( u32 h = hash_name( name );; ++h )
	{
		int i = m->slots[h & m->mask];
		if ( i < 0 || bodies[i].name == name ) return i;
	}
}

/* Reading the scene, shared by the step and by ub_space_build_bodies. A scene
   that makes no sense fails. A body that makes no sense is only left out. */
typedef struct gathered
{
	mover *bodies;
	int count;
	item *items;
	int item_count;
	name_map map;
	const char *problem;     /* the first thing that was wrong */
	u64 bad;
	int skipped;             /* bodies left out because of it */
} gathered;

static void complain( gathered *g, const char *why, u64 who )
{
	if ( g->skipped++ == 0 )
	{
		g->problem = why;
		g->bad = who;
	}
}

static int entry( const ub_bodies *b, int i ) { return b->list ? (int)b->list[i] : i; }

static bool gather( gathered *g, arena *a, const ub_scene *scene, float to_m )
{
	const ub_bodies *in = &scene->bodies;
	UB_MEMSET( g, 0, sizeof *g );
#define FAIL( why, who ) do { g->problem = ( why ); g->bad = ( who ); return false; } while ( 0 )
	if ( in->count < 0 || scene->part_count < 0 || scene->joint_count < 0 || scene->level_shape_count < 0 )
		FAIL( "a count is negative", 0 );
	if ( in->count > 0 && ( !in->position.at || !in->velocity.at ) ) FAIL( "bodies need position and velocity", 0 );
	if ( in->count > 1 && ( in->position.stride == 0 || in->velocity.stride == 0 || ( in->angle.at && in->angle.stride == 0 ) ||
	                        ( in->spin.at && in->spin.stride == 0 ) ) )
		FAIL( "a stream that gets written has a stride of 0, so all bodies would share it", 0 );
	const char *mistake = wrong_type( in );
	if ( mistake ) FAIL( mistake, 0 );

	g->bodies = TAKE( a, mover, in->count + 1 );
	bool mapped = map_make( &g->map, a, in->count );
	int *part_next = TAKE( a, int, scene->part_count + 1 );
	int *part_head = TAKE( a, int, in->count + 1 );
	int most = scene->part_count + ( in->half_size.at || in->radius.at ? in->count : 0 ) + ( in->shape.at ? in->count : 0 );
	g->items = TAKE( a, item, most + 1 );
	if ( !mapped || a->full ) return false;

	for ( int i = 0; i < in->count; ++i )
	{
		int e = entry( in, i );
		u32 flags = read_u32( in->flags, e, 0 );
		if ( flags & UB_OFF ) continue;
		mover *b = g->bodies + g->count;
		UB_MEMSET( b, 0, sizeof *b );
		b->index = e;
		b->flags = flags;
		b->name = UB_ID( read_u32( in->id, e, (u32)e ), read_u32( in->generation, e, 0 ) );
		u32 h = hash_name( b->name );
		bool taken = false;
		for ( int k; !taken && ( k = g->map.slots[h & g->map.mask] ) >= 0; ++h ) taken = g->bodies[k].name == b->name;
		if ( taken )
		{
			complain( g, "two bodies have the same id, so only the first is used", b->name );
			continue;
		}
		g->map.slots[h & g->map.mask] = g->count;
		part_head[g->count++] = -1;
	}
	/* Backwards, so that each body's list comes out in order. */
	for ( int i = scene->part_count - 1; i >= 0; --i )
	{
		int b = find_body( &g->map, g->bodies, scene->parts[i].body );
		if ( b < 0 ) continue;
		part_next[i] = part_head[b];
		part_head[b] = i;
	}

	for ( int i = 0; i < g->count; ++i )
	{
		mover *b = g->bodies + i;
		int e = b->index;
		read2( in->position, e, b->in_pos );
		read2( in->velocity, e, b->in_vel );
		b->in_angle = read1( in->angle, e, 0 );
		b->in_spin = read1( in->spin, e, 0 );
		float force[2] = { 0, 0 };
		if ( in->force.at ) read2( in->force, e, force );
		b->force = ( b2Vec2 ){ force[0] * to_m, force[1] * to_m };
		b->torque = read1( in->torque, e, 0 ) * to_m * to_m;
		b->gravity_scale = read1( in->gravity_scale, e, 1 );
		b->step_up = read1( in->step_up, e, 0 ) * to_m;
		b->drag = read1( in->drag, e, 0 );
		b->spin_drag = read1( in->spin_drag, e, 0 );
		float mass = read1( in->mass, e, 0 );
		float all = b->in_pos[0] + b->in_pos[1] + b->in_vel[0] + b->in_vel[1] + b->in_angle + b->in_spin + force[0] + force[1] +
		            b->torque + b->gravity_scale + b->drag + b->spin_drag + b->step_up + mass;
		const char *wrong = finite1( all ) ? NULL : "a body has a value that is infinite or not a number";
		b->xf.p = ( b2Vec2 ){ b->in_pos[0] * to_m, b->in_pos[1] * to_m };
		b->xf.q = in->angle.at ? turn( b->in_angle ) : b2Rot_identity;
		b->moves = ( b->flags & ( UB_STATIC | UB_KINEMATIC ) ) == 0;

		b->first_item = g->item_count;
		u32 h = 7;
		bool boxed = in->half_size.at || in->radius.at;
		int shape_slot = 0, part = part_head[i];
		while ( !wrong )
		{
			ub_shape own;
			const ub_shape *shape;
			int slot = shape_slot++;
			if ( slot == 0 )
			{
				if ( !boxed ) continue;
				float half[2] = { 0, 0 };
				if ( in->half_size.at ) read2( in->half_size, e, half );
				float radius = read1( in->radius, e, 0 );
				if ( half[0] > 0 && half[1] > 0 )
				{
					own = ub_box( ( ub_vec2 ){ 0, 0 }, ( ub_vec2 ){ half[0], half[1] } );
					own.radius = radius;
				}
				else if ( radius > 0 ) own = ub_circle( ( ub_vec2 ){ 0, 0 }, radius );
				else continue;
				if ( in->surface.at ) UB_MEMCPY( &own.surface, stream_at( in->surface, e ), sizeof( ub_surface ) );
				shape = &own;
			}
			else if ( slot == 1 )
			{
				if ( !in->shape.at ) continue;
				shape = stream_at( in->shape, e );
				if ( shape->count == 0 ) continue;
			}
			else
			{
				if ( part < 0 ) break;
				shape = &scene->parts[part].shape;
				part = part_next[part];
			}
			item *it = g->items + g->item_count;
			if ( !make_item( it, shape, to_m ) )
			{
				wrong = "a body has a shape with no size, or a broken one";
				break;
			}
			it->body = i;
			it->name = b->name;
			it->shape = slot;
			h = stamp_shape( h, shape );
			++g->item_count;
		}
		if ( wrong )
		{
			/* Keep the slot, but as something that is nowhere, does nothing and
			   cannot be found by its name. */
			complain( g, wrong, b->name );
			int index = b->index;
			g->item_count = b->first_item;
			UB_MEMSET( b, 0, sizeof *b );
			b->index = index;
			b->first_item = g->item_count;
			b->name = UB_LEVEL;
			b->flags = UB_STATIC;
			b->xf.q = b2Rot_identity;
			continue;
		}
		b->item_count = g->item_count - b->first_item;
		const item *items = g->items + b->first_item;

		if ( b->moves )
		{
			mass_sum m = sum_mass( items, b->item_count );
			if ( m.mass <= 0 )
			{
				/* All zero density: weigh it as if density were 1. */
				for ( int k = 0; k < b->item_count; ++k )
				{
					g->items[b->first_item + k].surface.density = 1;
				}
				m = sum_mass( items, b->item_count );
				if ( m.mass <= 0 ) m.mass = 1;
				if ( mass <= 0 ) mass = 1;
			}
			b->local_center = m.center;
			float use = mass > 0 ? mass : m.mass;
			b->inv_mass = 1 / use;
			float inertia = m.inertia * ( use / m.mass );
			bool turns = in->angle.at && in->spin.at && !( b->flags & UB_FIXED_ROTATION );
			b->inv_inertia = turns && inertia > 0 ? 1 / inertia : 0;
		}
		b->center = b2TransformPoint( b->xf, b->local_center );
		b->min_extent = FLT_MAX;
		for ( int k = 0; k < b->item_count; ++k )
		{
			b->min_extent = b2MinFloat( b->min_extent, items[k].min_extent );
			b->max_extent = b2MaxFloat( b->max_extent, item_reach( items + k, b->local_center ) );
			g->items[b->first_item + k].box = hull_box( &items[k].hull, b->xf );
		}
		h = hash_words( h, &b->flags, 1 );
		h = hash_words( h, &b->inv_mass, 2 );
		h = hash_words( h, &b->gravity_scale, 1 );
		b->hash = h;
	}
	return true;
#undef FAIL
}

size_t ub_space_bytes_bodies( const ub_scene *scene )
{
	int shapes = 2 * scene->bodies.count + scene->part_count;
	return ub_space_bytes( shapes ) + sizeof( mover ) * (size_t)( scene->bodies.count + 1 ) +
	       sizeof( int ) * (size_t)( table_size( scene->bodies.count ) + scene->bodies.count + scene->part_count + 2 ) + 128;
}

int ub_space_build_bodies( ub_space *space, void *memory, size_t bytes, const ub_scene *scene )
{
	arena a = arena_over( memory, bytes );
	float upm = scene->units_per_meter > 0 ? scene->units_per_meter : 1;
	gathered g;
	UB_MEMSET( space, 0, sizeof *space );
	space->units_per_meter = upm;
	if ( !gather( &g, &a, scene, 1 / upm ) ) return 0;
	for ( int i = 0; i < g.item_count; ++i ) g.items[i] = place( g.items + i, g.bodies[g.items[i].body].xf );
	space->items = g.items;
	space->item_count = g.item_count;
	return space_finish( space, &a, upm, 0 );
}

/* =================================================================== cache */

/* This is everything that survives from one step to the next. */
typedef struct old_body
{
	u64 name;
	float pos[2], vel[2], angle, spin;
	u32 hash;
	float sleep_time;
	u32 island;
	u32 toi;
} old_body;

typedef struct old_joint { u64 a, b; u32 kind, key, hash, pad; float impulse[8]; } old_joint;

struct work;

typedef struct header
{
	u32 magic;
	u32 settings;            /* a hash. If gravity changes, everything wakes up */
	u32 level_stamp;         /* if the level changes, what it touches does */
	int body_count, joint_count, contact_count;
	int hidden_count;        /* contacts kept only for their one-way state */
	size_t bodies, joints, contacts; /* offsets */
	size_t used;
	void *self;              /* only between the two halves of a step */
	size_t work;
} header;

enum { ONE_WAY_SOLID = 1, ONE_WAY_DROPPED = 2, ONE_WAY = 4, CLIMBING = 8 };

/* One contact while it is being solved. From Box2D. */
typedef struct joined_point
{
	b2Vec2 ra, rb;
	float base_gap, approach;
	float normal, tangent, total, bounced;
	float normal_mass, tangent_mass;
} joined_point;

typedef struct joined
{
	int a, b, contact;
	b2Vec2 normal;
	float friction, bounce, belt, rolling;
	float roll_impulse, roll_mass;
	float ma, ia, mb, ib;
	const struct soft *softness;
	int count;
	joined_point p[2];
} joined;

typedef struct soft { float bias, mass, impulse; } soft;

typedef struct jointed
{
	ub_joint *j;
	int a, b;
	u32 hash;
	float ma, ia, mb, ib;
	b2Vec2 ra, rb;           /* anchors from the centres of mass, world axes */
	b2Rot qa, qb;
	b2Vec2 apart;            /* centre to centre at the start of the step */
	float axial_mass, spin_mass;
	float length, min, max, target, motor_speed, motor_max, max_force, max_torque;
	bool spring, limit;
	soft spring_soft;
	/* 0,1 linear  2 angular or sideways  3 spring  4 motor  5 lower  6 upper */
	float imp[8];
} jointed;

typedef struct work
{
	arena mem;
	float dt, h, inv_h, to_m, upm;
	int substeps;
	b2Vec2 gravity;
	gathered g;              /* bodies[g.count] stands in for the level */
	velocities *motion;
	const ub_space *level;
	ub_space own_level;
	node *nodes;
	int *order;
	int node_count;
	b2AABB *boxes;
	ub_contact *contacts;
	int contact_count, contact_max;
	jointed *joints;
	int joint_count, skipped;
	joined *joined;
	u8 *wake;                /* per old island */
	int *queue;
	soft contact_soft, static_soft, joint_soft;
	const ub_contact *old_contacts;
	int old_contact_count;
	int *contact_slots;
	u32 contact_mask;
	u8 *seen;
	u32 settings;
	bool level_changed;
	bool no_sleep, no_continuous;
} work;

static soft make_soft( float hertz, float zeta, float h )
{
	if ( hertz == 0 ) return ( soft ){ 0, 0, 0 };
	float omega = 2 * B2_PI * hertz;
	float a1 = 2 * zeta + h * omega, a2 = h * omega * a1, a3 = 1 / ( 1 + a2 );
	return ( soft ){ omega / a1, a2 * a3, a3 };
}

static u32 contact_hash( u64 a, u64 b, int sa, int sb )
{
	return hash_name( a * 31 + b + ( (u64)(u32)sa << 20 ) + (u64)(u32)sb * 7919u );
}

static int find_old_contact( const work *w, u64 a, u64 b, int sa, int sb )
{
	for ( u32 h = contact_hash( a, b, sa, sb );; ++h )
	{
		int i = w->contact_slots[h & w->contact_mask];
		if ( i < 0 ) return -1;
		const ub_contact *c = w->old_contacts + i;
		if ( c->a == a && c->b == b && c->shape_a == sa && c->shape_b == sb ) return i;
	}
}

static int find_end( work *w, u64 name ) { return name == UB_LEVEL ? w->g.count : find_body( &w->g.map, w->g.bodies, name ); }

static bool asleep( const mover *b ) { return b->island != 0; }

/* =================================================================== joints, first half */

static u32 hash_joint( const ub_joint *j )
{
	float f[] = { j->anchor_a.x, j->anchor_a.y, j->anchor_b.x, j->anchor_b.y, j->axis.x, j->axis.y, j->angle, j->length,
	              (float)( j->limit != 0 ), j->min, j->max, j->spring, j->damping, j->target, j->motor_speed, j->motor_max,
	              j->max_force, j->max_torque };
	return hash_words( 3, f, (int)( sizeof f / 4 ) );
}

static bool joints_forbid( const work *w, int a, int b )
{
	for ( int i = 0; i < w->joint_count; ++i )
	{
		const jointed *j = w->joints + i;
		if ( !j->j->collide && ( ( j->a == a && j->b == b ) || ( j->a == b && j->b == a ) ) ) return true;
	}
	return false;
}

static bool gather_joints( work *w, const ub_scene *scene, const old_joint *old, int old_count )
{
	w->joints = TAKE( &w->mem, jointed, scene->joint_count );
	u8 *used = TAKE( &w->mem, u8, old_count + 1 );
	if ( w->mem.full ) return false;
	UB_MEMSET( used, 0, (size_t)old_count + 1 );
	int guess = 0; /* joints usually come in the same order as last time */
	for ( int i = 0; i < scene->joint_count; ++i )
	{
		ub_joint *src = scene->joints + i;
		int a = find_end( w, src->a ), b = find_end( w, src->b );
		if ( a < 0 || b < 0 || a == b )
		{
			++w->skipped;
			continue;
		}
		jointed *j = w->joints + w->joint_count++;
		UB_MEMSET( j, 0, sizeof *j );
		j->j = src;
		j->a = a;
		j->b = b;
		j->hash = hash_joint( src );
		bool match = false;
		for ( int n = 0; n < old_count && !match; ++n )
		{
			int k = ( guess + n ) % old_count;
			const old_joint *o = old + k;
			if ( used[k] || o->a != src->a || o->b != src->b || o->kind != (u32)src->kind || o->key != src->key ) continue;
			used[k] = 1;
			guess = k + 1;
			UB_MEMCPY( j->imp, o->impulse, sizeof j->imp );
			match = o->hash == j->hash;
			break;
		}
		if ( !match )
		{
			mover *ba = w->g.bodies + a, *bb = w->g.bodies + b;
			if ( ba->island ) w->wake[ba->island] = 1;
			if ( bb->island ) w->wake[bb->island] = 1;
		}
	}
	for ( int k = 0; k < old_count; ++k )
	{
		if ( used[k] ) continue;
		int ends[2] = { find_end( w, old[k].a ), find_end( w, old[k].b ) };
		for ( int e = 0; e < 2; ++e )
			if ( ends[e] >= 0 && w->g.bodies[ends[e]].island ) w->wake[w->g.bodies[ends[e]].island] = 1;
	}
	return true;
}

/* ================================================================ contacts */

/* Is this point inside some other part of the level that collides alike? */
static bool level_covers( const work *w, int level_item, b2Vec2 p )
{
	const item *items = w->level->items;
	const item *mine = items + level_item;
	walk q;
	walk_begin( &q, w->level->nodes, w->level->node_count, fatten( ( b2AABB ){ p, p }, SLOP ) );
	for ( int i; ( i = walk_next( &q ) ) >= 0; )
	{
		const item *it = items + i;
		if ( i == level_item || it->hull.count < 3 || sensor( it ) || one_way_pair( it ) ) continue;
		if ( it->surface.layer != mine->surface.layer || it->surface.hits != mine->surface.hits ) continue;
		float outside = -FLT_MAX;
		for ( int e = 0; e < it->hull.count; ++e )
			outside = b2MaxFloat( outside, b2Dot( it->hull.normals[e], b2Sub( p, it->hull.vertices[e] ) ) );
		if ( outside - it->hull.radius <= 0.1f * SLOP ) return true;
	}
	return false;
}

/* Boxes that sit flush in a level have hidden sides. Something sliding over the
   seam can catch on one. Such a contact would push into the neighbour, so look
   for a neighbour there and drop the contact if there is one. */
static bool side_is_hidden( const work *w, const ub_contact *c, b2Vec2 from_center )
{
	b2Vec2 out = b2Neg( V( c->normal, 1 ) ); /* away from the level */
	for ( int k = 0; k < c->count; ++k )
		if ( !level_covers( w, c->item_b, b2MulAdd( b2Add( from_center, V( c->points[k].arm_a, 1 ) ), 2 * SLOP, out ) ) ) return false;
	return true;
}

/* A corner where the next tile carries on level is not really a corner. Pushing
   straight out of the surface stops balls losing speed at every seam. */
static void flatten_seam( const work *w, ub_contact *c, b2Vec2 from_center )
{
	const b2Polygon *hull = &( (const item *)w->level->items )[c->item_b].hull;
	b2Vec2 out = b2Neg( V( c->normal, 1 ) ), p = b2Add( from_center, V( c->points[0].arm_a, 1 ) );
	int face = 0;
	for ( int e = 1; e < hull->count; ++e )
		if ( b2Dot( hull->normals[e], out ) > b2Dot( hull->normals[face], out ) ) face = e;
	b2Vec2 n = hull->normals[face];
	float straight = b2Dot( n, out );
	if ( straight > 0.99999f || straight < 0.1f ) return;
	b2Vec2 along = b2LeftPerp( n ); /* corners run anticlockwise */
	bool far_end = b2Dot( along, out ) > 0;
	b2Vec2 corner = hull->vertices[far_end ? ( face + 1 ) % hull->count : face];
	if ( b2Distance( corner, p ) > hull->radius + 4 * SLOP ) return;
	b2Vec2 past = b2MulAdd( b2MulAdd( corner, hull->radius - 0.1f * SLOP, n ), far_end ? 2 * SLOP : -2 * SLOP, along );
	if ( level_covers( w, c->item_b, past ) ) c->normal = U( b2Neg( n ), 1 );
}

static const item *second_item( const work *w, const ub_contact *c )
{
	return c->b == UB_LEVEL ? (const item *)w->level->items + c->item_b : w->g.items + c->item_b;
}

/* Decide whether a one-way surface is solid to the other body right now. */
static bool one_way_solid( work *w, ub_contact *c, const item *s, int bs, const item *o, int bo )
{
	const mover *sb = w->g.bodies + bs, *ob = w->g.bodies + bo;
	b2Vec2 up = b2RotateVector( sb->xf.q, V( s->surface.one_way, 1 ) );
	float depth = one_way_depth( s, sb->xf, &o->hull, ob->xf, up );
	float thickness = top_along( &o->hull, ob->xf, up ) + top_along( &o->hull, ob->xf, b2Neg( up ) );
	bool was_solid = ( c->state & ONE_WAY_SOLID ) != 0, dropped = ( c->state & ONE_WAY_DROPPED ) != 0;
	if ( ob->flags & UB_DROP ) dropped = true;
	else if ( depth < -4 * SLOP || depth > 4 * SLOP + b2MaxFloat( ob->step_up, 0 ) )
		dropped = false; /* clear of it above, or too far below to step back up */
	bool solid = !dropped && ( depth <= 2 * SLOP || ( was_solid && depth < 0.5f * thickness ) );
	c->state = ONE_WAY | ( solid ? ONE_WAY_SOLID : 0u ) | ( dropped ? ONE_WAY_DROPPED : 0u );
	return solid;
}

static float mix( float a, float b ) { return UB_SQRTF( b2MaxFloat( a, 0 ) * b2MaxFloat( b, 0 ) ); }

static float rolling_radius( const item *it )
{
	return it->hull.count < 3 ? it->hull.radius : it->hull.radius + 0.25f * ( it->min_extent - it->hull.radius );
}

/* Would this body fit if it were moved by this much? Asks about things that do
   not move. */
static bool fits( const work *w, const mover *b, b2Vec2 by )
{
	b2Transform xf = b->xf;
	xf.p = b2Add( xf.p, by );
	for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
	{
		const item *mine = w->g.items + k;
		if ( sensor( mine ) ) continue;
		b2AABB box = hull_box( &mine->hull, xf );
		for ( int set = 0; set < 2; ++set )
		{
			const item *items = set ? w->g.items : (const item *)w->level->items;
			walk q;
			walk_begin( &q, set ? w->nodes : w->level->nodes, set ? w->node_count : w->level->node_count, box );
			for ( int i; ( i = walk_next( &q ) ) >= 0; )
			{
				const item *it = items + i;
				const mover *other = set ? w->g.bodies + it->body : w->g.bodies + w->g.count;
				if ( other == b || other->moves || sensor( it ) || one_way_pair( it ) || !layers_meet( &mine->surface, &it->surface ) ) continue;
				touch t = collide_shapes( mine, xf, it, other->xf );
				for ( int p = 0; p < t.count; ++p )
					if ( t.gap[p] < -0.5f * SLOP ) return false;
			}
		}
	}
	return true;
}

/* A side that is low enough to step on is treated as a floor we have sunk into,
   so the solver lifts the body over it and leaves its speed alone. The same
   goes for a one-way surface whose top is a little above our feet. */
static bool climb( const work *w, ub_contact *c, const item *ia, const item *ib, bool climbing )
{
	const mover *a = w->g.bodies + c->body_a, *b = w->g.bodies + c->body_b;
	bool first = a->moves && !b->moves; /* a is the one climbing */
	if ( !first && ( a->moves || !b->moves ) ) return false;
	const mover *me = first ? a : b, *ledge = first ? b : a;
	const item *mine = first ? ia : ib, *it = first ? ib : ia;
	if ( !( me->step_up > 0 ) || !me->grounded || !( me->gravity_scale > 0 ) ) return false;
	b2Vec2 up = b2Neg( b2Normalize( w->gravity ) );
	b2Vec2 out = first ? b2Neg( V( c->normal, 1 ) ) : V( c->normal, 1 );
	float lean = b2Dot( out, up );
	bool one_way = one_way_pair( it );
	if ( one_way )
	{
		/* Only its top counts, so once we are on our way up, how the shapes
		   happen to overlap does not. */
		b2Vec2 top = b2RotateVector( ledge->xf.q, V( it->surface.one_way, 1 ) );
		if ( ( c->state & ONE_WAY_DROPPED ) || b2Dot( top, up ) < 0.7f || ( lean < -0.1f && !climbing ) ) return false;
		up = top;
	}
	else if ( lean > 0.999f || lean < -0.1f ) return false; /* a floor, or an overhang */
	else if ( lean > 0.7f && it->hull.count < 3 ) return false;
	else if ( lean > 0.1f ) /* a slope is walked up as it is. The corner of a step is not */
	{
		b2Vec2 local = b2InvRotateVector( ledge->xf.q, out );
		for ( int i = 0; i < it->hull.count && it->hull.count >= 3; ++i )
			if ( b2Dot( it->hull.normals[i], local ) > 0.999f ) return false;
	}
	float height = one_way_depth( it, ledge->xf, &mine->hull, me->xf, up );
	if ( height < -SLOP || height > me->step_up + 0.5f * SLOP ) return false;
	b2Vec2 in = b2MulSV( one_way ? 0 : -( b2MaxFloat( c->points[0].gap, 0 ) + 2 * SLOP ), out );
	if ( !fits( w, me, b2MulAdd( in, height + SLOP, up ) ) ) return false;

	b2Vec2 p = b2Add( a->center, V( c->points[0].arm_a, 1 ) );
	p = b2MulAdd( p, top_along( &it->hull, ledge->xf, up ) - b2Dot( p, up ), up );
	c->normal = U( first ? b2Neg( up ) : up, 1 );
	c->count = 1;
	ub_contact_point *q = c->points;
	UB_MEMSET( q, 0, 2 * sizeof *q );
	q->arm_a = U( b2Sub( p, a->center ), 1 );
	q->arm_b = U( b2Sub( p, b->center ), 1 );
	q->gap = -height;
	q->id = 0xffff;
	c->state |= CLIMBING;
	return true;
}

/* Fill in one contact. In metres until the end of the step. */
static void touch_pair( work *w, ub_contact *c )
{
	const mover *a = w->g.bodies + c->body_a, *b = w->g.bodies + c->body_b;
	const item *ia = w->g.items + c->item_a, *ib = second_item( w, c );
	int old_index = find_old_contact( w, c->a, c->b, c->shape_a, c->shape_b );
	const ub_contact *old = old_index >= 0 ? w->old_contacts + old_index : NULL;
	bool trigger = sensor( ia ) || sensor( ib );
	c->tag_a = ia->surface.tag;
	c->tag_b = ib->surface.tag;
	c->friction = mix( ia->surface.friction, ib->surface.friction );
	c->bounce = b2MaxFloat( ia->surface.bounce, ib->surface.bounce );
	c->belt = ia->surface.belt + ib->surface.belt;
	float rolling = b2MaxFloat( ia->surface.rolling, ib->surface.rolling );
	c->rolling = rolling > 0 ? rolling * b2MaxFloat( rolling_radius( ia ), rolling_radius( ib ) ) : 0;
	if ( trigger ) c->flags |= UB_TRIGGER;
	if ( old )
	{
		w->seen[old_index] = 1;
		c->state = old->state & ~(u32)CLIMBING;
	}

	bool climbing = old && old->points[0].id == 0xffff;
	bool solid = true, step = false; /* step: only there for a body that can step onto it */
	if ( !trigger )
	{
		if ( one_way_pair( ia ) ) solid = one_way_solid( w, c, ia, c->body_a, ib, c->body_b );
		else if ( one_way_pair( ib ) ) solid = one_way_solid( w, c, ib, c->body_b, ia, c->body_a );
		step = !solid && ( a->step_up > 0 || b->step_up > 0 );
	}

	touch t;
	UB_MEMSET( &t, 0, sizeof t );
	if ( solid || step ) t = collide_shapes( ia, a->xf, ib, b->xf );
	if ( t.count > 0 && ( c->state & ONE_WAY_SOLID ) )
	{
		b2Vec2 up = one_way_pair( ia ) ? b2RotateVector( a->xf.q, V( ia->surface.one_way, 1 ) )
		                          : b2Neg( b2RotateVector( b->xf.q, V( ib->surface.one_way, 1 ) ) );
		if ( b2Dot( t.normal, up ) < 0.1f ) step = true; /* only its side */
	}
	if ( trigger )
	{
		float gap = 1;
		for ( int i = 0; i < t.count; ++i ) gap = b2MinFloat( gap, t.gap[i] );
		if ( gap > 0 ) t.count = 0;
	}
	c->normal = U( t.normal, 1 );
	c->count = t.count;
	b2Vec2 offset_a = b2Sub( a->center, a->xf.p ), apart = b2Sub( a->center, b->center );
	for ( int i = 0; i < t.count; ++i )
	{
		ub_contact_point *p = c->points + i;
		b2Vec2 ra = b2Sub( t.point[i], offset_a );
		p->arm_a = U( ra, 1 );
		p->arm_b = U( b2Add( ra, apart ), 1 );
		p->gap = t.gap[i];
		p->id = t.id[i];
		if ( !old ) continue;
		for ( int k = 0; k < old->count; ++k )
			if ( old->points[k].id == p->id )
			{
				p->warm_normal = old->points[k].warm_normal;
				p->warm_tangent = old->points[k].warm_tangent;
			}
	}
	if ( c->count > 0 && old ) c->warm_roll = old->warm_roll;
	if ( c->count > 0 && c->b == UB_LEVEL && !trigger && ib->hull.count >= 3 && !one_way_pair( ib ) )
	{
		if ( side_is_hidden( w, c, a->center ) ) c->count = 0;
		else flatten_seam( w, c, a->center );
	}
	if ( c->count > 0 && !trigger && climb( w, c, ia, ib, climbing ) )
	{
		c->state &= ~(u32)ONE_WAY_SOLID; /* not yet */
		if ( climbing )
		{
			c->points[0].warm_normal = old->points[0].warm_normal;
			c->points[0].warm_tangent = old->points[0].warm_tangent;
		}
	}
	else if ( step ) c->count = 0;
	/* A little overlap is allowed before the soft contact settles, so counting
	   the last couple of centimetres as touching avoids flicker. */
	if ( c->count > 0 )
	{
		c->flags |= UB_TOUCHING;
		if ( !old || !( old->flags & UB_TOUCHING ) ) c->flags |= UB_BEGAN;
	}
}

static void wake_island( work *w, u32 island, int *queue_end )
{
	for ( int i = 0; i < w->g.count; ++i )
	{
		mover *b = w->g.bodies + i;
		if ( b->island != island ) continue;
		b->island = 0;
		b->sleep_time = 0;
		b->active = true;
		w->queue[( *queue_end )++] = i;
	}
}

static void add_pair( work *w, int body_a, int item_ia, int other, int item_ib, int *queue_end )
{
	mover *a = w->g.bodies + body_a, *b = w->g.bodies + other;
	const item *ia = w->g.items + item_ia;
	const item *ib = b->name == UB_LEVEL ? (const item *)w->level->items + item_ib : w->g.items + item_ib;
	bool trigger = sensor( ia ) || sensor( ib );
	if ( !a->moves && !b->moves && !( trigger && !( a->flags & b->flags & UB_STATIC ) ) ) return;
	if ( sensor( ia ) && sensor( ib ) ) return;
	if ( !layers_meet( &ia->surface, &ib->surface ) ) return;
	if ( w->joint_count > 0 && joints_forbid( w, body_a, other ) ) return;

	ub_contact temp, *c = w->contact_count < w->contact_max ? w->contacts + w->contact_count : &temp;
	UB_MEMSET( c, 0, sizeof *c );
	/* Order by name, so it stays the same if your arrays are shuffled. */
	if ( a->name > b->name )
	{
		mover *t = a;
		a = b;
		b = t;
		const item *ti = ia;
		ia = ib;
		ib = ti;
		int ii = item_ia;
		item_ia = item_ib;
		item_ib = ii;
	}
	c->a = a->name;
	c->b = b->name;
	c->shape_a = ia->shape;
	c->shape_b = ib->shape;
	c->body_a = (int)( a - w->g.bodies );
	c->body_b = (int)( b - w->g.bodies );
	c->item_a = item_ia;
	c->item_b = item_ib;
	touch_pair( w, c );
	++w->contact_count;
	if ( ( c->flags & UB_TOUCHING ) && !trigger )
	{
		if ( asleep( a ) ) wake_island( w, a->island, queue_end );
		if ( asleep( b ) ) wake_island( w, b->island, queue_end );
	}
}

/* The item of a body that a contact remembered from an earlier step is about. */
static const item *item_of( const work *w, int index, int shape )
{
	const mover *b = w->g.bodies + index;
	for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
		if ( w->g.items[k].shape == shape ) return w->g.items + k;
	return NULL;
}

/* Does this part of the level hold the body up at this point just as before? */
static bool holds( const work *w, const ub_contact *c, const mover *b, const item *mine, const item *it, const ub_contact_point *p )
{
	if ( sensor( it ) || !layers_meet( &mine->surface, &it->surface ) ) return false;
	if ( one_way_pair( it ) != ( ( c->state & ONE_WAY_SOLID ) != 0 ) && !one_way_pair( mine ) ) return false;
	if ( c->friction != mix( mine->surface.friction, it->surface.friction ) ) return false;
	if ( c->bounce != b2MaxFloat( mine->surface.bounce, it->surface.bounce ) ) return false;
	if ( c->belt != ( mine->surface.belt + it->surface.belt ) * w->upm ) return false;
	touch t = collide_shapes( mine, b->xf, it, b2Transform_identity );
	b2Vec2 n = V( c->normal, 1 ), along = b2RightPerp( n );
	if ( t.count == 0 || b2Dot( t.normal, n ) < 0.999f ) return false;
	/* Relative to the body, as the solver's arms are. */
	float where = b2Dot( V( p->arm_a, 1 ), along ), lo = FLT_MAX, hi = -FLT_MAX, gap = FLT_MAX;
	for ( int i = 0; i < t.count; ++i )
	{
		float x = b2Dot( b2Sub( t.point[i], b2Sub( b->center, b->xf.p ) ), along );
		lo = b2MinFloat( lo, x );
		hi = b2MaxFloat( hi, x );
		gap = b2MinFloat( gap, b2AbsFloat( t.gap[i] - p->gap * w->to_m ) );
	}
	return where > lo - 2 * SLOP && where < hi + 2 * SLOP && gap < 0.5f * SLOP;
}

/* The part of the level that now does what this remembered contact did. NULL if
   there is none, or if some point of the contact has lost its support. */
static const item *same_ground( const work *w, const ub_contact *c, int index )
{
	const mover *b = w->g.bodies + index;
	const item *mine = item_of( w, index, c->shape_a ), *items = w->level->items, *found = NULL;
	if ( !mine ) return NULL;
	b2AABB box = fatten( mine->box, 4 * SLOP );
	for ( int k = 0; k < c->count; ++k )
	{
		const item *here = NULL;
		walk q;
		walk_begin( &q, w->level->nodes, w->level->node_count, box );
		for ( int i; !here && ( i = walk_next( &q ) ) >= 0; )
			if ( holds( w, c, b, mine, items + i, c->points + k ) ) here = items + i;
		if ( !here ) return NULL;
		found = here;
	}
	return found;
}

/* Is there a remembered contact with the level that explains this one? */
static bool expected( const work *w, u64 name, const item *mine, const item *it, const touch *t )
{
	for ( int i = 0; i < w->old_contact_count; ++i )
	{
		const ub_contact *c = w->old_contacts + i;
		if ( c->a != name || c->b != UB_LEVEL || c->shape_a != mine->shape || !( c->flags & UB_TOUCHING ) ) continue;
		bool trigger = ( c->flags & UB_TRIGGER ) != 0;
		if ( trigger != ( sensor( mine ) || sensor( it ) ) ) continue;
		if ( trigger ? c->tag_b == it->surface.tag : b2Dot( V( c->normal, 1 ), t->normal ) > 0.99f ) return true;
	}
	return false;
}

/* The level is not the one we fell asleep on. Wake what has lost some of its
   support, or has something new inside it, and let the rest sleep. It is the
   ground that is compared and not the shapes, because editing one tile may
   merge the others into different boxes. */
static void wake_near_changes( work *w )
{
	const item *items = w->level->items;
	for ( int i = 0; i < w->old_contact_count; ++i )
	{
		const ub_contact *c = w->old_contacts + i;
		if ( c->b != UB_LEVEL || !( c->flags & UB_TOUCHING ) ) continue;
		int a = find_end( w, c->a );
		if ( a < 0 || !asleep( w->g.bodies + a ) || w->wake[w->g.bodies[a].island] ) continue;
		bool still = false;
		if ( c->flags & UB_TRIGGER )
		{
			const mover *b = w->g.bodies + a;
			const item *mine = item_of( w, a, c->shape_a );
			walk q;
			if ( mine ) walk_begin( &q, w->level->nodes, w->level->node_count, mine->box );
			for ( int k; mine && !still && ( k = walk_next( &q ) ) >= 0; )
			{
				if ( items[k].surface.tag != c->tag_b || !( sensor( mine ) || sensor( items + k ) ) ) continue;
				touch t = collide_shapes( mine, b->xf, items + k, b2Transform_identity );
				still = layers_meet( &mine->surface, &items[k].surface ) && t.count > 0 && b2MinFloat( t.gap[0], t.gap[t.count - 1] ) <= 0;
			}
		}
		else still = same_ground( w, c, a ) != NULL;
		if ( !still ) w->wake[w->g.bodies[a].island] = 1;
	}
	for ( int k = 0; k < w->g.item_count; ++k )
	{
		const item *mine = w->g.items + k;
		const mover *b = w->g.bodies + mine->body;
		if ( !asleep( b ) || w->wake[b->island] ) continue;
		walk q;
		walk_begin( &q, w->level->nodes, w->level->node_count, mine->box );
		for ( int i; ( i = walk_next( &q ) ) >= 0; )
		{
			const item *it = items + i;
			bool trigger = sensor( mine ) || sensor( it );
			if ( !layers_meet( &mine->surface, &it->surface ) || ( sensor( mine ) && sensor( it ) ) || ( !trigger && one_way_pair( it ) ) ) continue;
			touch t = collide_shapes( mine, b->xf, it, b2Transform_identity );
			float gap = FLT_MAX;
			for ( int p = 0; p < t.count; ++p ) gap = b2MinFloat( gap, t.gap[p] );
			if ( gap <= ( trigger ? 0 : -2 * SLOP ) && !expected( w, mine->name, mine, it, &t ) ) w->wake[b->island] = 1;
		}
	}
}

/* Everything the solver needs is reserved here, so ub_solve cannot run out. */
static size_t solve_bytes( int bodies, int joints, int contacts )
{
	return sizeof( joined ) * (size_t)contacts + sizeof( old_body ) * (size_t)bodies + sizeof( old_joint ) * (size_t)joints +
	       sizeof( ub_contact ) * (size_t)contacts + sizeof( int ) * (size_t)bodies + 256;
}

static ub_result need( size_t used, size_t had )
{
	ub_result r = { 0 };
	r.status = UB_NEED_MEMORY;
	/* We stop at the first thing that did not fit, so leave room for the rest. */
	r.bytes_needed = used + used / 2;
	if ( r.bytes_needed < had + had / 2 ) r.bytes_needed = had + had / 2;
	return r;
}

static ub_result bad( const char *why, u64 who )
{
	ub_result r = { 0 };
	r.status = UB_BAD_INPUT;
	r.problem = why;
	r.bad_body = who;
	return r;
}

size_t ub_memory_guess( int bodies, int joints )
{
	size_t n = (size_t)( bodies < 8 ? 8 : bodies );
	return 8192 + n * ( sizeof( mover ) + sizeof( velocities ) + sizeof( item ) + 512 + 4 * ( 3 * sizeof( ub_contact ) + sizeof( joined ) ) ) +
	       (size_t)joints * ( sizeof( jointed ) + 2 * sizeof( old_joint ) );
}

ub_result ub_find_contacts( void *memory, size_t bytes, const ub_scene *scene, float dt )
{
	if ( ( (uintptr_t)memory & 7 ) != 0 ) return bad( "memory must be aligned like malloc's", 0 );
	if ( !( dt > 0 ) || !finite1( dt ) ) return bad( "dt must be more than 0", 0 );
	if ( bytes < sizeof( header ) + 64 ) return need( 4096, bytes );
	header *head = memory;
	if ( head->magic != MAGIC )
	{
		UB_MEMSET( head, 0, sizeof *head );
		head->magic = MAGIC;
		head->used = ( sizeof *head + 15 ) & ~(size_t)15;
		head->bodies = head->joints = head->contacts = head->used;
	}
	if ( head->used > bytes ) return need( head->used, bytes );
	head->self = NULL;

	arena mem = { memory, head->used, bytes, false };
	work *w = TAKE( &mem, work, 1 );
	if ( mem.full ) return need( mem.used, bytes );
	UB_MEMSET( w, 0, sizeof *w );
	head->work = (size_t)( (char *)w - (char *)memory );
	w->mem = mem;
	w->upm = scene->units_per_meter > 0 ? scene->units_per_meter : 1;
	w->to_m = 1 / w->upm;
	w->dt = dt;
	w->substeps = scene->substeps > 0 ? scene->substeps : 4;
	w->h = dt / (float)w->substeps;
	w->inv_h = (float)w->substeps / dt;
	w->gravity = V( scene->gravity, w->to_m );
	w->no_sleep = scene->no_sleep != 0;
	w->no_continuous = scene->no_continuous != 0;
	float hertz = b2MinFloat( 30, 0.125f * w->inv_h );
	w->contact_soft = make_soft( hertz, 10, w->h );
	w->static_soft = make_soft( 2 * hertz, 10, w->h );
	w->joint_soft = make_soft( b2MinFloat( 60, 0.25f * w->inv_h ), 2, w->h );
	if ( !finite2( w->gravity ) ) return bad( "gravity is not a number", 0 );

	/* Gather. */
	if ( !gather( &w->g, &w->mem, scene, w->to_m ) )
	{
		if ( w->g.problem ) return bad( w->g.problem, w->g.bad );
		return need( w->mem.used, bytes );
	}
	int n = w->g.count;
	mover *bodies = w->g.bodies;
	UB_MEMSET( bodies + n, 0, sizeof *bodies );
	bodies[n].name = UB_LEVEL;
	bodies[n].flags = UB_STATIC;
	bodies[n].xf = b2Transform_identity;

	if ( scene->level )
	{
		w->level = scene->level;
		if ( w->level->units_per_meter != w->upm ) return bad( "the level was built with another units_per_meter", 0 );
	}
	else
	{
		if ( !space_from_shapes( &w->own_level, &w->mem, scene->level_shapes, scene->level_shape_count, w->upm ) )
			return need( w->mem.used, bytes );
		w->level = &w->own_level;
	}

	/* Remember. */
	char *base = memory;
	const old_body *old = (const old_body *)( base + head->bodies );
	const old_joint *old_joints = (const old_joint *)( base + head->joints );
	w->old_contacts = (const ub_contact *)( base + head->contacts );
	w->old_contact_count = head->contact_count + head->hidden_count;
	int slots = table_size( w->old_contact_count );
	w->wake = TAKE( &w->mem, u8, head->body_count + 1 );
	w->seen = TAKE( &w->mem, u8, w->old_contact_count + 1 );
	w->contact_slots = TAKE( &w->mem, int, slots );
	w->queue = TAKE( &w->mem, int, n + 1 );
	w->motion = TAKE( &w->mem, velocities, n + 1 );
	w->boxes = TAKE( &w->mem, b2AABB, w->g.item_count + 1 );
	w->nodes = TAKE( &w->mem, node, 2 * w->g.item_count + 1 );
	w->order = TAKE( &w->mem, int, w->g.item_count + 1 );
	if ( w->mem.full ) return need( w->mem.used, bytes );
	UB_MEMSET( w->wake, 0, (size_t)head->body_count + 1 );
	UB_MEMSET( w->seen, 0, (size_t)w->old_contact_count + 1 );
	UB_MEMSET( w->contact_slots, 0xff, sizeof( int ) * (size_t)slots );
	w->contact_mask = (u32)slots - 1;
	for ( int i = 0; i < w->old_contact_count; ++i )
	{
		const ub_contact *c = w->old_contacts + i;
		if ( c->flags & UB_ENDED && !( c->flags & UB_TOUCHING ) && c->state == 0 )
		{
			w->seen[i] = 1;
			continue;
		}
		u32 h = contact_hash( c->a, c->b, c->shape_a, c->shape_b );
		while ( w->contact_slots[h & w->contact_mask] >= 0 ) ++h;
		w->contact_slots[h & w->contact_mask] = i;
	}

	float settings[] = { w->gravity.x, w->gravity.y, w->upm };
	w->settings = hash_words( 1, settings, 3 );
	w->level_changed = head->body_count > 0 && w->level->stamp != head->level_stamp;
	bool wake_all = w->settings != head->settings || w->no_sleep;

	for ( int i = 0; i < n; ++i ) bodies[i].changed = true;
	for ( int i = 0; i < head->body_count; ++i )
	{
		const old_body *o = old + i;
		int k = find_body( &w->g.map, bodies, o->name );
		mover *b = k >= 0 ? bodies + k : NULL;
		if ( b )
		{
			b->island = o->island;
			b->sleep_time = o->sleep_time;
			b->toi = o->toi != 0;
			b->placed = UB_MEMCMP( o->pos, b->in_pos, sizeof o->pos ) != 0;
			b->changed = b->placed || UB_MEMCMP( o->vel, b->in_vel, sizeof o->vel ) != 0 ||
			             o->angle != b->in_angle || o->spin != b->in_spin || o->hash != b->hash ||
			             b->force.x != 0 || b->force.y != 0 || b->torque != 0 || ( b->flags & ( UB_NEVER_SLEEP | UB_DROP ) );
			if ( b->changed ) b->sleep_time = 0;
		}
		if ( o->island && ( !b || b->changed || wake_all ) ) w->wake[o->island] = 1;
	}
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		velocities *m = w->motion + i;
		*m = ( velocities ){ { b->in_vel[0] * w->to_m, b->in_vel[1] * w->to_m }, b->in_spin, 0, { 0, 0 }, b2Rot_identity };
		if ( b->flags & UB_STATIC ) m->v = b2Vec2_zero, m->w = 0;
		if ( b->moves && b->inv_inertia == 0 ) m->w = 0;
	}
	w->motion[n] = ( velocities ){ { 0, 0 }, 0, 0, { 0, 0 }, b2Rot_identity };
	if ( !gather_joints( w, scene, old_joints, head->joint_count ) ) return need( w->mem.used, bytes );

	/* What a sleeping body was leaning on may be gone, or on the move. */
	for ( int i = 0; i < w->old_contact_count; ++i )
	{
		const ub_contact *c = w->old_contacts + i;
		if ( !( c->flags & UB_TOUCHING ) || ( c->flags & UB_TRIGGER ) ) continue;
		int ends[2] = { find_end( w, c->a ), find_end( w, c->b ) };
		for ( int e = 0; e < 2; ++e )
		{
			if ( ends[e] >= 0 && !bodies[ends[e]].placed && ( e ? 1 : -1 ) * b2Dot( V( c->normal, 1 ), w->gravity ) < -0.7f * b2Length( w->gravity ) )
				bodies[ends[e]].grounded = true;
			if ( ends[e] < 0 || bodies[ends[e]].island == 0 ) continue;
			int o = ends[1 - e];
			const velocities *m = o >= 0 ? w->motion + o : NULL;
			bool still = o == n || ( o >= 0 && !bodies[o].changed && ( bodies[o].moves || ( m->v.x == 0 && m->v.y == 0 && m->w == 0 ) ) );
			if ( !still ) w->wake[bodies[ends[e]].island] = 1;
		}
	}
	if ( w->level_changed && !wake_all ) wake_near_changes( w );
	int queue_end = 0;
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		const velocities *m = w->motion + i;
		if ( b->island && w->wake[b->island] ) b->island = 0, b->sleep_time = 0;
		b->active = b->moves ? b->island == 0 : b->changed || m->v.x != 0 || m->v.y != 0 || m->w != 0;
		if ( b->active ) w->queue[queue_end++] = i;
	}

	/* Pairs. Each box covers where the shape is and where it is heading. */
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		const velocities *m = w->motion + i;
		b->reach = ( b2AABB ){ { FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX } };
		for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
		{
			b2AABB box = w->g.items[k].box;
			if ( b->active )
			{
				b2Vec2 go = b2MulSV( dt, m->v );
				if ( b->moves ) go = b2MulAdd( go, dt * dt, b2MulAdd( b2MulSV( b->gravity_scale, w->gravity ), b->inv_mass, b->force ) );
				float swing = b2MinFloat( b2AbsFloat( m->w ) * dt, 2 ) * b->max_extent;
				b2AABB there = { b2Add( box.lowerBound, go ), b2Add( box.upperBound, go ) };
				box = b2AABB_Union( box, fatten( there, swing ) );
			}
			w->boxes[k] = fatten( box, 2 * SLOP );
			b->reach = b2AABB_Union( b->reach, w->boxes[k] );
		}
	}
	w->node_count = build_tree( w->nodes, w->order, w->boxes, sizeof( b2AABB ), w->g.item_count );

	size_t left = w->mem.used < bytes ? bytes - w->mem.used : 0;
	w->contacts = (ub_contact *)( base + w->mem.used );
	w->contact_max = (int)( left / sizeof( ub_contact ) );
	for ( int at = 0; at < queue_end; ++at )
	{
		int i = w->queue[at];
		mover *b = bodies + i;
		for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
		{
			walk q;
			walk_begin( &q, w->nodes, w->node_count, w->boxes[k] );
			for ( int o; ( o = walk_next( &q ) ) >= 0; )
			{
				int other = w->g.items[o].body;
				if ( other == i || bodies[other].queried ) continue; /* it already found us */
				add_pair( w, i, k, other, o, &queue_end );
			}
			walk_begin( &q, w->level->nodes, w->level->node_count, w->boxes[k] );
			for ( int o; ( o = walk_next( &q ) ) >= 0; ) add_pair( w, i, k, n, o, &queue_end );
		}
		b->queried = true;
	}
	/* Sleeping bodies keep the contacts they fell asleep with. Anything else
	   that was touching and is not any more has ended. */
	for ( int i = 0; i < w->old_contact_count; ++i )
	{
		if ( w->seen[i] ) continue;
		const ub_contact *o = w->old_contacts + i;
		int a = find_end( w, o->a ), b = find_end( w, o->b );
		bool resting = a >= 0 && b >= 0 && !bodies[a].queried && !bodies[b].queried && ( asleep( bodies + a ) || asleep( bodies + b ) );
		if ( !resting && !( o->flags & UB_TOUCHING ) ) continue;
		if ( w->contact_count < w->contact_max )
		{
			ub_contact *c = w->contacts + w->contact_count;
			*c = *o;
			c->flags &= ~(u32)( UB_BEGAN | UB_ENDED );
			c->body_a = a;
			c->body_b = b;
			c->item_a = c->item_b = -1;
			if ( resting && w->level_changed && c->b == UB_LEVEL )
			{
				/* The same ground may have another place in your array now. */
				const item *it = same_ground( w, c, a );
				if ( it ) c->shape_b = it->shape, c->tag_b = it->surface.tag;
			}
			if ( !resting )
			{
				c->flags = ( o->flags & UB_TRIGGER ) | UB_ENDED;
				c->state = 0;
				c->count = 0;
			}
		}
		++w->contact_count;
	}
	w->mem.used += ( sizeof( ub_contact ) * (size_t)w->contact_count + 15 ) & ~(size_t)15;
	size_t total = w->mem.used + solve_bytes( n, w->joint_count, w->contact_count );
	if ( w->contact_count > w->contact_max || total > bytes ) return need( total, bytes );
	for ( int i = 0; i < w->contact_count; ++i )
	{
		/* Touching last step but not now. */
		ub_contact *c = w->contacts + i;
		if ( c->item_a >= 0 && !( c->flags & UB_TOUCHING ) )
		{
			int o = find_old_contact( w, c->a, c->b, c->shape_a, c->shape_b );
			if ( o >= 0 && ( w->old_contacts[o].flags & UB_TOUCHING ) ) c->flags |= UB_ENDED;
		}
		/* Public numbers, in the caller's units. The arms stay in metres. */
		if ( c->item_a < 0 ) continue;
		for ( int k = 0; k < c->count; ++k )
		{
			ub_contact_point *p = c->points + k;
			p->at = U( b2Add( bodies[c->body_a].center, V( p->arm_a, 1 ) ), w->upm );
			p->gap *= w->upm;
		}
		c->belt *= w->upm;
	}

	head->self = memory;
	ub_result r = { 0 };
	r.bytes_needed = total;
	r.contacts = w->contacts;
	r.contact_count = w->contact_count;
	r.skipped_joints = w->skipped;
	r.skipped_bodies = w->g.skipped;
	r.problem = w->g.problem;
	r.bad_body = w->g.bad;
	for ( int i = 0; i < n; ++i ) r.awake_count += bodies[i].moves && !asleep( bodies + i );
	return r;
}

/* ================================================================== solver */

/* These five follow src/contact_solver.c in Box2D, minus the SIMD. Writing to
   a body that cannot be pushed is harmless: its inverse mass is 0. */

static void prepare_contact( work *w, joined *j, int index, bool *bouncy )
{
	ub_contact *c = w->contacts + index;
	const mover *a = w->g.bodies + c->body_a, *b = w->g.bodies + c->body_b;
	const velocities *ma = w->motion + c->body_a, *mb = w->motion + c->body_b;
	UB_MEMSET( j, 0, sizeof *j );
	j->contact = index;
	j->a = c->body_a;
	j->b = c->body_b;
	j->normal = V( c->normal, 1 );
	j->friction = c->friction;
	j->bounce = c->bounce;
	j->belt = c->belt * w->to_m;
	j->rolling = c->rolling;
	j->roll_impulse = c->warm_roll;
	j->count = c->count;
	j->ma = a->inv_mass;
	j->ia = a->inv_inertia;
	j->mb = b->inv_mass;
	j->ib = b->inv_inertia;
	/* Stiffer against things that cannot move, so nothing is pushed through. */
	j->softness = a->moves && b->moves ? &w->contact_soft : &w->static_soft;
	float k = j->ia + j->ib;
	j->roll_mass = k > 0 ? 1 / k : 0;
	*bouncy |= c->bounce > 0;
	float floor = a->toi || b->toi ? 0.01f * SLOP : -FLT_MAX;
	b2Vec2 tangent = b2RightPerp( j->normal );
	for ( int i = 0; i < c->count; ++i )
	{
		const ub_contact_point *p = c->points + i;
		joined_point *q = j->p + i;
		q->ra = V( p->arm_a, 1 );
		q->rb = V( p->arm_b, 1 );
		q->normal = p->warm_normal;
		q->tangent = p->warm_tangent;
		float gap = p->gap * w->to_m;
		if ( gap > -SLOP ) gap = b2MaxFloat( gap, floor );
		q->base_gap = gap - b2Dot( b2Sub( q->rb, q->ra ), j->normal );
		float rna = b2Cross( q->ra, j->normal ), rnb = b2Cross( q->rb, j->normal );
		float kn = j->ma + j->mb + j->ia * rna * rna + j->ib * rnb * rnb;
		q->normal_mass = kn > 0 ? 1 / kn : 0;
		float rta = b2Cross( q->ra, tangent ), rtb = b2Cross( q->rb, tangent );
		float kt = j->ma + j->mb + j->ia * rta * rta + j->ib * rtb * rtb;
		q->tangent_mass = kt > 0 ? 1 / kt : 0;
		b2Vec2 va = b2Add( ma->v, b2CrossSV( ma->w, q->ra ) ), vb = b2Add( mb->v, b2CrossSV( mb->w, q->rb ) );
		q->approach = b2Dot( j->normal, b2Sub( vb, va ) );
	}
}

/* The copies of a and b let the compiler keep them in registers. */
static void warm_contacts( work *w, joined *js, int count )
{
	for ( int i = 0; i < count; ++i )
	{
		joined *j = js + i;
		velocities ma = w->motion[j->a], mb = w->motion[j->b], *a = &ma, *b = &mb;
		b2Vec2 tangent = b2RightPerp( j->normal );
		for ( int k = 0; k < j->count; ++k )
		{
			joined_point *p = j->p + k;
			b2Vec2 P = b2Add( b2MulSV( p->normal, j->normal ), b2MulSV( p->tangent, tangent ) );
			p->total += p->normal;
			a->w -= j->ia * b2Cross( p->ra, P );
			a->v = b2MulAdd( a->v, -j->ma, P );
			b->w += j->ib * b2Cross( p->rb, P );
			b->v = b2MulAdd( b->v, j->mb, P );
		}
		a->w -= j->ia * j->roll_impulse;
		b->w += j->ib * j->roll_impulse;
		w->motion[j->a] = ma;
		w->motion[j->b] = mb;
	}
}

static inline float current_gap( const joined *j, const joined_point *p, const velocities *a, const velocities *b )
{
	b2Vec2 dp = b2Sub( b->dp, a->dp );
	b2Vec2 ds = b2Add( dp, b2Sub( b2RotateVector( b->dq, p->rb ), b2RotateVector( a->dq, p->ra ) ) );
	return p->base_gap + b2Dot( ds, j->normal );
}

/* Push overlapping bodies apart. */
static void push_contacts( work *w, joined *js, int count )
{
	for ( int i = 0; i < count; ++i )
	{
		joined *j = js + i;
		velocities ma = w->motion[j->a], mb = w->motion[j->b], *a = &ma, *b = &mb;
		for ( int k = 0; k < j->count; ++k )
		{
			joined_point *p = j->p + k;
			float s = current_gap( j, p, a, b ), bias, mass = 1, relax = 0;
			if ( s > 0 ) bias = s * w->inv_h;
			else
			{
				bias = b2MaxFloat( j->softness->mass * j->softness->bias * s, -PUSH_SPEED );
				mass = j->softness->mass;
				relax = j->softness->impulse;
			}
			b2Vec2 dv = b2Sub( b2Add( b->v, b2CrossSV( b->w, p->rb ) ), b2Add( a->v, b2CrossSV( a->w, p->ra ) ) );
			float vn = b2Dot( dv, j->normal );
			float impulse = b2MaxFloat( -p->normal_mass * ( mass * vn + bias ) - relax * p->normal, -p->normal );
			p->normal += impulse;
			p->total += impulse;
			b2Vec2 P = b2MulSV( impulse, j->normal );
			a->v = b2MulSub( a->v, j->ma, P );
			a->w -= j->ia * b2Cross( p->ra, P );
			b->v = b2MulAdd( b->v, j->mb, P );
			b->w += j->ib * b2Cross( p->rb, P );
		}
		w->motion[j->a] = ma;
		w->motion[j->b] = mb;
	}
}

/* Stop what is left of the approach, then friction. */
static void solve_contacts( work *w, joined *js, int count )
{
	for ( int i = 0; i < count; ++i )
	{
		joined *j = js + i;
		velocities ma = w->motion[j->a], mb = w->motion[j->b], *a = &ma, *b = &mb;
		b2Vec2 tangent = b2RightPerp( j->normal );
		float total = 0;
		for ( int k = 0; k < j->count; ++k )
		{
			joined_point *p = j->p + k;
			float s = current_gap( j, p, a, b );
			float bias = s > 0 ? s * w->inv_h : 0;
			b2Vec2 dv = b2Sub( b2Add( b->v, b2CrossSV( b->w, p->rb ) ), b2Add( a->v, b2CrossSV( a->w, p->ra ) ) );
			float impulse = b2MaxFloat( -p->normal_mass * ( b2Dot( dv, j->normal ) + bias ), -p->normal );
			p->normal += impulse;
			p->total += impulse;
			total += p->normal;
			b2Vec2 P = b2MulSV( impulse, j->normal );
			a->v = b2MulSub( a->v, j->ma, P );
			a->w -= j->ia * b2Cross( p->ra, P );
			b->v = b2MulAdd( b->v, j->mb, P );
			b->w += j->ib * b2Cross( p->rb, P );
		}
		if ( j->rolling > 0 )
		{
			float most = j->rolling * total, was = j->roll_impulse;
			j->roll_impulse = b2ClampFloat( was - j->roll_mass * ( b->w - a->w ), -most, most );
			a->w -= j->ia * ( j->roll_impulse - was );
			b->w += j->ib * ( j->roll_impulse - was );
		}
		for ( int k = 0; k < j->count; ++k )
		{
			joined_point *p = j->p + k;
			b2Vec2 dv = b2Sub( b2Add( b->v, b2CrossSV( b->w, p->rb ) ), b2Add( a->v, b2CrossSV( a->w, p->ra ) ) );
			float vt = b2Dot( dv, tangent ) - j->belt, most = j->friction * p->normal;
			float impulse = b2ClampFloat( -p->tangent_mass * vt, -most - p->tangent, most - p->tangent );
			p->tangent += impulse;
			b2Vec2 P = b2MulSV( impulse, tangent );
			a->v = b2MulSub( a->v, j->ma, P );
			a->w -= j->ia * b2Cross( p->ra, P );
			b->v = b2MulAdd( b->v, j->mb, P );
			b->w += j->ib * b2Cross( p->rb, P );
		}
		w->motion[j->a] = ma;
		w->motion[j->b] = mb;
	}
}

static void bounce_contacts( work *w, joined *js, int count )
{
	for ( int i = 0; i < count; ++i )
	{
		joined *j = js + i;
		if ( j->bounce == 0 ) continue;
		velocities ma = w->motion[j->a], mb = w->motion[j->b], *a = &ma, *b = &mb;
		for ( int k = 0; k < j->count; ++k )
		{
			joined_point *p = j->p + k;
			float squeeze = p->total - p->bounced;
			bool armed = p->approach < -BOUNCE_SPEED && squeeze > 0;
			float bias = j->bounce * p->approach;
			if ( !armed )
			{
				float s = current_gap( j, p, a, b );
				bias = s > 0 ? s * w->inv_h : 0;
			}
			b2Vec2 dv = b2Sub( b2Add( b->v, b2CrossSV( b->w, p->rb ) ), b2Add( a->v, b2CrossSV( a->w, p->ra ) ) );
			float vn = b2Dot( dv, j->normal );
			float impulse = b2MaxFloat( -p->normal_mass * ( vn + bias ), -p->normal );
			float stop = b2MinFloat( b2MaxFloat( -p->normal_mass * vn, 0 ), b2MaxFloat( impulse, 0 ) );
			if ( armed )
			{
				/* Never give back more than went in. */
				float allowed = j->bounce * ( squeeze + stop ) - p->bounced;
				impulse = b2MinFloat( impulse, stop + b2MaxFloat( allowed, 0 ) );
			}
			p->normal += impulse;
			p->bounced += impulse - stop;
			p->total += impulse;
			b2Vec2 P = b2MulSV( impulse, j->normal );
			a->v = b2MulSub( a->v, j->ma, P );
			a->w -= j->ia * b2Cross( p->ra, P );
			b->v = b2MulAdd( b->v, j->mb, P );
			b->w += j->ib * b2Cross( p->rb, P );
		}
		w->motion[j->a] = ma;
		w->motion[j->b] = mb;
	}
}

/* ================================================================== joints */

/* Every joint is some of the same few pieces: a pull between two points, a pull
   along a direction, and a twist. The formulas are from Box2D's joint files. */

enum { LINEAR = 0, ANGULAR = 2, SPRING = 3, MOTOR = 4, LOWER = 5, UPPER = 6 };

static void prepare_joint( work *w, jointed *j )
{
	const ub_joint *s = j->j;
	const mover *a = w->g.bodies + j->a, *b = w->g.bodies + j->b;
	bool turning = s->kind == UB_HINGE; /* limits and target are angles */
	float len = turning ? 1 : w->to_m;
	j->ma = a->inv_mass;
	j->ia = a->inv_inertia;
	j->mb = b->inv_mass;
	j->ib = b->inv_inertia;
	j->ra = b2RotateVector( a->xf.q, b2Sub( V( s->anchor_a, w->to_m ), a->local_center ) );
	j->rb = b2RotateVector( b->xf.q, b2Sub( V( s->anchor_b, w->to_m ), b->local_center ) );
	j->apart = b2Sub( b->center, a->center );
	j->qb = b->xf.q;
	j->qa = b2MulRot( a->xf.q, turn( s->angle ) );
	if ( s->kind == UB_SLIDER || s->kind == UB_WHEEL )
	{
		b2Vec2 axis = b2Normalize( V( s->axis, 1 ) );
		if ( axis.x == 0 && axis.y == 0 ) axis.x = 1;
		/* qa is the axis here, so take the rest angle out of qb instead. */
		b2Rot q = { axis.x, axis.y };
		j->qa = b2MulRot( a->xf.q, q );
		j->qb = b2MulRot( b2MulRot( b->xf.q, turn( -s->angle ) ), q );
	}
	j->length = b2MaxFloat( s->length * w->to_m, SLOP );
	j->min = s->min * len;
	j->max = b2MaxFloat( s->max, s->min ) * len;
	j->target = s->target * len;
	bool spins = s->kind == UB_HINGE || s->kind == UB_WHEEL;
	j->motor_speed = s->motor_speed * ( spins ? 1 : w->to_m );
	j->motor_max = b2MaxFloat( s->motor_max, 0 ) * ( spins ? w->to_m * w->to_m : w->to_m );
	j->max_force = s->max_force > 0 ? s->max_force * w->to_m : FLT_MAX;
	j->max_torque = b2MaxFloat( s->max_torque, 0 ) * w->to_m * w->to_m;
	j->spring = s->spring > 0;
	j->limit = s->limit != 0;
	float hertz = s->spring;
	if ( s->kind == UB_DRAG && hertz <= 0 ) hertz = 5, j->spring = true;
	j->spring_soft = j->spring ? make_soft( hertz, s->kind == UB_DRAG && s->damping == 0 ? 1 : s->damping, w->h ) : w->joint_soft;

	float k = j->ia + j->ib;
	j->spin_mass = k > 0 ? 1 / k : 0;
	if ( s->kind == UB_DISTANCE )
	{
		b2Vec2 u = b2Normalize( b2Add( b2Sub( j->rb, j->ra ), j->apart ) );
		float ca = b2Cross( j->ra, u ), cb = b2Cross( j->rb, u );
		float kk = j->ma + j->mb + j->ia * ca * ca + j->ib * cb * cb;
		j->axial_mass = kk > 0 ? 1 / kk : 0;
	}
	if ( !j->limit ) j->imp[LOWER] = j->imp[UPPER] = 0;
	float most = w->h * j->motor_max;
	j->imp[MOTOR] = b2ClampFloat( j->imp[MOTOR], -most, most );
}

static void pull( jointed *j, velocities *a, velocities *b, b2Vec2 ra, b2Vec2 rb, b2Vec2 P )
{
	a->v = b2MulSub( a->v, j->ma, P );
	a->w -= j->ia * b2Cross( ra, P );
	b->v = b2MulAdd( b->v, j->mb, P );
	b->w += j->ib * b2Cross( rb, P );
}

static void twist( jointed *j, velocities *a, velocities *b, float L )
{
	a->w -= j->ia * L;
	b->w += j->ib * L;
}

/* What a one-sided limit should do, given how far inside it we are. */
static void limit_terms( const work *w, float inside, bool bias_on, float *bias, float *mass, float *relax )
{
	*bias = 0;
	*mass = 1;
	*relax = 0;
	if ( inside > 0 ) *bias = inside * w->inv_h;
	else if ( bias_on )
	{
		*bias = w->joint_soft.bias * inside;
		*mass = w->joint_soft.mass;
		*relax = w->joint_soft.impulse;
	}
}

typedef struct arms { b2Vec2 ra, rb, d; b2Vec2 axis, perp; float a1, a2, s1, s2; } arms;

static arms joint_arms( const jointed *j, const velocities *a, const velocities *b )
{
	arms r;
	r.ra = b2RotateVector( a->dq, j->ra );
	r.rb = b2RotateVector( b->dq, j->rb );
	r.d = b2Add( b2Add( b2Sub( b->dp, a->dp ), j->apart ), b2Sub( r.rb, r.ra ) );
	r.axis = b2RotateVector( a->dq, ( b2Vec2 ){ j->qa.c, j->qa.s } );
	r.perp = b2LeftPerp( r.axis );
	r.a1 = b2Cross( b2Add( r.ra, r.d ), r.axis );
	r.a2 = b2Cross( r.rb, r.axis );
	r.s1 = b2Cross( b2Add( r.ra, r.d ), r.perp );
	r.s2 = b2Cross( r.rb, r.perp );
	return r;
}

/* Push along a line through b's anchor. */
static void pull_line( jointed *j, velocities *a, velocities *b, b2Vec2 dir, float la, float lb, float impulse )
{
	b2Vec2 P = b2MulSV( impulse, dir );
	a->v = b2MulSub( a->v, j->ma, P );
	a->w -= j->ia * impulse * la;
	b->v = b2MulAdd( b->v, j->mb, P );
	b->w += j->ib * impulse * lb;
}

static void warm_joint( work *w, jointed *j )
{
	velocities *a = w->motion + j->a, *b = w->motion + j->b;
	const float *m = j->imp;
	arms r = joint_arms( j, a, b );
	float along = m[SPRING] + m[MOTOR] + m[LOWER] - m[UPPER];
	b2Vec2 linear = { m[0], m[1] };
	switch ( j->j->kind )
	{
		case UB_DISTANCE:
			pull( j, a, b, r.ra, r.rb, b2MulSV( along, b2Normalize( r.d ) ) );
			break;
		case UB_HINGE:
			pull( j, a, b, r.ra, r.rb, linear );
			twist( j, a, b, along );
			break;
		case UB_WELD:
		case UB_DRAG:
			pull( j, a, b, r.ra, r.rb, linear );
			twist( j, a, b, m[ANGULAR] );
			break;
		case UB_SLIDER:
			pull_line( j, a, b, r.axis, r.a1, r.a2, along );
			pull_line( j, a, b, r.perp, r.s1, r.s2, m[0] );
			twist( j, a, b, m[1] );
			break;
		case UB_WHEEL:
			pull_line( j, a, b, r.axis, r.a1, r.a2, along - m[MOTOR] );
			pull_line( j, a, b, r.perp, r.s1, r.s2, m[0] );
			twist( j, a, b, m[MOTOR] );
			break;
		case UB_NO_COLLIDE: break;
	}
}

/* Hold two points together. */
static void solve_point( work *w, jointed *j, velocities *a, velocities *b, bool bias_on, soft s, float most )
{
	b2Vec2 ra = b2RotateVector( a->dq, j->ra ), rb = b2RotateVector( b->dq, j->rb );
	b2Vec2 dv = b2Sub( b2Add( b->v, b2CrossSV( b->w, rb ) ), b2Add( a->v, b2CrossSV( a->w, ra ) ) );
	if ( !bias_on ) s = ( soft ){ 0, 1, 0 };
	b2Vec2 apart = b2Add( b2Add( b2Sub( b->dp, a->dp ), b2Sub( rb, ra ) ), j->apart );
	dv = b2MulAdd( dv, s.bias, apart );
	b2Mat22 K;
	K.cx.x = j->ma + j->mb + ra.y * ra.y * j->ia + rb.y * rb.y * j->ib;
	K.cy.x = -ra.y * ra.x * j->ia - rb.y * rb.x * j->ib;
	K.cx.y = K.cy.x;
	K.cy.y = j->ma + j->mb + ra.x * ra.x * j->ia + rb.x * rb.x * j->ib;
	b2Vec2 x = b2Solve22( K, dv ), was = { j->imp[0], j->imp[1] };
	b2Vec2 now = { was.x - s.mass * x.x - s.impulse * was.x, was.y - s.mass * x.y - s.impulse * was.y };
	if ( most < FLT_MAX )
	{
		float length = b2Length( now );
		if ( length > w->h * most ) now = b2MulSV( w->h * most / length, now );
	}
	j->imp[0] = now.x;
	j->imp[1] = now.y;
	pull( j, a, b, ra, rb, b2Sub( now, was ) );
}

static float angle_between( const jointed *j, const velocities *a, const velocities *b )
{
	return b2Rot_GetAngle( b2InvMulRot( b2MulRot( a->dq, j->qa ), b2MulRot( b->dq, j->qb ) ) );
}

/* Springs, motor and limits that act along one number: a distance, a travel or
   an angle. Speed is how fast that number is changing. */
#define SOLVE_SCALAR( SPEED, EFFECT, VALUE, REST, MASS )                                                               \
	if ( j->spring )                                                                                                   \
	{                                                                                                                  \
		float was = j->imp[SPRING];                                                                                    \
		float impulse = -j->spring_soft.mass * ( MASS ) * ( ( SPEED ) + j->spring_soft.bias * ( ( VALUE ) - ( REST ) ) ) \
		                - j->spring_soft.impulse * was;                                                                \
		j->imp[SPRING] = was + impulse;                                                                                \
		EFFECT( impulse );                                                                                             \
	}                                                                                                                  \
	if ( j->motor_max > 0 )                                                                                            \
	{                                                                                                                  \
		float was = j->imp[MOTOR], most = w->h * j->motor_max;                                                         \
		j->imp[MOTOR] = b2ClampFloat( was + ( MASS ) * ( j->motor_speed - ( SPEED ) ), -most, most );                  \
		EFFECT( j->imp[MOTOR] - was );                                                                                 \
	}                                                                                                                  \
	SOLVE_LIMITS( SPEED, EFFECT, VALUE, MASS )

#define SOLVE_LIMITS( SPEED, EFFECT, VALUE, MASS )                                                                     \
	if ( j->limit )                                                                                                    \
	{                                                                                                                  \
		float bias, mass, relax, was = j->imp[LOWER];                                                                  \
		limit_terms( w, ( VALUE ) - j->min, bias_on, &bias, &mass, &relax );                                           \
		j->imp[LOWER] = b2MaxFloat( was - mass * ( MASS ) * ( ( SPEED ) + bias ) - relax * was, 0 );                   \
		EFFECT( j->imp[LOWER] - was );                                                                                 \
		was = j->imp[UPPER];                                                                                           \
		limit_terms( w, j->max - ( VALUE ), bias_on, &bias, &mass, &relax );                                           \
		j->imp[UPPER] = b2MaxFloat( was - mass * ( MASS ) * ( -( SPEED ) + bias ) - relax * was, 0 );                  \
		EFFECT( -( j->imp[UPPER] - was ) );                                                                            \
	}

static void solve_joint( work *w, jointed *j, bool bias_on )
{
	velocities *a = w->motion + j->a, *b = w->motion + j->b;
	switch ( j->j->kind )
	{
		case UB_DISTANCE:
		{
			arms r = joint_arms( j, a, b );
			float length;
			b2Vec2 u = b2GetLengthAndNormalize( &length, r.d );
#define SPEED b2Dot( u, b2Sub( b2Add( b->v, b2CrossSV( b->w, r.rb ) ), b2Add( a->v, b2CrossSV( a->w, r.ra ) ) ) )
#define EFFECT( impulse ) pull( j, a, b, r.ra, r.rb, b2MulSV( impulse, u ) )
			if ( j->spring || j->limit || j->motor_max > 0 )
			{
				SOLVE_SCALAR( SPEED, EFFECT, length, j->length, j->axial_mass )
			}
			else
			{
				soft s = bias_on ? w->joint_soft : ( soft ){ 0, 1, 0 };
				float impulse = -s.mass * j->axial_mass * ( SPEED + s.bias * ( length - j->length ) ) - s.impulse * j->imp[SPRING];
				j->imp[SPRING] += impulse;
				EFFECT( impulse );
			}
#undef SPEED
#undef EFFECT
			break;
		}
		case UB_HINGE:
		{
			if ( j->spin_mass > 0 )
			{
				float angle = angle_between( j, a, b );
#define SPEED ( b->w - a->w )
#define EFFECT( impulse ) twist( j, a, b, impulse )
				float target = angle - b2UnwindAngle( angle - j->target );
				SOLVE_SCALAR( SPEED, EFFECT, angle, target, j->spin_mass )
#undef SPEED
#undef EFFECT
			}
			solve_point( w, j, a, b, bias_on, w->joint_soft, FLT_MAX );
			break;
		}
		case UB_WELD:
		case UB_DRAG:
		{
			bool drag = j->j->kind == UB_DRAG;
			if ( j->spin_mass > 0 && ( !drag || j->max_torque > 0 ) )
			{
				soft s = bias_on || j->spring ? j->spring_soft : ( soft ){ 0, 1, 0 };
				float was = j->imp[ANGULAR];
				float now = was - s.mass * j->spin_mass * ( b->w - a->w + s.bias * angle_between( j, a, b ) ) - s.impulse * was;
				if ( drag ) now = b2ClampFloat( now, -w->h * j->max_torque, w->h * j->max_torque );
				j->imp[ANGULAR] = now;
				twist( j, a, b, now - was );
			}
			solve_point( w, j, a, b, bias_on || j->spring, j->spring_soft, drag ? j->max_force : FLT_MAX );
			break;
		}
		case UB_SLIDER:
		case UB_WHEEL:
		{
			arms r = joint_arms( j, a, b );
			bool wheel = j->j->kind == UB_WHEEL;
			float travel = b2Dot( r.axis, r.d );
			float k = j->ma + j->mb + j->ia * r.a1 * r.a1 + j->ib * r.a2 * r.a2;
			float axial = k > 0 ? 1 / k : 0;
			float motor_max = j->motor_max;
			if ( wheel )
			{
				if ( motor_max > 0 && j->spin_mass > 0 )
				{
					float was = j->imp[MOTOR], most = w->h * motor_max;
					j->imp[MOTOR] = b2ClampFloat( was - j->spin_mass * ( b->w - a->w - j->motor_speed ), -most, most );
					twist( j, a, b, j->imp[MOTOR] - was );
				}
				j->motor_max = 0; /* done, so skip the one along the axis */
			}
#define SPEED ( b2Dot( r.axis, b2Sub( b->v, a->v ) ) + r.a2 * b->w - r.a1 * a->w )
#define EFFECT( impulse ) pull_line( j, a, b, r.axis, r.a1, r.a2, impulse )
			SOLVE_SCALAR( SPEED, EFFECT, travel, j->target, axial )
#undef SPEED
#undef EFFECT
			j->motor_max = motor_max;

			/* Stay on the line, and for a slider keep the angle too. */
			soft s = bias_on ? w->joint_soft : ( soft ){ 0, 1, 0 };
			b2Vec2 C = { b2Dot( r.perp, r.d ), wheel ? 0 : angle_between( j, a, b ) };
			b2Vec2 dv = { b2Dot( r.perp, b2Sub( b->v, a->v ) ) + r.s2 * b->w - r.s1 * a->w, b->w - a->w };
			dv = b2MulAdd( dv, s.bias, C );
			float k11 = j->ma + j->mb + j->ia * r.s1 * r.s1 + j->ib * r.s2 * r.s2;
			float k12 = j->ia * r.s1 + j->ib * r.s2, k22 = j->ia + j->ib;
			b2Vec2 x;
			if ( wheel ) x = ( b2Vec2 ){ k11 > 0 ? dv.x / k11 : 0, 0 };
			else x = b2Solve22( ( b2Mat22 ){ { k11, k12 }, { k12, k22 == 0 ? 1 : k22 } }, dv );
			b2Vec2 impulse = { -s.mass * x.x - s.impulse * j->imp[0], wheel ? 0 : -s.mass * x.y - s.impulse * j->imp[1] };
			j->imp[0] += impulse.x;
			j->imp[1] += impulse.y;
			pull_line( j, a, b, r.perp, r.s1, r.s2, impulse.x );
			twist( j, a, b, impulse.y );
			break;
		}
		case UB_NO_COLLIDE: break;
	}
}

static void report_joint( const work *w, jointed *j )
{
	const float *m = j->imp;
	float along = m[SPRING] + m[MOTOR] + m[LOWER] - m[UPPER], force = 0, torque = 0;
	switch ( j->j->kind )
	{
		case UB_DISTANCE: force = along; break;
		case UB_HINGE: force = UB_SQRTF( m[0] * m[0] + m[1] * m[1] ), torque = along; break;
		case UB_WELD:
		case UB_DRAG: force = UB_SQRTF( m[0] * m[0] + m[1] * m[1] ), torque = m[ANGULAR]; break;
		case UB_SLIDER: force = UB_SQRTF( m[0] * m[0] + along * along ), torque = m[1]; break;
		case UB_WHEEL:
			along -= m[MOTOR];
			force = UB_SQRTF( m[0] * m[0] + along * along ), torque = m[MOTOR];
			break;
		case UB_NO_COLLIDE: break;
	}
	j->j->force = b2AbsFloat( force ) * w->inv_h * w->upm;
	j->j->torque = b2AbsFloat( torque ) * w->inv_h * w->upm * w->upm;
}

/* =================================================================== sweep */

/* The shape shrunk towards its middle, to sweep something that starts out
   already touching. From b2ContinuousQueryCallback. */
static b2ShapeProxy core_of( const item *it, bool tiny )
{
	const b2Polygon *h = &it->hull;
	if ( tiny || h->count == 1 ) return b2MakeProxy( &h->centroid, 1, CORE_FRACTION * it->min_extent );
	float inset = 0.5f * it->min_extent;
	if ( h->count == 2 || inset <= h->radius ) return b2MakeProxy( h->vertices, h->count, b2MaxFloat( h->radius - inset, 0 ) );
	b2Vec2 v[UB_MAX_POINTS];
	float offset = inset - h->radius;
	for ( int i = 0; i < h->count; ++i )
	{
		b2Vec2 n0 = h->normals[i > 0 ? i - 1 : h->count - 1], n1 = h->normals[i];
		v[i] = b2MulSub( h->vertices[i], offset / ( 1 + b2Dot( n0, n1 ) ), b2Add( n0, n1 ) );
	}
	return b2MakeProxy( v, h->count, 0 );
}

/* When does `fast` hit `other`? Returns limit if it does not get there. */
static float sweep_pair( const item *fast, const b2Sweep *sweep, const item *other, const b2Sweep *other_sweep, float limit )
{
	b2Transform x1 = b2GetSweepTransform( sweep, 0 ), x2 = b2GetSweepTransform( sweep, 1 );
	b2Vec2 c1 = b2TransformPoint( x1, fast->hull.centroid ), c2 = b2TransformPoint( x2, fast->hull.centroid );
	if ( chained( other ) )
	{
		b2Transform xo = b2GetSweepTransform( other_sweep, 0 );
		b2Vec2 p1 = b2TransformPoint( xo, other->hull.vertices[0] ), p2 = b2TransformPoint( xo, other->hull.vertices[1] );
		b2Vec2 e = b2Normalize( b2Sub( p2, p1 ) );
		float s1 = b2Cross( b2Sub( c1, p1 ), e ), s2 = b2Cross( b2Sub( c2, p1 ), e );
		float core = CORE_FRACTION * fast->min_extent;
		bool behind = s1 < 0;
		if ( behind )
		{
			b2Vec2 g1 = b2TransformPoint( xo, other->ghost[0] ), g2 = b2TransformPoint( xo, other->ghost[1] );
			b2Vec2 e0 = b2Normalize( b2Sub( p1, g1 ) ), e2 = b2Normalize( b2Sub( g2, p2 ) );
			if ( b2Cross( e0, e ) >= 0.01f && b2Cross( b2Sub( c1, p1 ), e0 ) >= 0 ) behind = false;
			if ( b2Cross( e, e2 ) >= 0.01f && b2Cross( b2Sub( c1, p2 ), e2 ) >= 0 ) behind = false;
		}
		if ( behind || ( s1 - s2 < core && s2 > core ) ) return limit;
	}
	b2TOIInput in = { proxy_of( &other->hull ), proxy_of( &fast->hull ), *other_sweep, *sweep, limit };
	float t = b2ComputeTimeOfImpact( &in ).fraction;
	for ( int tries = 0; t == 0 && tries < 2; ++tries )
	{
		if ( tries == 0 && fast->hull.count == 1 ) continue;
		in.proxyB = core_of( fast, tries == 1 );
		t = b2ComputeTimeOfImpact( &in ).fraction;
	}
	return t > 0 && t < limit ? t : limit;
}

/* Does a one-way surface that was not in the contact list block this body? */
static bool stops( const mover *fast, const item *mine, b2Transform start, const item *it )
{
	if ( sensor( it ) || sensor( mine ) || !layers_meet( &mine->surface, &it->surface ) ) return false;
	if ( !one_way_pair( it ) ) return true;
	if ( fast->flags & UB_DROP ) return false;
	return one_way_depth( it, b2Transform_identity, &mine->hull, start, V( it->surface.one_way, 1 ) ) <= 2 * SLOP;
}

static b2Sweep sweep_of( const mover *b, const velocities *m, b2Vec2 origin )
{
	/* Relative to a nearby origin, which keeps precision far from zero. */
	b2Sweep s;
	s.localCenter = b->local_center;
	s.c1 = b2Sub( b->center, origin );
	s.c2 = b2Add( s.c1, m->dp );
	s.q1 = b->xf.q;
	s.q2 = b2NormalizeRot( b2MulRot( m->dq, b->xf.q ) );
	return s;
}

static void sweep_body( work *w, int index, const int *heads, const int *nexts )
{
	mover *b = w->g.bodies + index;
	velocities *m = w->motion + index;
	b2Sweep sweep = sweep_of( b, m, b->center );
	bool bullet = ( b->flags & UB_BULLET ) != 0;
	float limit = 1;
	for ( int link = heads[index]; link >= 0; link = nexts[link] )
	{
		const ub_contact *c = w->contacts + ( link >> 1 );
		if ( c->flags & ( UB_IGNORE | UB_TRIGGER ) || c->item_a < 0 ) continue;
		if ( ( c->state & ONE_WAY ) && !( c->state & ONE_WAY_SOLID ) ) continue;
		if ( c->state & CLIMBING ) continue;
		int o = ( link & 1 ) ? c->body_a : c->body_b;
		const mover *ob = w->g.bodies + o;
		/* Moving things are only swept against each other for bullets, because
		   being stopped by something that then moves away looks wrong. */
		if ( !( ob->flags & UB_STATIC ) && ( !bullet || ( ob->flags & UB_BULLET ) ) && !( c->state & ONE_WAY ) ) continue;
		const item *mine = ( link & 1 ) ? second_item( w, c ) : w->g.items + c->item_a;
		const item *it = ( link & 1 ) ? w->g.items + c->item_a : second_item( w, c );
		b2Sweep other = sweep_of( ob, w->motion + o, b->center );
		limit = sweep_pair( mine, &sweep, it, &other, limit );
	}

	/* If something knocked it further than expected, look again along the way. */
	b2Transform end = b2GetSweepTransform( &sweep, 1 );
	end.p = b2Add( end.p, b->center );
	b2AABB box = { { FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX } };
	for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
		box = b2AABB_Union( box, b2AABB_Union( w->g.items[k].box, hull_box( &w->g.items[k].hull, end ) ) );
	if ( !b2AABB_Contains( b->reach, box ) )
	{
		const item *items = w->level->items;
		b2Sweep still = { { 0, 0 }, b2Neg( b->center ), b2Neg( b->center ), b2Rot_identity, b2Rot_identity };
		walk q;
		walk_begin( &q, w->level->nodes, w->level->node_count, box );
		for ( int i; ( i = walk_next( &q ) ) >= 0; )
			for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
			{
				const item *mine = w->g.items + k;
				if ( b2AABB_Overlaps( w->boxes[k], items[i].box ) ) continue; /* was in the list */
				if ( stops( b, mine, b->xf, items + i ) ) limit = sweep_pair( mine, &sweep, items + i, &still, limit );
			}
		walk_begin( &q, w->nodes, w->node_count, box );
		for ( int i; ( i = walk_next( &q ) ) >= 0; )
		{
			int o = w->g.items[i].body;
			const mover *ob = w->g.bodies + o;
			if ( o == index || !( ob->flags & UB_STATIC ) ) continue;
			for ( int k = b->first_item; k < b->first_item + b->item_count; ++k )
			{
				const item *mine = w->g.items + k;
				if ( b2AABB_Overlaps( w->boxes[k], w->boxes[i] ) || one_way_pair( w->g.items + i ) ) continue;
				if ( w->joint_count > 0 && joints_forbid( w, index, o ) ) continue;
				b2Sweep other = sweep_of( ob, w->motion + o, b->center );
				if ( stops( b, mine, b->xf, w->g.items + i ) ) limit = sweep_pair( mine, &sweep, w->g.items + i, &other, limit );
			}
		}
	}
	b->toi = limit < 1;
	if ( limit < 1 )
	{
		b2Rot q = b2NLerp( sweep.q1, sweep.q2, limit );
		m->dp = b2MulSV( limit, m->dp );
		m->dq = b2InvMulRot( sweep.q1, q );
		/* It lost some of the step, so take back that part of gravity. */
		m->v = b2MulAdd( m->v, -( 1 - limit ) * w->dt * b->gravity_scale, w->gravity );
	}
}

/* =================================================================== solve */

static int find_root( mover *bodies, int i )
{
	while ( bodies[i].parent != i )
	{
		bodies[i].parent = bodies[bodies[i].parent].parent;
		i = bodies[i].parent;
	}
	return i;
}

static void join_islands( mover *bodies, int a, int b )
{
	a = find_root( bodies, a );
	b = find_root( bodies, b );
	if ( a < b ) bodies[b].parent = a;
	else bodies[a].parent = b;
}

ub_result ub_solve( void *memory, const ub_scene *scene )
{
	header *head = memory;
	if ( head->magic != MAGIC || head->self != memory ) return bad( "call ub_find_contacts first, and do not move the memory in between", 0 );
	work *w = (work *)( (char *)memory + head->work );
	mover *bodies = w->g.bodies;
	int n = w->g.count;
	arena mem = w->mem;
	const ub_bodies *in = &scene->bodies;

	/* You may have changed velocities. */
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		velocities *m = w->motion + i;
		if ( ( b->flags & UB_STATIC ) || !b->active ) continue;
		float vel[2];
		read2( in->velocity, b->index, vel );
		float spin = read1( in->spin, b->index, 0 );
		if ( !finite1( vel[0] + vel[1] + spin ) )
		{
			/* Carry on with the velocity it had, which also mends yours. */
			complain( &w->g, "a velocity was made infinite or not a number before ub_solve, so the change was ignored", b->name );
			continue;
		}
		m->v = ( b2Vec2 ){ vel[0] * w->to_m, vel[1] * w->to_m };
		m->w = b->moves && b->inv_inertia == 0 ? 0 : spin;
	}

	/* Contacts between two moving bodies go first and the ones that cannot give
	   way go last, so the ground has the final say. */
	w->joined = TAKE( &mem, joined, w->contact_count );
	int joined_count = 0;
	bool bouncy = false;
	for ( int pass = 0; pass < 2; ++pass )
		for ( int i = 0; i < w->contact_count; ++i )
		{
			ub_contact *c = w->contacts + i;
			if ( c->count == 0 || c->item_a < 0 || ( c->flags & ( UB_IGNORE | UB_TRIGGER ) ) ) continue;
			if ( ( bodies[c->body_a].moves && bodies[c->body_b].moves ) != ( pass == 0 ) ) continue;
			prepare_contact( w, w->joined + joined_count++, i, &bouncy );
		}
	joined *js = w->joined;
	int joint_count = 0;
	for ( int i = 0; i < w->joint_count; ++i )
	{
		jointed *j = w->joints + i;
		const mover *a = bodies + j->a, *b = bodies + j->b;
		if ( ( a->moves && !asleep( a ) ) || ( b->moves && !asleep( b ) ) ) prepare_joint( w, j ), ++joint_count;
	}
#define EACH_JOINT( call )                                                                                             \
	for ( int i = 0; joint_count > 0 && i < w->joint_count; ++i )                                                      \
	{                                                                                                                  \
		jointed *j = w->joints + i;                                                                                    \
		const mover *a = bodies + j->a, *b = bodies + j->b;                                                             \
		if ( ( a->moves && !asleep( a ) ) || ( b->moves && !asleep( b ) ) ) call;                                      \
	}

	float h = w->h, max_spin = B2_MAX_ROTATION / w->dt;
	for ( int step = 0; step < w->substeps; ++step )
	{
		for ( int i = 0; i < n; ++i )
		{
			mover *b = bodies + i;
			velocities *m = w->motion + i;
			if ( !b->moves || asleep( b ) ) continue;
			b2Vec2 dv = b2Add( b2MulSV( h * b->inv_mass, b->force ), b2MulSV( h * b->gravity_scale, w->gravity ) );
			m->v = b2MulAdd( dv, 1 / ( 1 + h * b->drag ), m->v );
			m->w = h * b->inv_inertia * b->torque + m->w / ( 1 + h * b->spin_drag );
		}
		EACH_JOINT( warm_joint( w, j ) )
		warm_contacts( w, js, joined_count );
		EACH_JOINT( solve_joint( w, j, true ) )
		push_contacts( w, js, joined_count );
		for ( int i = 0; i < n; ++i )
		{
			velocities *m = w->motion + i;
			if ( !bodies[i].active || ( bodies[i].flags & UB_STATIC ) ) continue;
			float speed = b2Length( m->v );
			if ( speed > MAX_SPEED ) m->v = b2MulSV( MAX_SPEED / speed, m->v );
			m->w = b2ClampFloat( m->w, -max_spin, max_spin );
			m->dp = b2MulAdd( m->dp, h, m->v );
			m->dq = b2IntegrateRotation( m->dq, h * m->w );
		}
		EACH_JOINT( solve_joint( w, j, false ) )
		solve_contacts( w, js, joined_count );
	}
	for ( int i = 0; bouncy && i < 2; ++i ) bounce_contacts( w, js, joined_count );
#undef EACH_JOINT

	/* Store impulses. */
	for ( int i = 0; i < joined_count; ++i )
	{
		const joined *j = js + i;
		ub_contact *c = w->contacts + j->contact;
		c->warm_roll = j->roll_impulse;
		c->hit_speed = 0;
		for ( int k = 0; k < j->count; ++k )
		{
			c->points[k].warm_normal = j->p[k].normal;
			c->points[k].warm_tangent = j->p[k].tangent;
			c->points[k].impulse = j->p[k].total * w->upm;
			if ( j->p[k].total > 0 ) c->hit_speed = b2MaxFloat( c->hit_speed, -j->p[k].approach * w->upm );
		}
	}

	/* Sweep. First list each body's contacts. The joined array has done its
	   job, so its memory is free to use for this. */
	mem = w->mem;
	int *heads = TAKE( &mem, int, n + 1 ), *nexts = TAKE( &mem, int, 2 * w->contact_count + 1 );
	for ( int i = 0; i <= n; ++i ) heads[i] = -1;
	for ( int i = w->contact_count - 1; i >= 0; --i )
	{
		ub_contact *c = w->contacts + i;
		if ( c->body_a >= 0 ) nexts[2 * i] = heads[c->body_a], heads[c->body_a] = 2 * i;
		if ( c->body_b >= 0 ) nexts[2 * i + 1] = heads[c->body_b], heads[c->body_b] = 2 * i + 1;
		if ( ( c->state & ONE_WAY_SOLID ) && c->item_a >= 0 && !( c->flags & UB_IGNORE ) )
			bodies[c->body_a].sweep = bodies[c->body_b].sweep = true;
	}
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		velocities *m = w->motion + i;
		b->toi = false;
		if ( !b->moves || asleep( b ) || b->item_count == 0 ) continue;
		float speed = b2Length( m->v ) + b2AbsFloat( m->w ) * b->max_extent;
		float moved = b2Length( m->dp ) + b2AbsFloat( m->dq.s ) * b->max_extent;
		float restless = b2MaxFloat( speed, 0.5f * moved / w->dt );
		if ( restless > SLEEP_SPEED || w->no_sleep || ( b->flags & UB_NEVER_SLEEP ) || b->force.x != 0 || b->force.y != 0 || b->torque != 0 )
			b->sleep_time = 0;
		else b->sleep_time += w->dt;
		bool fast = b2MaxFloat( moved, speed * w->dt ) > 0.5f * b->min_extent;
		if ( !w->no_continuous && ( fast || ( b->sweep && moved > SLOP ) ) ) sweep_body( w, i, heads, nexts );
	}

	/* Sleep. Bodies in contact or joined nod off together or not at all. */
	for ( int i = 0; i < n; ++i ) bodies[i].parent = i;
	for ( int i = 0; i < w->contact_count + w->joint_count; ++i )
	{
		int a, b;
		if ( i < w->contact_count )
		{
			const ub_contact *c = w->contacts + i;
			if ( !( c->flags & UB_TOUCHING ) || ( c->flags & ( UB_IGNORE | UB_TRIGGER ) ) || c->item_a < 0 ) continue;
			a = c->body_a;
			b = c->body_b;
		}
		else
		{
			const jointed *j = w->joints + ( i - w->contact_count );
			if ( j->j->kind == UB_NO_COLLIDE ) continue;
			a = j->a;
			b = j->b;
		}
		mover *ba = bodies + a, *bb = bodies + b;
		if ( ba->moves && bb->moves ) join_islands( bodies, a, b );
		/* Riding something that is moving keeps you awake. */
		else if ( ba->moves && bb->active ) ba->sleep_time = 0;
		else if ( bb->moves && ba->active ) bb->sleep_time = 0;
	}
	for ( int i = 0; i < n; ++i )
	{
		int root = find_root( bodies, i );
		if ( bodies[i].moves && !asleep( bodies + i ) ) bodies[root].sleep_time = b2MinFloat( bodies[root].sleep_time, bodies[i].sleep_time );
	}

	/* Scatter. From here on nothing can fail. */
	mem = w->mem;
	old_body *keep = TAKE( &mem, old_body, n );
	int awake = 0;
	for ( int i = 0; i < n; ++i )
	{
		mover *b = bodies + i;
		velocities *m = w->motion + i;
		old_body *o = keep + i;
		UB_MEMSET( o, 0, sizeof *o );
		int root = find_root( bodies, i );
		bool was_asleep = asleep( b );
		if ( b->moves && ( was_asleep || bodies[root].sleep_time >= TIME_TO_SLEEP ) ) b->island = (u32)root + 1;
		else b->island = 0;
		bool sleeping = b->island != 0;
		awake += b->moves && !sleeping;
		o->name = b->name;
		o->hash = b->hash;
		o->island = b->island;
		o->sleep_time = b->sleep_time;
		o->toi = b->toi;
		UB_MEMCPY( o->pos, b->in_pos, sizeof o->pos );
		UB_MEMCPY( o->vel, b->in_vel, sizeof o->vel );
		o->angle = b->in_angle;
		o->spin = b->in_spin;
		if ( ( b->flags & UB_STATIC ) || !b->active || was_asleep ) continue;

		/* Add how far it moved to exactly what you gave us, so a body at rest
		   does not creep and an angle keeps counting past a full turn. */
		b2Rot q = b2NormalizeRot( b2MulRot( m->dq, b->xf.q ) );
		b2Vec2 origin_shift = b2Sub( b2RotateVector( b->xf.q, b->local_center ), b2RotateVector( q, b->local_center ) );
		b2Vec2 shift = b2Add( m->dp, origin_shift );
		if ( m->dq.s == 0 ) shift = m->dp;
		o->pos[0] += shift.x * w->upm;
		o->pos[1] += shift.y * w->upm;
		write2( in->position, b->index, o->pos[0], o->pos[1] );
		if ( in->angle.at && m->dq.s != 0 )
		{
			o->angle += UB_ATAN2F( m->dq.s, m->dq.c );
			write1( in->angle, b->index, o->angle );
		}
		if ( !b->moves ) continue; /* a kinematic body's velocity is yours */
		if ( sleeping ) m->v = b2Vec2_zero, m->w = 0;
		o->vel[0] = m->v.x * w->upm;
		o->vel[1] = m->v.y * w->upm;
		write2( in->velocity, b->index, o->vel[0], o->vel[1] );
		if ( in->spin.at )
		{
			o->spin = m->w;
			write1( in->spin, b->index, o->spin );
		}
	}
	old_joint *keep_joints = TAKE( &mem, old_joint, w->joint_count );
	for ( int i = 0; i < w->joint_count; ++i )
	{
		jointed *j = w->joints + i;
		old_joint *o = keep_joints + i;
		UB_MEMSET( o, 0, sizeof *o );
		o->a = j->j->a;
		o->b = j->j->b;
		o->kind = (u32)j->j->kind;
		o->key = j->j->key;
		o->hash = j->hash;
		UB_MEMCPY( o->impulse, j->imp, sizeof o->impulse );
		if ( !asleep( bodies + j->a ) || !asleep( bodies + j->b ) ) report_joint( w, j );
	}
	ub_contact *keep_contacts = TAKE( &mem, ub_contact, w->contact_count );
	int shown = 0, hidden = 0;
	for ( int pass = 0; pass < 2; ++pass )
		for ( int i = 0; i < w->contact_count; ++i )
		{
			ub_contact *c = w->contacts + i;
			if ( pass == 0 && ( c->flags & UB_IGNORE ) )
			{
				/* You said it is not touching, so it is not. */
				int o = find_old_contact( w, c->a, c->b, c->shape_a, c->shape_b );
				bool was = o >= 0 && ( w->old_contacts[o].flags & UB_TOUCHING );
				c->flags = ( c->flags & UB_TRIGGER ) | ( was ? UB_ENDED : 0u );
				c->count = 0;
				if ( c->state & ONE_WAY ) c->state = ONE_WAY | ONE_WAY_DROPPED;
			}
			bool show = ( c->flags & ( UB_TOUCHING | UB_ENDED ) ) != 0;
			if ( show != ( pass == 0 ) || ( !show && ( c->state & ( ONE_WAY_SOLID | ONE_WAY_DROPPED ) ) == 0 ) ) continue;
			keep_contacts[shown + hidden] = *c;
			if ( show ) ++shown;
			else ++hidden;
		}

	/* Move what we keep to the front of the block, ready for next time. It was
	   built further along, so nothing is overwritten before it is read. */
	char *base = memory;
	size_t at = ( sizeof *head + 15 ) & ~(size_t)15;
	size_t sizes[3] = { sizeof( old_body ) * (size_t)n, sizeof( old_joint ) * (size_t)w->joint_count,
	                    sizeof( ub_contact ) * (size_t)( shown + hidden ) };
	const void *from[3] = { keep, keep_joints, keep_contacts };
	size_t offsets[3];
	u32 settings = w->settings, level_stamp = w->level->stamp;
	ub_result r = { 0 };
	r.bytes_needed = w->mem.used + solve_bytes( n, w->joint_count, w->contact_count );
	r.skipped_joints = w->skipped;
	r.skipped_bodies = w->g.skipped;
	r.problem = w->g.problem;
	r.bad_body = w->g.bad;
	r.awake_count = awake;
	int kept_joints = w->joint_count;
	for ( int i = 0; i < 3; ++i ) /* w is overwritten here */
	{
		offsets[i] = at;
		UB_MEMMOVE( base + at, from[i], sizes[i] );
		at += ( sizes[i] + 15 ) & ~(size_t)15;
	}
	head->bodies = offsets[0];
	head->joints = offsets[1];
	head->contacts = offsets[2];
	head->used = at;
	head->body_count = n;
	head->joint_count = kept_joints;
	head->contact_count = shown;
	head->hidden_count = hidden;
	head->settings = settings;
	head->level_stamp = level_stamp;
	head->self = NULL;
	r.contacts = (ub_contact *)( base + offsets[2] );
	r.contact_count = shown;
	return r;
}

ub_result ub_step( void *memory, size_t bytes, const ub_scene *scene, float dt )
{
	ub_result r = ub_find_contacts( memory, bytes, scene, dt );
	return r.status == UB_OK ? ub_solve( memory, scene ) : r;
}

ub_vec2 ub_velocity_to( ub_vec2 from, ub_vec2 to, float dt )
{
	return ( ub_vec2 ){ ( to.x - from.x ) / dt, ( to.y - from.y ) / dt };
}
