#include "ui_image.h"

#include <stb_image.h>

#include <cstring>
#include <limits>

namespace p2sr {
	namespace {
		// stbi_image_free on scope exit.
		struct stb_pixels_t {
			stbi_uc* m_pixels{ };

			~stb_pixels_t( ) {
				if( m_pixels )
					stbi_image_free( m_pixels );
			}
		};
	}

	bool png_file( const std::uint8_t* data, std::size_t size ) noexcept {
		static constexpr std::uint8_t signature[ 8 ]{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
		return data && size >= sizeof( signature ) && std::memcmp( data, signature, sizeof( signature ) ) == 0;
	}

	bool decode_png( const std::uint8_t* data, std::size_t size, image_t& out, bool premultiplied ) {
		out = { };
		if( !png_file( data, size ) || size > static_cast< std::size_t >( std::numeric_limits< int >::max( ) ) )
			return false;

		int          width    = 0;
		int          height   = 0;
		int          channels = 0;
		stb_pixels_t pixels{ stbi_load_from_memory( data, static_cast< int >( size ), &width, &height, &channels, 4 ) };
		if( !pixels.m_pixels || width <= 0 || height <= 0 || width > max_image_side || height > max_image_side )
			return false;

		const std::size_t count = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		out.m_width             = width;
		out.m_height            = height;
		out.m_pixels.assign( pixels.m_pixels, pixels.m_pixels + count * 4 );
		if( premultiplied )
			premultiply_alpha( out.m_pixels.data( ), count );
		return true;
	}
}
