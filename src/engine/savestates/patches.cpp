#include "patches.h"

#include "detour.h"
#include "hook.h"
#include "os.h"
#include "x86.h"

#include <cstdint>
#include <cstring>
#include <new>

namespace p2sr::savestates {

	bool patch_slot( void** slot, void* replacement, void** original ) {
		if( !slot || !replacement )
			return false;

		void* const previous = *slot;
		// never destroyed: its destructor would undo the patch.
		auto* hook = new( std::nothrow ) VmtHook{ };
		if( !hook || !hook->install( slot, replacement ) )
			return false;

		if( original )
			*original = previous;
		return true;
	}

	bool detour( Detour& hook, void* function, void* replacement ) {
		auto* code = static_cast< std::uint8_t* >( function );
		// a jump thunk inside the same module leads to the function; a jump
		// to another module is someone's hook, which the prologue check below
		// refuses.
		for( int step = 0; code && step < 4 && code[ 0 ] == 0xe9; ++step ) {
			std::int32_t relative{ };
			std::memcpy( &relative, code + 1, sizeof( relative ) );
			std::uint8_t* next = code + 5 + relative;
			if( os::module_containing( next ) != os::module_containing( code ) )
				break;
			code = next;
		}

		const std::size_t prologue = x86::movable_prologue( code, Detour::min_prologue, Detour::max_prologue );
		return prologue && hook.install( code, prologue, replacement );
	}

}
