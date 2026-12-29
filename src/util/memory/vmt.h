#pragma once

#include "abi.h"

#include <cstddef>

namespace p2sr {

	// the virtual method table of an engine or COM object with no typed wrapper; null for no object.
	template < typename object_t >
	void** vmt_of( const object_t* object ) noexcept {
		return object ? *reinterpret_cast< void** const* >( object ) : nullptr;
	}

	// one entry of that table, for a hook.
	template < typename object_t >
	void** vmt_slot( object_t* object, std::size_t index ) noexcept {
		void** methods = vmt_of( object );
		return methods ? methods + index : nullptr;
	}

	// the function in one slot of an object's table, typed by the caller, which passes the object itself as the
	// first argument.
	template < typename function_t >
	function_t vfunc( const void* object, std::ptrdiff_t slot ) noexcept {
		return reinterpret_cast< function_t >( ( *static_cast< void* const* const* >( object ) )[ slot ] );
	}

	// call one virtual method of an engine object with the platform's member calling convention (os/abi.h):
	//     const bool visible = call_virtual< bool >( panel, slot, vpanel );

	// arguments are passed as deduced and by value; name the types where that would pick the wrong one, for a
	// reference or a bool/char taking an int literal:
	//     call_virtual< void, int&, int& >( engine, slot, width, height );
	template < typename return_t, typename... args_t, typename slot_t >
	return_t call_virtual( void* object, slot_t slot, args_t... arguments ) {
		using function_t          = return_t( __thiscall* )( void*, args_t... );
		const function_t function = vfunc< function_t >( object, static_cast< std::ptrdiff_t >( slot ) );

		return function( object, arguments... );
	}
}
