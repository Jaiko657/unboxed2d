#!/bin/sh
# Does single_header/unboxed2d.h behave in other people's files? It is compiled
# beside every name that could clash, from C++, and with the standard library
# swapped out, and has to give the same results as the three files.
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
CXX=${CXX:-c++}
OUT=build/single
STRICT="-pedantic -Wall -Wextra -Wshadow -Wconversion -Werror"
fail() { echo "single header: $1" >&2; exit 1; }
rm -rf $OUT
mkdir -p $OUT
python3 tools/single_header.py --check

# The usual way. The tests then run against it. float.txt is from the three files.
printf '#define UNBOXED2D_IMPLEMENTATION\n#include "unboxed2d.h"\n' > $OUT/plain.c
for std in c99 c11; do
	for double in "" -DUB_DOUBLE; do
		$CC -std=$std $STRICT $double -O2 -Isingle_header -c $OUT/plain.c -o $OUT/plain$double.o
	done
done
$CC -std=c11 -O2 tests/numbers.c unboxed2d.c -lm -o $OUT/numbers && $OUT/numbers > $OUT/expected.txt
for double in "" -DUB_DOUBLE; do
	$CC -std=c11 -O2 $double tests/numbers.c $OUT/plain$double.o -lm -o $OUT/numbers
	$OUT/numbers | cmp - $OUT/expected.txt
done
$CC -std=c11 -O2 tests/test.c $OUT/plain.o -lm -o $OUT/test
$OUT/test

# In a file that already uses every one of our internal names, as macros before
# and as types after, and that has included the header once already.
{
	echo '#include <float.h>'; echo '#include <math.h>'; echo '#include <stdbool.h>'
	echo '#include <stddef.h>'; echo '#include <stdint.h>'; echo '#include <string.h>'
	echo '#include "unboxed2d.h"'
	python3 tools/single_header.py --names | sed 's/.*/#define & 1 + "not yours" +/'
	echo '#define UNBOXED2D_IMPLEMENTATION'
	echo '#include "unboxed2d.h"'
	echo '#include "unboxed2d.h"'
	python3 tools/single_header.py --names | sed 's/.*/#undef &/'
	python3 tools/single_header.py --names | sed 's/.*/typedef int &;/'
} > $OUT/crowded.c
$CC -std=c99 $STRICT -Isingle_header -c $OUT/crowded.c -o $OUT/crowded.o

# Private to one file.
printf '#define UB_API static\n#define UNBOXED2D_IMPLEMENTATION\n#include "../../single_header/unboxed2d.h"\n#include "../../tests/numbers.c"\n' > $OUT/private.c
$CC -std=c11 -O2 -w $OUT/private.c -lm -o $OUT/private
$OUT/private | cmp - $OUT/expected.txt
if nm $OUT/private | grep -q ' T ub_'; then fail "UB_API static still exports something"; fi

# From C++, and a clear message if the implementation is put there.
printf '#include "unboxed2d.h"\nint main() { float n[2] = {}; ub_scene s = {}; s.bodies.position = UB_ARRAY( n ); return ub_step( 0, 0, &s, 1 ).status == UB_OK; }\n' > $OUT/user.cpp
$CXX -std=c++11 $STRICT -Isingle_header $OUT/user.cpp $OUT/plain.o -lm -o $OUT/user
$OUT/user
if $CXX -x c++ -Isingle_header -fsyntax-only $OUT/plain.c 2> $OUT/message.txt; then fail "C++ took the implementation"; fi
grep -q "in a .c file" $OUT/message.txt || fail "no clear message for C++"

# Without the standard library. Only these stand-ins may be called, and the
# memory functions, which compilers call on their own.
cat > $OUT/bare.h <<'END'
#include <stddef.h>
float my_sqrtf( float ); float my_sinf( float ); float my_cosf( float ); float my_atan2f( float, float );
void *my_memcpy( void *, const void *, size_t ); void *my_memmove( void *, const void *, size_t );
void *my_memset( void *, int, size_t ); int my_memcmp( const void *, const void *, size_t );
#define UB_SQRTF my_sqrtf
#define UB_SINF my_sinf
#define UB_COSF my_cosf
#define UB_ATAN2F my_atan2f
#define UB_MEMCPY my_memcpy
#define UB_MEMMOVE my_memmove
#define UB_MEMSET my_memset
#define UB_MEMCMP my_memcmp
END
cat > $OUT/mine.c <<'END'
#include "bare.h"
#include <math.h>
#include <string.h>
float my_sqrtf( float x ) { return sqrtf( x ); }
float my_sinf( float x ) { return sinf( x ); }
float my_cosf( float x ) { return cosf( x ); }
float my_atan2f( float y, float x ) { return atan2f( y, x ); }
void *my_memcpy( void *a, const void *b, size_t n ) { return memcpy( a, b, n ); }
void *my_memmove( void *a, const void *b, size_t n ) { return memmove( a, b, n ); }
void *my_memset( void *a, int v, size_t n ) { return memset( a, v, n ); }
int my_memcmp( const void *a, const void *b, size_t n ) { return memcmp( a, b, n ); }
END
{ echo '#include "bare.h"'; cat $OUT/plain.c; } > $OUT/bare.c
$CC -std=c99 $STRICT -ffreestanding -fno-stack-protector -O2 -Isingle_header -c $OUT/bare.c -o $OUT/bare.o
if $CC -std=c99 -ffreestanding -Isingle_header -M $OUT/bare.c | grep -E '/(math|string)\.h'; then fail "a header was included that nothing needs"; fi
if nm -u $OUT/bare.o | grep -vE '^$|:$|_?my_|_?mem(cpy|move|set|cmp)$'; then fail "it calls something else"; fi
$CC -std=c11 -O2 tests/numbers.c $OUT/bare.o $OUT/mine.c -lm -o $OUT/numbers
$OUT/numbers | cmp - $OUT/expected.txt

echo "the single header is up to date and behaves in other people's files"
