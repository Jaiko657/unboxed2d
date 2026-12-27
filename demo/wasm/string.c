#include "string.h"

#define PLAIN __attribute__( ( no_builtin ) )

PLAIN void *memcpy( void *to, const void *from, size_t n )
{
	char *p = to;
	const char *q = from;
	while ( n-- ) *p++ = *q++;
	return to;
}

PLAIN void *memmove( void *to, const void *from, size_t n )
{
	char *p = to;
	const char *q = from;
	if ( p < q ) return memcpy( to, from, n );
	while ( n-- ) p[n] = q[n];
	return to;
}

PLAIN void *memset( void *to, int value, size_t n )
{
	char *p = to;
	while ( n-- ) *p++ = (char)value;
	return to;
}

PLAIN int memcmp( const void *a, const void *b, size_t n )
{
	const unsigned char *p = a, *q = b;
	for ( ; n; --n, ++p, ++q )
		if ( *p != *q ) return *p - *q;
	return 0;
}
