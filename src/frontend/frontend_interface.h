#pragma once

#include "interface_factory.h"
#include "module.h"

#include <cstdint>

// what the takeovers share to reach the game's own interface.
namespace p2sr::frontend {

	// how many frames pass between two looks for something of the game's that isn't there yet: a module, a panel.
	inline constexpr std::uint32_t find_interval_frames{ 60 };

	// one of the game's interfaces. null while its module isn't loaded or doesn't have it.
	template < typename interface_t >
	interface_t* find_interface( const Module& module ) noexcept {
		return module ? sdk::InterfaceFactory{ module }.get< interface_t >( ) : nullptr;
	}

}
