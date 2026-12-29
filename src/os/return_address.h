#pragma once

// _ReturnAddress( ): the address the current function returns to, so who called a hook. MSVC has it.
#if defined( _MSC_VER )
#include <intrin.h>
#else
#define _ReturnAddress( ) __builtin_return_address( 0 )
#endif
