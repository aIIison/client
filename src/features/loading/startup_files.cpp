#include "startup_files.h"

#include "files.h"
#include "render/ui_image.h"
#include "vtf/vtf.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::loading {
	namespace {
		// the boot screen's background (screens/boot/boot.rml).
		constexpr std::uint8_t background_rgba[ 4 ]{ 0x0E, 0x0F, 0x11, 0xFF };
		constexpr std::int32_t background_side{ 16 };

		// the engine opens it with the C library: plain ASCII only.
		bool engine_path( const std::string& path ) noexcept {
			for( const char character : path ) {
				if( static_cast< unsigned char >( character ) >= 0x80 )
					return false;
			}

			return !path.empty( );
		}
	}

	std::string vtf_from_rgba( const std::uint8_t* rgba, std::int32_t width, std::int32_t height ) {
		if( !rgba || width <= 0 || height <= 0 )
			return { };

		// the header has 16 bits for each side.
		if( width > 0xFFFF || height > 0xFFFF )
			return { };

		sdk::VTFFileHeaderV7_2_t header{ };
		std::memcpy( header.fileTypeString, "VTF", sizeof( header.fileTypeString ) );
		header.version[ 0 ] = 7;
		header.version[ 1 ] = 2;
		header.headerSize   = sizeof( header );

		header.width     = static_cast< std::uint16_t >( width );
		header.height    = static_cast< std::uint16_t >( height );
		header.depth     = 1;
		header.numFrames = 1;

		header.flags = sdk::TEXTUREFLAGS_CLAMPS | sdk::TEXTUREFLAGS_CLAMPT | sdk::TEXTUREFLAGS_NOMIP |
		               sdk::TEXTUREFLAGS_NOLOD | sdk::TEXTUREFLAGS_EIGHTBITALPHA;
		header.reflectivity[ 0 ] = 0.5f;
		header.reflectivity[ 1 ] = 0.5f;
		header.reflectivity[ 2 ] = 0.5f;
		header.bumpScale         = 1.0f;

		// one level, and no small picture beside it.
		header.imageFormat       = sdk::IMAGE_FORMAT_BGRA8888;
		header.numMipLevels      = 1;
		header.lowResImageFormat = sdk::IMAGE_FORMAT_UNKNOWN;

		const std::size_t pixels = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		std::string       out( sizeof( header ) + pixels * 4, '\0' );
		std::memcpy( out.data( ), &header, sizeof( header ) );

		// the pixels, RGBA to BGRA.
		char* pixel = out.data( ) + sizeof( header );
		for( std::size_t index = 0; index < pixels; ++index, pixel += 4, rgba += 4 ) {
			pixel[ 0 ] = static_cast< char >( rgba[ 2 ] );
			pixel[ 1 ] = static_cast< char >( rgba[ 1 ] );
			pixel[ 2 ] = static_cast< char >( rgba[ 0 ] );
			pixel[ 3 ] = static_cast< char >( rgba[ 3 ] );
		}

		return out;
	}

	bool prepare_startup_files( const std::string& title_png, const std::string& folder, startup_files_t& out ) {
		out = { };
		std::string png;

		// without the mark, or in a folder the engine can't open, there is no picture.
		if( !read_file( title_png, png ) || !engine_path( folder ) )
			return false;

		// named after the mark, so a changed one is written again.
		char name[ 48 ];
		std::snprintf( name, sizeof( name ), "/startup_title_%08x.vtf",
		               static_cast< unsigned >( crc32( png.data( ), png.size( ) ) ) );
		const std::string background = folder + "/startup_background.vtf";
		const std::string title      = folder + name;

		// write what isn't there yet.
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( folder ), error );

		if( !file_exists( background ) ) {
			// one colour, all over.
			std::uint8_t pixels[ background_side * background_side * 4 ];

			for( std::size_t index = 0; index < sizeof( pixels ); index += 4 )
				std::memcpy( pixels + index, background_rgba, 4 );

			if( !write_file( background, vtf_from_rgba( pixels, background_side, background_side ) ) )
				return false;
		}

		if( !file_exists( title ) ) {
			const auto* data = reinterpret_cast< const std::uint8_t* >( png.data( ) );
			image_t     image;
			if( !decode_png( data, png.size( ), image, false ) )
				return false;

			if( !write_file( title, vtf_from_rgba( image.m_pixels.data( ), image.m_width, image.m_height ) ) )
				return false;
		}

		out.m_background = background;
		out.m_title      = title;

		return true;
	}

}
