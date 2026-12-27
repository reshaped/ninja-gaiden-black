#pragma once

// The Xbox's stdlib.h has these macros, the first two for C alone. The Mac's
// leaves them out.
#ifndef __cplusplus
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#define __max(a, b) (((a) > (b)) ? (a) : (b))
