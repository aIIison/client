#include "map_picture.h"

#include "files.h"
#include "map_files.h"
#include "text.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::workshop {
	namespace {
		// about 1.4 pixels of a Gaussian blur, as wide on the screen as the chambers' (scripts/chamber_images.py).
		constexpr std::int32_t blur_radius{ 1 };

		// up to here a pixel's brightest channel stays as it is, and above it rises only a fifth as fast: white ends at
		// 102, as light as text in the middle of a page can stand on. all three channels go down alike, so the hue stays.
		constexpr std::int32_t light{ 64 };

		void dim_light_parts( image_t& picture ) noexcept {
			for( std::size_t pixel = 0; pixel < picture.m_pixels.size( ); pixel += 4 ) {
				std::uint8_t* const colors    = &picture.m_pixels[ pixel ];
				const std::int32_t  brightest = std::max( { colors[ 0 ], colors[ 1 ], colors[ 2 ] } );

				if( brightest <= light )
					continue;

				const std::int32_t dimmed = light + ( brightest - light ) / 5;

				for( std::size_t channel = 0; channel < 3; ++channel )
					colors[ channel ] = static_cast< std::uint8_t >( colors[ channel ] * dimmed / brightest );
			}
		}
	}

	image_t picture_behind( const image_t& picture ) {
		image_t behind = blurred( scaled_to_fill( picture, behind_width, behind_height ), blur_radius );
		dim_light_parts( behind );

		return behind;
	}

	bool read_picture_behind( const std::string& game_folder, const std::string& own_folder, const char* map,
	                          image_t& behind ) {
		const std::uint64_t number = map_number( map );
		if( number == 0 )
			return false;

		// the game finds its own copy of a map first.
		std::string path = find_picture( game_folder, number );
		if( path.empty( ) )
			path = find_picture( own_folder, number );

		std::string file;
		if( path.empty( ) || !read_file( path, file, max_saved_size ) )
			return false;

		image_t picture;
		if( !decode_picture( reinterpret_cast< const std::uint8_t* >( file.data( ) ), file.size( ), max_saved_side, picture ) )
			return false;

		behind = picture_behind( picture );
		return true;
	}

	void add_picture( const image_t& picture, char ( &source )[ 48 ] ) {
		static std::uint32_t serial{ };

		char name[ 32 ];
		std::snprintf( name, sizeof( name ), "workshop-%u", static_cast< unsigned >( ++serial ) );
		source[ 0 ] = '\0';

		if( add_ui_image( name, picture.m_width, picture.m_height, picture.m_pixels.data( ) ) )
			ui_image_source( name, source, sizeof( source ) );
	}

	void remove_picture( const char* source ) {
		if( source[ 0 ] )
			remove_ui_image( without_folders( source ) );
	}
}
