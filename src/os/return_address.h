#pragma once

// the address the current function returns to: who called a hook.
#if defined( _MSC_VER )
#include <intrin.h>
#define P2SR_RETURN_ADDRESS( ) _ReturnAddress( )
#else
#define P2SR_RETURN_ADDRESS( ) __builtin_return_address( 0 )
#endif
