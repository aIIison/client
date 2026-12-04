#pragma once

#include "interface_factory.h"
#include "module.h"

namespace p2sr::frontend {

	// one of the game's interfaces by module file name, through the module's
	// CreateInterface; null while the module isn't loaded or doesn't have it.
	template < typename interface_t >
	interface_t* find_interface( const char* module_name ) noexcept {
		if( !module_name )
			return nullptr;

		const Module module{ module_name };
		return module ? sdk::InterfaceFactory{ module }.get< interface_t >( ) : nullptr;
	}

}
