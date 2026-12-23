#include "signature_patch.h"

#include "pattern.h"

namespace p2sr {

	bool signature_patch( const char* signature, std::size_t offset, const char* replacement,
	                      std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched ) {
		original.clear( );
		patched.clear( );

		if( !signature || !replacement )
			return false;

		const pattern::bytes_t site  = pattern::parse( signature );
		const pattern::bytes_t bytes = pattern::parse( replacement );
		if( bytes.empty( ) || offset > site.size( ) || bytes.size( ) > site.size( ) - offset )
			return false;

		for( std::size_t index = 0; index < bytes.size( ); ++index ) {
			if( site[ offset + index ].m_wildcard || bytes[ index ].m_wildcard ) {
				original.clear( );
				patched.clear( );

				return false;
			}

			original.push_back( site[ offset + index ].m_value );
			patched.push_back( bytes[ index ].m_value );
		}

		return true;
	}

}
