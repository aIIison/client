#include "ui_image.h"

#include "vtf/vtf.h"

#include <cstring>

namespace p2sr {
	bool decode_vtf( const std::uint8_t* data, std::size_t size, image_t& out ) {
		out = { };

		sdk::VTFFileHeaderV7_2_t header;
		if( size < sizeof( header ) )
			return false;

		std::memcpy( &header, data, sizeof( header ) );
		if( std::memcmp( header.fileTypeString, "VTF", sizeof( header.fileTypeString ) ) != 0 )
			return false;

		if( header.imageFormat != sdk::IMAGE_FORMAT_DXT1 || header.numFrames != 1 )
			return false;

		// DXT1 keeps each 4 by 4 pixels in 8 bytes.
		if( header.width == 0 || header.height == 0 || header.width % 4 != 0 || header.height % 4 != 0 )
			return false;

		const std::size_t blocks = static_cast< std::size_t >( header.width / 4 ) * ( header.height / 4 );
		const std::size_t bytes  = blocks * 8;
		if( size < sizeof( header ) + bytes )
			return false;

		// the levels go from the smallest to the full picture, which ends the file.
		out.m_width  = header.width;
		out.m_height = header.height;
		out.m_dxt1   = true;
		out.m_pixels.assign( data + size - bytes, data + size );

		return true;
	}
}
