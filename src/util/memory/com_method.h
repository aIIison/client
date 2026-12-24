#pragma once

#include "abi.h"

#include <cstddef>

namespace p2sr {

	// a method of a COM interface, by its slot, as in ComMethod< &IDirect3DDevice9::Reset, 16 >. calling one needs only
	// the interface; this is for a hook in the method table that all of a class's objects share.
	template < auto method, std::size_t slot >
	class ComMethod;

	template < typename return_t, typename interface_t, typename... args_t,
	           return_t ( P2SR_STDCALL interface_t::*method )( args_t... ), std::size_t slot >
	class ComMethod< method, slot > {
	public:
		using function_fn_t = return_t( P2SR_STDCALL* )( interface_t*, args_t... );

		// its entry in the object's table.
		void** entry( interface_t* object ) const noexcept {
			return *reinterpret_cast< void*** >( object ) + slot;
		}
	};

}
