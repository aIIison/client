#include "startup_files.h"

#include "files.h"
#include "render/ui_image.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::loading {
	namespace {
		// the boot screen's background (screens/boot/boot.rml).
		constexpr std::uint8_t background_rgba[ 4 ]{ 0x0E, 0x0F, 0x11, 0xFF };
		constexpr std::int32_t background_side{ 16 };

		constexpr std::size_t   vtf_header_size{ 80 };
		constexpr std::uint32_t vtf_bgra8888{ 12 };

		// clamp s and t, no mip levels, no level of detail, 8-bit alpha.
		constexpr std::uint32_t vtf_flags{ 0x4 | 0x8 | 0x100 | 0x200 | 0x2000 };

		void put( std::string& out, std::size_t at, const void* value, std::size_t size ) {
			std::memcpy( out.data( ) + at, value, size );
		}

		// the engine opens it with the C library: plain ASCII only.
		bool engine_path( const std::string& path ) noexcept {
			for( const char character : path ) {
				if( static_cast< unsigned char >( character ) >= 0x80 )
					return false;
			}

			return !path.empty( );
		}

		bool exists( const std::string& path ) {
			std::error_code error;
			return std::filesystem::is_regular_file( std::filesystem::u8path( path ), error );
		}
	}

	std::string vtf_from_rgba( const std::uint8_t* rgba, std::int32_t width, std::int32_t height ) {
		if( !rgba || width <= 0 || height <= 0 )
			return { };

		// the header has 16 bits for each side.
		if( width > 0xFFFF || height > 0xFFFF )
			return { };

		const std::size_t pixels = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		std::string       out( vtf_header_size + pixels * 4, '\0' );

		// the header's values.
		const std::uint32_t version[ 2 ]{ 7, 2 };
		const std::uint32_t header_size = vtf_header_size;
		const std::uint16_t size[ 2 ]{ static_cast< std::uint16_t >( width ), static_cast< std::uint16_t >( height ) };
		const std::uint16_t frames       = 1;
		const float         reflectivity = 0.5f;
		const float         bump_scale   = 1.0f;
		const std::uint8_t  mips         = 1;
		const std::uint32_t no_low_res   = 0xFFFFFFFF;
		const std::uint16_t depth        = 1;

		// each at its place in the header.
		put( out, 0, "VTF", 4 );
		put( out, 4, version, sizeof( version ) );
		put( out, 12, &header_size, 4 );
		put( out, 16, size, sizeof( size ) );
		put( out, 20, &vtf_flags, 4 );
		put( out, 24, &frames, 2 );

		for( std::size_t index = 0; index < 3; ++index )
			put( out, 32 + index * 4, &reflectivity, 4 );

		put( out, 48, &bump_scale, 4 );
		put( out, 52, &vtf_bgra8888, 4 );
		put( out, 56, &mips, 1 );
		put( out, 57, &no_low_res, 4 );
		put( out, 63, &depth, 2 );

		// the pixels, RGBA to BGRA.
		char* pixel = out.data( ) + vtf_header_size;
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

		if( !exists( background ) ) {
			// one colour, all over.
			std::uint8_t pixels[ background_side * background_side * 4 ];

			for( std::size_t index = 0; index < sizeof( pixels ); index += 4 )
				std::memcpy( pixels + index, background_rgba, 4 );

			if( !write_file( background, vtf_from_rgba( pixels, background_side, background_side ) ) )
				return false;
		}

		if( !exists( title ) ) {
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
