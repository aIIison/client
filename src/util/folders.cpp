#include "folders.h"

#include <cstdint>

namespace p2sr {
	std::string path_text( const std::filesystem::path& path ) {
		try {
			return path.generic_u8string( );
		} catch( const std::system_error& ) {
			return { };
		}
	}

	std::string shown_name( const std::filesystem::path& path ) {
		const std::filesystem::path name = path.filename( );
		std::string                 text = path_text( name );
		if( !text.empty( ) )
			return text;

		for( const std::filesystem::path::value_type unit : name.native( ) )
			text += static_cast< std::uint32_t >( unit ) < 0x80 ? static_cast< char >( unit ) : '?';

		return text;
	}

	std::error_code listing_error( const std::filesystem::path& folder ) {
		std::error_code                           error;
		const std::filesystem::directory_iterator first{ folder, error };

		return error;
	}
}
