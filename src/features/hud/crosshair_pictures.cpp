#include "crosshair_pictures.h"

#include "files.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::crosshair {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char  png_extension[]{ ".png" };
		constexpr std::size_t png_extension_length{ sizeof( png_extension ) - 1 };

		// in any case.
		bool ends_with_png( const std::string& name ) noexcept {
			if( name.size( ) <= png_extension_length )
				return false;

			const char* end = name.c_str( ) + name.size( ) - png_extension_length;

			for( std::size_t index = 0; index < png_extension_length; ++index ) {
				char character = end[ index ];
				if( character >= 'A' && character <= 'Z' )
					character = static_cast< char >( character - 'A' + 'a' );

				if( character != png_extension[ index ] )
					return false;
			}

			return true;
		}

		// a letter, a digit, a space, '-', '_' or '.'.
		bool plain_character( char character ) noexcept {
			const bool letter = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' );
			const bool digit  = character >= '0' && character <= '9';

			return letter || digit || std::strchr( " -_.", character );
		}

		void add_name( picture_names_t& list, const std::string& name ) {
			if( list.m_count >= max_pictures || !picture_name( name.c_str( ) ) )
				return;

			std::memcpy( list.m_names[ list.m_count ].data( ), name.c_str( ), name.size( ) + 1 );
			++list.m_count;
		}

		void sort_names( picture_names_t& list ) {
			std::sort( list.m_names.begin( ), list.m_names.begin( ) + static_cast< std::ptrdiff_t >( list.m_count ),
			           []( const auto& a, const auto& b ) { return std::strcmp( a.data( ), b.data( ) ) < 0; } );
		}

		// whether a folder holds every file of a set.
		bool complete_set( const fs::path& folder ) {
			std::error_code error;

			for( const auto& side : set_files ) {
				for( const char* file : side ) {
					if( !fs::is_regular_file( folder / file, error ) )
						return false;
				}
			}

			return true;
		}

		// pictures stay on whole pixels: their size and place rounded.
		std::int32_t scaled( float value, float scale ) noexcept {
			return scaled_pixels( value, scale > 0.0f ? scale : 1.0f );
		}

		// one pixel of a picture over one of the image, both straight alpha.
		void blend_pixel( std::uint8_t* to, const std::uint8_t* from, const float ( &tint )[ 4 ] ) noexcept {
			const float alpha = static_cast< float >( from[ 3 ] ) / 255.0f * tint[ 3 ];
			const float below = static_cast< float >( to[ 3 ] ) / 255.0f;

			// nothing there, nor under it.
			const float shown = alpha + below * ( 1.0f - alpha );
			if( shown <= 0.0f )
				return;

			for( int channel = 0; channel < 3; ++channel ) {
				const float over  = static_cast< float >( from[ channel ] ) * tint[ channel ] * alpha;
				const float under = static_cast< float >( to[ channel ] ) * below * ( 1.0f - alpha );
				const float value = ( over + under ) / shown;
				to[ channel ]     = static_cast< std::uint8_t >( std::clamp( value, 0.0f, 255.0f ) + 0.5f );
			}

			to[ 3 ] = static_cast< std::uint8_t >( shown * 255.0f + 0.5f );
		}
	}

	bool picture_names_t::operator==( const picture_names_t& other ) const noexcept {
		if( m_count != other.m_count )
			return false;

		for( std::size_t index = 0; index < m_count; ++index ) {
			if( std::strcmp( m_names[ index ].data( ), other.m_names[ index ].data( ) ) != 0 )
				return false;
		}

		return true;
	}

	bool picture_name( const char* name ) noexcept {
		if( !name || name[ 0 ] == '\0' || name[ 0 ] == '.' || name[ 0 ] == ' ' )
			return false;

		// that name means the shapes.
		if( std::strcmp( name, shapes_choice ) == 0 )
			return false;

		if( std::strlen( name ) > max_picture_name )
			return false;

		for( const char* at = name; *at; ++at ) {
			if( !plain_character( *at ) )
				return false;
		}

		return true;
	}

	void scan_pictures( const std::string& folder, picture_names_t& files, picture_names_t& sets ) {
		files.m_count = 0;
		sets.m_count  = 0;

		const fs::path         root = fs::u8path( folder );
		std::error_code        error;
		fs::directory_iterator entry{ root, fs::directory_options::skip_permission_denied, error };

		for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
			const std::string name = entry->path( ).filename( ).u8string( );
			std::error_code   kind;

			// a picture, or a folder with a whole set?
			if( entry->is_regular_file( kind ) && ends_with_png( name ) )
				add_name( files, name.substr( 0, name.size( ) - png_extension_length ) );
			else if( entry->is_directory( kind ) && complete_set( entry->path( ) ) )
				add_name( sets, name );
		}

		sort_names( files );
		sort_names( sets );
	}

	const char* picture_error_text( picture_error_t error ) noexcept {
		switch( error ) {
		case picture_error_t::none:
			return "";
		case picture_error_t::unreadable:
			return "it can't be read";
		case picture_error_t::not_png:
			return "it isn't a PNG file";
		case picture_error_t::too_large:
			return "it is over 256 pixels a side";
		}

		return "";
	}

	picture_error_t load_picture( const std::string& path, image_t& out ) {
		out = { };
		std::string bytes;

		if( !read_file( path, bytes, max_picture_bytes ) ) {
			// read_file refuses a file over the limit the same way as a
			// missing one; tell them apart for the toast.
			std::error_code error;
			const auto      size = fs::file_size( fs::u8path( path ), error );

			return !error && size > max_picture_bytes ? picture_error_t::too_large : picture_error_t::unreadable;
		}

		// is it a picture?
		const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		if( !png_file( data, bytes.size( ) ) || !decode_png( data, bytes.size( ), out, false ) ) {
			// a PNG over max_image_side decodes to nothing too.
			out = { };
			return picture_error_t::not_png;
		}

		// and a small one?
		if( out.m_width > max_picture_side || out.m_height > max_picture_side ) {
			out = { };
			return picture_error_t::too_large;
		}

		return picture_error_t::none;
	}

	picture_place_t centred_place( std::int32_t width, std::int32_t height, float scale ) noexcept {
		const std::int32_t shown_width  = scaled( static_cast< float >( width ), scale );
		const std::int32_t shown_height = scaled( static_cast< float >( height ), scale );

		// the centre pixel (0 to 1) lies in the middle, or just right of and
		// below it for an even size.
		return { -( shown_width / 2 ), -( shown_height / 2 ), shown_width, shown_height };
	}

	picture_place_t side_place( int side, std::int32_t width, std::int32_t height, float scale ) noexcept {
		const std::int32_t reach        = scaled( quickhud_reach, scale );
		const std::int32_t shown_width  = scaled( static_cast< float >( width ), scale );
		const std::int32_t shown_height = scaled( static_cast< float >( height ), scale );
		const std::int32_t left         = side == 0 ? -reach - shown_width : reach + 1;

		return { left, -( shown_height / 2 ), shown_width, shown_height };
	}

	std::size_t crosshair_picture_layers( std::int32_t width, std::int32_t height, const crosshair_options_t& options,
	                                      float scale, picture_layer_t* out ) noexcept {
		const float shown_scale = scale > 0.0f ? scale : 1.0f;

		// as wide as asked, or its own width.
		const bool            sized  = options.m_pixels > 0.0f && width > 0;
		const float           across = sized ? options.m_pixels / static_cast< float >( width ) : 1.0f;
		const picture_place_t place  = centred_place( width, height, shown_scale * across );

		const std::int32_t  outline = scaled_pixels( options.m_outline, shown_scale );
		const std::uint32_t black   = options.m_colour & 0xFF000000u;  // as opaque as the crosshair
		std::size_t         count   = 0;

		// the outline: a black copy to each of the eight sides.
		if( outline > 0 && black != 0 ) {
			for( std::int32_t y = -1; y <= 1; ++y ) {
				for( std::int32_t x = -1; x <= 1; ++x ) {
					if( x == 0 && y == 0 )
						continue;

					picture_layer_t& layer = out[ count++ ];
					layer.m_place          = place;
					layer.m_place.m_left += x * outline;
					layer.m_place.m_top += y * outline;
					layer.m_tint = black;
				}
			}
		}

		// the picture on top.
		out[ count++ ] = { place, options.m_colour };
		return count;
	}

	void draw_picture( const std::uint8_t* picture, std::int32_t width, std::int32_t height,
	                   const picture_place_t& place, std::int32_t side, std::uint8_t* rgba,
	                   std::uint32_t tint ) noexcept {
		if( !picture || !rgba || width <= 0 || height <= 0 || side <= 0 )
			return;

		if( place.m_width <= 0 || place.m_height <= 0 )
			return;

		// the tint's channels, 0 to 1, in the picture's order: red, green, blue, alpha.
		const float times[ 4 ]{
		    static_cast< float >( ( tint >> 16 ) & 0xFF ) / 255.0f,
		    static_cast< float >( ( tint >> 8 ) & 0xFF ) / 255.0f,
		    static_cast< float >( tint & 0xFF ) / 255.0f,
		    static_cast< float >( tint >> 24 ) / 255.0f,
		};

		// the part of its place that is inside the image.
		const std::int32_t place_left = place.m_left + side / 2;
		const std::int32_t place_top  = place.m_top + side / 2;
		const std::int32_t left       = std::max( place_left, 0 );
		const std::int32_t top        = std::max( place_top, 0 );
		const std::int32_t right      = std::min( place_left + place.m_width, side );
		const std::int32_t bottom     = std::min( place_top + place.m_height, side );

		// each pixel there takes the nearest one of the picture.
		for( std::int32_t y = top; y < bottom; ++y ) {
			const std::int32_t source_y = ( y - place_top ) * height / place.m_height;

			for( std::int32_t x = left; x < right; ++x ) {
				const std::int32_t source_x = ( x - place_left ) * width / place.m_width;
				blend_pixel( rgba + pixel_offset( x, y, side ), picture + pixel_offset( source_x, source_y, width ),
				             times );
			}
		}
	}
}
