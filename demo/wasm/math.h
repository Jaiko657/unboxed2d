/* The few pieces of a C library that WebAssembly needs. sin, cos and atan2 come
   from the browser. */
#pragma once
float sinf( float ), cosf( float ), atan2f( float, float ), remainderf( float, float );
#define sqrtf __builtin_sqrtf
#define fabsf __builtin_fabsf
#define isfinite( x ) __builtin_isfinite( x )
#define INFINITY __builtin_inff()
