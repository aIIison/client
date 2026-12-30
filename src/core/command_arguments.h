#pragma once

#include "tier1/convar.h"

#include <array>
#include <cstddef>
#include <cstdlib>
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

	inline std::size_t number_argument( const sdk::CCommand& command, int index ) {
		return std::strtoul( command.Arg( index ), nullptr, 10 );
	}

	// the command's words from first on, with a space between them.
	inline std::string words_from( const sdk::CCommand& command, int first ) {
		std::string text;

		for( int index = first; index < command.ArgC( ); ++index ) {
			if( index > first )
				text += " ";

			text += command.Arg( index );
		}

		return text;
	}

	// a file argument's path: one that isn't absolute is in the folder.
	inline std::string path_in( const std::string& folder, const char* given ) {
		return ( std::filesystem::u8path( folder ) / std::filesystem::u8path( given ) ).u8string( );
	}

}
