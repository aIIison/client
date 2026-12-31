#include "map_picture.h"

#include "files.h"
#include "map_files.h"
#include "text.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace p2sr::workshop {
	namespace {
		// up to here a pixel's brightest channel stays as it is, and above it rises only a third as fast: white ends at
		// 153. all three channels go down alike, so the hue stays.
		constexpr std::int32_t light{ 102 };

		void dim_light_parts( image_t& picture ) noexcept {
			for( std::size_t pixel = 0; pixel < picture.m_pixels.size( ); pixel += 4 ) {
				std::uint8_t* const colors    = &picture.m_pixels[ pixel ];
				const std::int32_t  brightest = std::max( { colors[ 0 ], colors[ 1 ], colors[ 2 ] } );

				if( brightest <= light )
					continue;

				const std::int32_t dimmed = light + ( brightest - light ) / 3;

				for( std::size_t channel = 0; channel < 3; ++channel )
					colors[ channel ] = static_cast< std::uint8_t >( colors[ channel ] * dimmed / brightest );
			}
		}
	}

	image_t picture_behind( const image_t& picture ) {
		// as much of it as 16:9 leaves, in its own pixels.
		const std::int32_t width  = std::min( { picture.m_width, picture.m_height * 16 / 9, behind_width } );
		image_t            behind = scaled_to_fill( picture, width, width * 9 / 16 );

		// by one of its own pixels: the smaller it is, the more of the screen that is.
		if( width < sharp_width )
			behind = blurred( std::move( behind ), 1 );

		dim_light_parts( behind );

		return behind;
	}

	bool read_behind( const std::string& file, image_t& behind ) {
		const auto* data = reinterpret_cast< const std::uint8_t* >( file.data( ) );

		image_t picture;
		if( !decode_picture( data, file.size( ), max_picture_side, picture ) )
			return false;

		premultiply_alpha( picture.m_pixels.data( ), picture.m_pixels.size( ) / 4 );
		behind = picture_behind( picture );

		return !behind.m_pixels.empty( );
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
		return !path.empty( ) && read_file( path, file, max_picture_size ) && read_behind( file, behind );
	}

	void replace_saved_picture( const std::string& own_folder, std::uint64_t number, const std::string& file ) {
		// without a folder it would look in the game's.
		if( own_folder.empty( ) )
			return;

		const std::string path = find_picture( own_folder, number );

		std::string saved;
		if( !path.empty( ) && read_file( path, saved, max_picture_size ) && saved != file )
			write_file( path, file );
	}

	void add_picture( image_t picture, char ( &source )[ 48 ] ) {
		static std::uint32_t serial{ };

		char name[ 32 ];
		std::snprintf( name, sizeof( name ), "workshop-%u", static_cast< unsigned >( ++serial ) );
		source[ 0 ] = '\0';

		if( add_ui_image( name, std::move( picture ) ) )
			ui_image_source( name, source, sizeof( source ) );
	}

	void remove_picture( const char* source ) {
		if( source[ 0 ] )
			remove_ui_image( without_folders( source ) );
	}
}
