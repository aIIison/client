#include "crosshair_pictures.h"

#include "files.h"
#include "folders.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace p2sr::crosshair {
	namespace {
		namespace fs = std::filesystem;

		constexpr const char  png_extension[]{ ".png" };
		constexpr std::size_t png_extension_length{ sizeof( png_extension ) - 1 };

		// a name before ".png", in any case.
		bool ends_with_png( const std::string& name ) {
			return name.size( ) > png_extension_length && ends_with( lowercase( name ), png_extension );
		}

		// a letter, a digit, a space, '-', '_' or '.'.
		bool plain_character( char character ) noexcept {
			return letter_or_digit( character ) || std::strchr( " -_.", character );
		}

		// a picture or a folder the scan found: the name it is listed by, its own, and why it can't be listed ("" when
		// it can).
		struct found_t {
			std::string m_name;
			std::string m_file;
			std::string m_why;
		};

		// why a folder can't be listed as a set: a file it misses, or its name. "" when it can.
		std::string set_problem( const fs::path& folder, const std::string& name ) {
			std::error_code error;

			for( const auto& side : set_files ) {
				for( const char* file : side ) {
					if( !fs::is_regular_file( folder / file, error ) )
						return std::string{ file } + " is missing";
				}
			}

			return name_problem( name );
		}

		// a name in the line about the ones left out, a long one cut short.
		std::string short_name( const std::string& name ) {
			char shown[ 33 ]{ };
			copy_text( shown, name );

			return name == shown ? name : std::string{ shown } + "\xE2\x80\xA6";
		}

		// "Not listed: a!.png, b!.png (why); c (why) and 3 more".
		std::string left_out_text( std::vector< found_t >& left_out ) {
			std::stable_sort( left_out.begin( ), left_out.end( ),
			                  []( const found_t& a, const found_t& b ) { return a.m_why < b.m_why; } );

			std::string text;

			for( std::size_t at = 0; at < left_out.size( ); ++at ) {
				const std::string name = short_name( left_out[ at ].m_file );
				const std::string why  = " (" + left_out[ at ].m_why + ")";

				// beside the names with the same reason, or after them with its own.
				std::string longer = text;
				if( at > 0 && left_out[ at - 1 ].m_why == left_out[ at ].m_why )
					longer.insert( longer.size( ) - why.size( ), ", " + name );
				else
					longer += ( at == 0 ? "Not listed: " : "; " ) + name + why;

				// when it no longer fits with a count after it, the rest is only counted.
				const std::size_t count_length = at + 1 < left_out.size( ) ? std::strlen( " and 999 more" ) : 0;

				if( longer.size( ) + count_length > max_left_out_text )
					return text + " and " + std::to_string( left_out.size( ) - at ) + " more";

				text = longer;
			}

			return text;
		}

		// what was found into a list, sorted: the first max_pictures that can be listed, and the line about the others.
		void list_names( std::vector< found_t >& found, picture_names_t& out ) {
			std::sort( found.begin( ), found.end( ),
			           []( const found_t& a, const found_t& b ) { return a.m_name < b.m_name; } );

			std::vector< found_t > left_out;
			out.m_count = 0;

			for( found_t& picture : found ) {
				if( picture.m_why.empty( ) && out.m_count == max_pictures )
					picture.m_why = "only the first 24 are listed";

				if( picture.m_why.empty( ) )
					copy_text( out.m_names[ out.m_count++ ].data( ), max_picture_name + 1, picture.m_name );
				else
					left_out.push_back( picture );
			}

			out.m_left_out = left_out_text( left_out );
		}

		// pictures stay on whole pixels: their size and place rounded.
		std::int32_t scaled( float value, float scale ) noexcept {
			return scaled_pixels( value, scale > 0.0f ? scale : 1.0f );
		}

		// one pixel of a picture over one of the image, both straight alpha.
		void blend_pixel( std::uint8_t* to, const std::uint8_t* from, const float ( &tint )[ 4 ] ) noexcept {
			const float alpha = static_cast< float >( from[ 3 ] ) / 255.0f * tint[ 3 ];
			const float below = static_cast< float >( to[ 3 ] ) / 255.0f;

			// nothing there.
			if( alpha <= 0.0f )
				return;

			// nothing under it shows.
			if( alpha >= 1.0f || to[ 3 ] == 0 ) {
				for( int channel = 0; channel < 3; ++channel )
					to[ channel ] = static_cast< std::uint8_t >( static_cast< float >( from[ channel ] ) * tint[ channel ] + 0.5f );

				to[ 3 ] = static_cast< std::uint8_t >( alpha * 255.0f + 0.5f );
				return;
			}

			const float shown = alpha + below * ( 1.0f - alpha );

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
		if( m_count != other.m_count || m_left_out != other.m_left_out )
			return false;

		for( std::size_t index = 0; index < m_count; ++index ) {
			if( std::strcmp( m_names[ index ].data( ), other.m_names[ index ].data( ) ) != 0 )
				return false;
		}

		return true;
	}

	const char* name_problem( const std::string& name ) noexcept {
		if( !std::all_of( name.begin( ), name.end( ), plain_character ) )
			return "a name can only have A-Z, 0-9, spaces, dots, - and _";

		if( name.empty( ) || name[ 0 ] == '.' || name[ 0 ] == ' ' )
			return "a name can't start with a dot or a space";

		// that name means the shapes.
		if( name == shapes_choice )
			return "that name is taken";

		if( name.size( ) > max_picture_name )
			return "a name can't be over 47 characters";

		return "";
	}

	void scan_pictures( const std::string& folder, picture_names_t& files, picture_names_t& sets ) {
		std::vector< found_t > pictures;
		std::vector< found_t > folders;

		const fs::path         root = fs::u8path( folder );
		std::error_code        error;
		fs::directory_iterator entry{ root, fs::directory_options::skip_permission_denied, error };

		for( const fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
			const std::string file = shown_name( entry->path( ) );
			std::error_code   kind;

			// a picture, or a folder with a set?
			if( entry->is_regular_file( kind ) && ends_with_png( file ) ) {
				const std::string name = file.substr( 0, file.size( ) - png_extension_length );
				pictures.push_back( { name, file, name_problem( name ) } );
			}
			else if( entry->is_directory( kind ) )
				folders.push_back( { file, file, set_problem( entry->path( ), file ) } );
		}

		list_names( pictures, files );
		list_names( folders, sets );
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

	std::string picture_file( const std::string& folder, const std::string& name ) {
		std::error_code        error;
		const std::string      wanted = name + ".png";
		fs::directory_iterator entry{ fs::u8path( folder ), error };

		for( fs::directory_iterator end; !error && entry != end; entry.increment( error ) ) {
			const std::string file = path_text( entry->path( ).filename( ) );

			// only the extension's case is free.
			if( starts_with( file, name.c_str( ) ) && equal_without_case( file.c_str( ), wanted.c_str( ) ) )
				return file;
		}

		return wanted;
	}

	picture_error_t load_picture( const std::string& path, image_t& out, blake3_digest_t* digest ) {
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

		if( digest ) {
			Blake3 hash;
			hash.update( bytes.data( ), bytes.size( ) );
			*digest = hash.finish( );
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

	namespace {
		// a copy of the picture in one colour to each of its eight sides; how many that makes.
		std::size_t add_outline( const picture_place_t& place, std::int32_t outline, std::uint32_t colour,
		                         picture_layer_t* out ) noexcept {
			std::size_t count = 0;

			for( std::int32_t y = -1; y <= 1; ++y ) {
				for( std::int32_t x = -1; x <= 1; ++x ) {
					if( x == 0 && y == 0 )
						continue;

					picture_layer_t& layer = out[ count++ ];
					layer.m_place          = place;
					layer.m_place.m_left += x * outline;
					layer.m_place.m_top += y * outline;
					layer.m_tint = colour;
				}
			}

			return count;
		}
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

		if( outline > 0 && black != 0 )
			count = add_outline( place, outline, black, out );

		// the picture on top.
		out[ count++ ] = { place, options.m_colour };
		return count;
	}

	namespace {
		// a picture's colour at a point of it, counted in its pixels: the four around the point, each by how near it is and
		// how opaque. past the edge the outermost ones go on.
		void mix_pixels( const picture_pixels_t& picture, float x, float y, std::uint8_t* out ) noexcept {
			const auto  left   = static_cast< std::int32_t >( x + 0.5f ) - 1;
			const auto  top    = static_cast< std::int32_t >( y + 0.5f ) - 1;
			const float across = x - 0.5f - static_cast< float >( left );
			const float down   = y - 0.5f - static_cast< float >( top );
			float       sum[ 4 ]{ };

			for( int corner = 0; corner < 4; ++corner ) {
				const int   right = corner % 2;
				const int   below = corner / 2;
				const float near  = ( right ? across : 1.0f - across ) * ( below ? down : 1.0f - down );

				const std::int32_t  column = std::clamp( left + right, 0, picture.m_width - 1 );
				const std::int32_t  row    = std::clamp( top + below, 0, picture.m_height - 1 );
				const std::uint8_t* pixel  = picture.m_pixels + pixel_offset( column, row, picture.m_width );
				const float         weight = near * static_cast< float >( pixel[ 3 ] );

				if( weight <= 0.0f )
					continue;

				for( int channel = 0; channel < 3; ++channel )
					sum[ channel ] += weight * static_cast< float >( pixel[ channel ] );

				sum[ 3 ] += weight;
			}

			if( sum[ 3 ] <= 0.0f )
				return;

			for( int channel = 0; channel < 3; ++channel )
				out[ channel ] = static_cast< std::uint8_t >( sum[ channel ] / sum[ 3 ] + 0.5f );

			out[ 3 ] = static_cast< std::uint8_t >( sum[ 3 ] + 0.5f );
		}
	}

	image_t filtered_picture( const picture_pixels_t& picture, std::int32_t width, std::int32_t height ) {
		image_t image{ width, height, std::vector< std::uint8_t >( pixel_offset( 0, height, width ), 0 ) };

		// how much of the picture each of its new pixels has.
		const float step_x = static_cast< float >( picture.m_width ) / static_cast< float >( width );
		const float step_y = static_cast< float >( picture.m_height ) / static_cast< float >( height );

		for( std::int32_t y = 0; y < height; ++y ) {
			for( std::int32_t x = 0; x < width; ++x )
				mix_pixels( picture, ( static_cast< float >( x ) + 0.5f ) * step_x, ( static_cast< float >( y ) + 0.5f ) * step_y,
				            image.m_pixels.data( ) + pixel_offset( x, y, width ) );
		}

		return image;
	}

	void draw_picture( const picture_pixels_t& picture, const picture_place_t& place, std::int32_t side,
	                   std::uint8_t* rgba, std::uint32_t tint ) noexcept {
		if( !picture.m_pixels || !rgba )
			return;

		if( picture.m_width <= 0 || picture.m_height <= 0 || side <= 0 )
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
			const std::int32_t source_y = ( y - place_top ) * picture.m_height / place.m_height;

			for( std::int32_t x = left; x < right; ++x ) {
				const std::int32_t source_x = ( x - place_left ) * picture.m_width / place.m_width;
				const std::size_t  source   = pixel_offset( source_x, source_y, picture.m_width );
				blend_pixel( rgba + pixel_offset( x, y, side ), picture.m_pixels + source, times );
			}
		}
	}
}
