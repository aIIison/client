#include "signature_patch.h"

#include "pattern.h"
#include "signature.h"

namespace p2sr {

	bool signature_patch( const char* signature, std::size_t offset, const std::vector< std::uint8_t >& replacement,
	                      std::vector< std::uint8_t >& original ) {
		original.clear( );

		if( !signature || replacement.empty( ) )
			return false;

		// does the replacement fit into the signature there?
		const pattern::bytes_t site = pattern::parse( parse_marks( signature ).m_bytes );
		if( offset > site.size( ) || replacement.size( ) > site.size( ) - offset )
			return false;

		// take what stands there. an open byte can't be checked.
		for( std::size_t index = 0; index < replacement.size( ); ++index ) {
			if( site[ offset + index ].m_wildcard ) {
				original.clear( );
				return false;
			}

			original.push_back( site[ offset + index ].m_value );
		}

		return true;
	}

}
