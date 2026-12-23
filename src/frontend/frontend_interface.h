#pragma once

#include "interface_factory.h"
#include "module.h"

#include <cstdint>

// what the takeovers share to reach the game's own interface.
namespace p2sr::frontend {

	// how many frames pass between two looks for something of the game's that isn't there yet: a module, a panel.
	inline constexpr std::uint32_t find_interval_frames{ 60 };

	// one of the game's interfaces, from the module with this file name. null while that isn't loaded or
	// doesn't have it.
	template < typename interface_t >
	interface_t* find_interface( const char* module_name ) noexcept {
		if( !module_name )
			return nullptr;

		const Module module{ module_name };
		return module ? sdk::InterfaceFactory{ module }.get< interface_t >( ) : nullptr;
	}

}
