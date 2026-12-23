#include "crosshair_pictures.h"

#include "files.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace p2sr::crosshair {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char png_extension[]{ ".png" };

		bool ends_with_png( const std::string& name ) noexcept {
			const std::size_t length = sizeof( png_extension ) - 1;
			if( name.size( ) <= length )
				return false;

			for( std::size_t index = 0; index < length; ++index ) {
				char character = name[ name.size( ) - length + index ];
				if( character >= 'A' && character <= 'Z' )
					character = static_cast< char >( character - 'A' + 'a' );

				if( character != png_extension[ index ] )
					return false;
			}

			return true;
		}

		void add_name( std::array< std::array< char, max_picture_name + 1 >, max_pictures >& names, std::size_t& count,
		               const std::string& name ) {
			if( count >= max_pictures || !picture_name( name.c_str( ) ) )
				return;

			std::memcpy( names[ count ].data( ), name.c_str( ), name.size( ) + 1 );
			++count;
		}

		void sort_names( picture_names_t& list ) {
			std::sort( list.m_names.begin( ), list.m_names.begin( ) + static_cast< std::ptrdiff_t >( list.m_count ),
			           []( const auto& a, const auto& b ) { return std::strcmp( a.data( ), b.data( ) ) < 0; } );
		}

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
		if( !name || name[ 0 ] == '\0' || name[ 0 ] == '.' || name[ 0 ] == ' ' ||
		    std::strcmp( name, shapes_choice ) == 0 )
			return false;

		std::size_t length = 0;
		for( const char* at = name; *at; ++at, ++length ) {
			const char character = *at;

			const bool plain = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) ||
			                   ( character >= '0' && character <= '9' ) || character == ' ' || character == '-' ||
			                   character == '_' || character == '.';
			if( !plain || length >= max_picture_name )
				return false;
		}

		return true;
	}

	void scan_pictures( const std::string& folder, picture_names_t& files, picture_names_t& sets ) {
		files.m_count = 0;
		sets.m_count  = 0;
		std::error_code error;

		const fs::path root = fs::u8path( folder );
		for( fs::directory_iterator it{ root, fs::directory_options::skip_permission_denied, error }, end;
		     !error && it != end; it.increment( error ) ) {
			const std::string name = it->path( ).filename( ).u8string( );
			std::error_code   kind;

			if( it->is_regular_file( kind ) && ends_with_png( name ) )
				add_name( files.m_names, files.m_count,
				          name.substr( 0, name.size( ) - ( sizeof( png_extension ) - 1 ) ) );
			else if( it->is_directory( kind ) && complete_set( it->path( ) ) )
				add_name( sets.m_names, sets.m_count, name );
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

		const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
		if( !png_file( data, bytes.size( ) ) || !decode_png( data, bytes.size( ), out, false ) ) {
			// a PNG over max_image_side decodes to nothing too.
			out = { };
			return picture_error_t::not_png;
		}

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
		const float across = options.m_pixels > 0.0f && width > 0 ? options.m_pixels / static_cast< float >( width )
		                                                          : 1.0f;
		const picture_place_t place   = centred_place( width, height, ( scale > 0.0f ? scale : 1.0f ) * across );
		const std::int32_t    outline = scaled_pixels( options.m_outline, scale > 0.0f ? scale : 1.0f );
		std::size_t           count   = 0;

		if( outline > 0 && ( options.m_colour >> 24 ) != 0 ) {
			for( std::int32_t y = -1; y <= 1; ++y ) {
				for( std::int32_t x = -1; x <= 1; ++x ) {
					if( x != 0 || y != 0 )
						out[ count++ ] = {
						    { place.m_left + x * outline, place.m_top + y * outline, place.m_width, place.m_height },
						    options.m_colour & 0xFF000000u };
				}
			}
		}

		out[ count++ ] = { place, options.m_colour };
		return count;
	}

	void draw_picture( const std::uint8_t* picture, std::int32_t width, std::int32_t height,
	                   const picture_place_t& place, std::int32_t side, std::uint8_t* rgba,
	                   std::uint32_t tint ) noexcept {
		if( !picture || !rgba || width <= 0 || height <= 0 || side <= 0 || place.m_width <= 0 || place.m_height <= 0 )
			return;

		// the tint's channels, 0 to 1, in the picture's order: red, green, blue, alpha.
		const float        times[ 4 ]{ static_cast< float >( ( tint >> 16 ) & 0xFF ) / 255.0f,
		                               static_cast< float >( ( tint >> 8 ) & 0xFF ) / 255.0f,
		                               static_cast< float >( tint & 0xFF ) / 255.0f,
		                               static_cast< float >( tint >> 24 ) / 255.0f };
		const std::int32_t centre = side / 2;
		const std::int32_t left   = std::max( place.m_left + centre, 0 );
		const std::int32_t top    = std::max( place.m_top + centre, 0 );
		const std::int32_t right  = std::min( place.m_left + place.m_width + centre, side );

		const std::int32_t bottom = std::min( place.m_top + place.m_height + centre, side );
		for( std::int32_t y = top; y < bottom; ++y ) {
			const std::int32_t source_y = ( y - place.m_top - centre ) * height / place.m_height;

			for( std::int32_t x = left; x < right; ++x ) {
				const std::int32_t  source_x = ( x - place.m_left - centre ) * width / place.m_width;
				const std::uint8_t* from =
				    picture + ( static_cast< std::size_t >( source_y ) * static_cast< std::size_t >( width ) +
				                static_cast< std::size_t >( source_x ) ) *
				                  4;
				std::uint8_t* to = rgba + ( static_cast< std::size_t >( y ) * static_cast< std::size_t >( side ) +
				                            static_cast< std::size_t >( x ) ) *
				                              4;
				const float alpha = static_cast< float >( from[ 3 ] ) / 255.0f * times[ 3 ];
				const float below = static_cast< float >( to[ 3 ] ) / 255.0f;

				const float shown = alpha + below * ( 1.0f - alpha );
				if( shown <= 0.0f )
					continue;

				for( int channel = 0; channel < 3; ++channel ) {
					const float value = ( static_cast< float >( from[ channel ] ) * times[ channel ] * alpha +
					                      static_cast< float >( to[ channel ] ) * below * ( 1.0f - alpha ) ) /
					                    shown;
					to[ channel ] = static_cast< std::uint8_t >( std::clamp( value, 0.0f, 255.0f ) + 0.5f );
				}

				to[ 3 ] = static_cast< std::uint8_t >( shown * 255.0f + 0.5f );
			}
		}
	}
}
