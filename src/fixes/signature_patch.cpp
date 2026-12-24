#include "signature_patch.h"

#include "pattern.h"
#include "signature.h"

namespace p2sr {

	bool signature_patch( const char* signature, std::size_t offset, const char* replacement,
	                      std::vector< std::uint8_t >& original, std::vector< std::uint8_t >& patched ) {
		// whatever goes wrong, both stay empty.
		original.clear( );
		patched.clear( );

		if( !signature || !replacement )
			return false;

		// does the replacement fit into the signature there?
		const pattern::bytes_t site  = pattern::parse( parse_marks( signature ).m_bytes );
		const pattern::bytes_t bytes = pattern::parse( replacement );
		if( bytes.empty( ) || offset > site.size( ) || bytes.size( ) > site.size( ) - offset )
			return false;

		// take both byte by byte. an open byte can't be checked or written.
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
