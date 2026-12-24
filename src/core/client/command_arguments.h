#pragma once

#include "tier1/convar.h"

#include <array>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>

namespace p2sr {

	// a command's first count arguments, its name first and "" past its
	// end, the way the features' command handlers take them.
	template < std::size_t count >
	std::array< const char*, count > arguments_of( const sdk::CCommand& command ) {
		std::array< const char*, count > arguments{ };

		for( std::size_t index = 0; index < count; ++index )
			arguments[ index ] = command.Arg( static_cast< int >( index ) );

		return arguments;
	}

	inline bool argument_is( const sdk::CCommand& command, int index, const char* text ) {
		return std::strcmp( command.Arg( index ), text ) == 0;
	}

	// a file argument's path: one that isn't absolute is in the folder.
	inline std::string path_in( const std::string& folder, const char* given ) {
		return ( std::filesystem::u8path( folder ) / std::filesystem::u8path( given ) ).u8string( );
	}

}
