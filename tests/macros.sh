#!/bin/sh
# The stream macros must take what is right without a warning, and complain
# about what is wrong: in C, in C++, and with both number types.
set -u
cd "$(dirname "$0")/.."
CC=${CC:-cc}
CXX=${CXX:-c++}
failed=0

try() # expected, the assignment
{
	for double in "" -DUB_DOUBLE; do
		for compiler in "$CC -std=c99 -x c" "$CC -std=c11 -x c" "$CXX -std=c++11 -x c++" "$CXX -std=c++17 -x c++"; do
			got=fine
			$compiler $double -I. -pedantic -Wall -Wextra -Werror -fsyntax-only - > build/macros.log 2>&1 <<-END || got=refused
				#include "unboxed2d.h"
				#include <stdint.h>
				struct Vec { ub_real x, y; };
				struct Enemy { int hp; ub_real y; char *name; ub_real x; struct Vec pos; long double wide; };
				extern struct Enemy enemies[9];
				extern const struct Enemy fixed[9];
				extern struct Vec vecs[9];
				extern ub_real xs[9], ys[9], pairs[9][2];
				extern int ints[9];
				extern uint32_t ids[9];
				extern ub_surface surfaces[9];
				void f( ub_bodies *b );
				void f( ub_bodies *b ) { $2; }
			END
			if [ $got != "$1" ]; then
				echo "$got, not $1, by $compiler $double: $2"
				cat build/macros.log
				failed=1
			fi
		done
	done
}

mkdir -p build
try fine 'b->position = UB_FIELD_XY( enemies, x, y )'
try fine 'b->position = UB_FIELD_XY( enemies, pos.x, pos.y )'
try fine 'b->position = UB_FIELD_XY( vecs, x, y )'
try fine 'b->half_size = UB_FIELD_XY( fixed, x, y )'
try fine 'b->position = UB_FIELD( enemies, pos )'
try fine 'b->position = UB_ARRAY( vecs )'
try fine 'b->position = UB_ARRAY( pairs )'
try fine 'b->position = UB_XY( xs, ys )'
try fine 'b->position = UB_STREAM( xs, 8, ys )'
try fine 'b->mass = UB_ALL( &enemies[0].x )'
try fine 'b->id = UB_ARRAY( ids )'
try fine 'b->surface = UB_ALL( &surfaces[0] )'
try refused 'b->position = UB_FIELD_XY( enemies, hp, y )'
try refused 'b->position = UB_FIELD_XY( enemies, x, hp )'
try refused 'b->position = UB_FIELD_XY( enemies, x, wide )'
try refused 'b->position = UB_FIELD_XY( enemies, x, name )'
try refused 'b->position = UB_FIELD_XY( enemies, pos, y )'
try refused 'b->position = UB_XY( xs, ints )'
try refused 'b->position = UB_XY( vecs, ys )'
rm -f build/macros.log
[ $failed = 0 ] && echo "the stream macros take and refuse what they should"
exit $failed
