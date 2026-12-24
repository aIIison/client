#pragma once

#include "exported.h"
#include "game_modules.h"
#include "interface.h"
#include "method_table.h"
#include "virtual.h"

#include <cstddef>

namespace p2sr::sdk {

	// the engine's allocator, which every module allocates through (docs/re/savestates.md). a Debug one is the SDK's
	// overload of the same name that also gets where the call is.
	class IMemAlloc final : public Interface {
	public:
		union {
			Virtual< void*( std::size_t size, const char* file, int line ), 0, windows_only > AllocDebug;
			Virtual< void*( std::size_t size ), 1, windows_only >                             Alloc;

			Virtual< void*( void* memory, std::size_t size, const char* file, int line ), 2, windows_only >
			                                                                    ReallocDebug;
			Virtual< void*( void* memory, std::size_t size ), 3, windows_only > Realloc;

			Virtual< void( void* memory, const char* file, int line ), 4, windows_only > FreeDebug;
			Virtual< void( void* memory ), 5, on_linux( 2 ) >                            Free;

			Virtual< void*( void* memory, std::size_t size, const char* file, int line ), 6, windows_only > ExpandDebug;
			Virtual< void*( void* memory, std::size_t size ), 7, windows_only >                             Expand;

			Virtual< std::size_t( void* memory ), 8, windows_only > GetSize;

			Virtual< void*( int region, std::size_t size, const char* file, int line ), 37, windows_only >
			                                                                   RegionAllocDebug;
			Virtual< void*( int region, std::size_t size ), 38, windows_only > RegionAlloc;
		};
	};
	static_assert( sizeof( IMemAlloc ) == 1, "nothing may stand before a Virtual" );

	// tier0's pointer to it (docs/re/fixes.md). nothing needs it on Windows.
	inline constexpr ExportedGlobal< IMemAlloc* > g_pMemAlloc{ tier0, nullptr, on_linux( "g_pMemAlloc" ) };

	// tier0's class of it, for the time before it has made the object. nothing needs it on Linux.
	inline MethodTable< IMemAlloc > CStdMemAlloc{ tier0, class_name( ".?AVCStdMemAlloc@@" ), on_linux( nullptr ) };

}
