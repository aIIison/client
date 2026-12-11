#pragma once

#include "abi.h"

#include <cstddef>

namespace p2sr {

	// return the live VMT of an engine or COM object with no typed wrapper.
	template < typename object_t >
	void** vmt_of( object_t* object ) noexcept {
		return object ? *reinterpret_cast< void*** >( object ) : nullptr;
	}

	// keep slot arithmetic at the boundary where a hook actually needs it.
	template < typename object_t >
	void** vmt_slot( object_t* object, std::size_t index ) noexcept {
		void** methods = vmt_of( object );
		return methods ? methods + index : nullptr;
	}

	// the current target of one slot of an object's live VMT, typed by the
	// caller, which passes the object itself as the first argument.
	template < typename function_t >
	function_t vfunc( const void* object, std::ptrdiff_t slot ) noexcept {
		return reinterpret_cast< function_t >( ( *static_cast< void* const* const* >( object ) )[ slot ] );
	}

	// call one virtual method of an engine object with the platform's member
	// calling convention (os/abi.h), naming the return and argument types once:
	//     const bool visible = call_virtual< bool >( panel, slot, vpanel );
	// arguments are passed as deduced and by value; name the types where that
	// would pick the wrong one, for a reference or a bool/char taking an int
	// literal:  call_virtual< void, int&, int& >( engine, slot, width, height ).
	// the object is passed as the first argument, so write it once.
	template < typename return_t, typename... args_t, typename slot_t >
	return_t call_virtual( void* object, slot_t slot, args_t... arguments ) {
		using function_t = return_t( P2SR_THISCALL* )( void*, args_t... );
		return vfunc< function_t >( object, static_cast< std::ptrdiff_t >( slot ) )( object, arguments... );
	}

}
