// the player's own crosshair pictures: reading, places, tint and settings.

#include "crosshair_test_support.h"
#include "demo_support.h"
#include "test_support.h"
#include "tests.h"

#include "blake3.h"
#include "config.h"
#include "demos/demo_stamps.h"
#include "events.h"
#include "hud/crosshair.h"
#include "hud/crosshair_pictures.h"
#include "hud/crosshair_shapes.h"
#include "files.h"
#include "settings/settings_model.h"
#include "text.h"
#include "ui.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "world/world_draw.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using crosshair::centred_place;
		using crosshair::colour_setting;
		using crosshair::crosshair_options_t;
		using crosshair::crosshair_picture_layers;
		using crosshair::draw_picture;
		using crosshair::filtered_picture;
		using crosshair::load_picture;
		using crosshair::max_left_out_text;
		using crosshair::max_picture_layers;
		using crosshair::max_picture_name;
		using crosshair::name_problem;
		using crosshair::outline_setting;
		using crosshair::picture_error_t;
		using crosshair::picture_error_text;
		using crosshair::picture_layer_t;
		using crosshair::picture_names_t;
		using crosshair::picture_place_t;
		using crosshair::point_choice;
		using crosshair::quickhud_style_setting;
		using crosshair::scaling_setting;
		using crosshair::scan_pictures;
		using crosshair::set_files;
		using crosshair::side_place;
		using crosshair::stock_choice;
		using crosshair::style_setting;

		// ---- pictures ---------------------------------------------------

		void put_u32( std::string& out, std::uint32_t value ) {
			// PNG numbers are big-endian.
			out += static_cast< char >( value >> 24 );
			out += static_cast< char >( value >> 16 );
			out += static_cast< char >( value >> 8 );
			out += static_cast< char >( value );
		}

		void put_chunk( std::string& out, const char* type, const std::string& data ) {
			put_u32( out, static_cast< std::uint32_t >( data.size( ) ) );
			const std::string body = std::string( type, 4 ) + data;
			out += body;
			put_u32( out, crc32( body.data( ), body.size( ) ) );
		}

		// a PNG of straight RGBA pixels (8-bit, colour type 6), its zlib
		// stream in stored blocks: enough to check the decoder without
		// checked-in pictures.
		std::string make_png( std::uint32_t width, std::uint32_t height, const std::vector< std::uint8_t >& rgba ) {
			// the rows, each behind its filter byte.
			std::string raw;

			for( std::uint32_t y = 0; y < height; ++y ) {
				raw += '\0';  // filter: none
				raw.append( reinterpret_cast< const char* >( rgba.data( ) ) +
				                static_cast< std::size_t >( y ) * width * 4,
				            static_cast< std::size_t >( width ) * 4 );
			}

			// wrap them in stored zlib blocks.
			std::string zlib{ '\x78', '\x01' };
			std::size_t at = 0;

			do {
				const std::size_t length = std::min< std::size_t >( raw.size( ) - at, 65535 );
				zlib += static_cast< char >( at + length == raw.size( ) ? 1 : 0 );
				zlib += static_cast< char >( length & 0xFF );
				zlib += static_cast< char >( length >> 8 );
				zlib += static_cast< char >( ~length & 0xFF );
				zlib += static_cast< char >( ( ~length >> 8 ) & 0xFF );
				zlib.append( raw, at, length );
				at += length;
			} while( at < raw.size( ) );

			// end the stream with its adler32.
			std::uint32_t a = 1, b = 0;

			for( const char character : raw ) {
				a = ( a + static_cast< std::uint8_t >( character ) ) % 65521;
				b = ( b + a ) % 65521;
			}

			put_u32( zlib, b << 16 | a );

			// the signature and the three chunks.
			std::string png{ '\x89', 'P', 'N', 'G', '\r', '\n', '\x1A', '\n' };
			std::string header;
			put_u32( header, width );
			put_u32( header, height );
			header += std::string{ '\x08', '\x06', '\0', '\0', '\0' };
			put_chunk( png, "IHDR", header );
			put_chunk( png, "IDAT", zlib );
			put_chunk( png, "IEND", std::string( ) );

			return png;
		}

		std::string solid_png( std::uint32_t width, std::uint32_t height, std::uint32_t argb ) {
			std::vector< std::uint8_t > rgba( static_cast< std::size_t >( width ) * height * 4 );

			for( std::size_t index = 0; index < rgba.size( ); index += 4 ) {
				rgba[ index ]     = static_cast< std::uint8_t >( argb >> 16 );
				rgba[ index + 1 ] = static_cast< std::uint8_t >( argb >> 8 );
				rgba[ index + 2 ] = static_cast< std::uint8_t >( argb );
				rgba[ index + 3 ] = static_cast< std::uint8_t >( argb >> 24 );
			}

			return make_png( width, height, rgba );
		}

		// PNG files decode as RGBA, premultiplied or straight; decode_image
		// tells them by their signature; a cut file is refused.
		bool test_png_decode( ) {
			// a red pixel and a half-opaque blue one.
			const std::vector< std::uint8_t > pixels{ 255, 0, 0, 255, 0, 0, 255, 128 };
			const std::string                 png  = make_png( 2, 1, pixels );
			const auto*                       data = reinterpret_cast< const std::uint8_t* >( png.data( ) );
			image_t                           image;

			// straight, premultiplied, by signature and cut short.
			if( !( png_file( data, png.size( ) ) && decode_png( data, png.size( ), image, false ) &&
			       image.m_width == 2 && image.m_height == 1 && image.m_pixels == pixels ) )
				return false;

			if( !( decode_png( data, png.size( ), image ) && image.m_pixels[ 6 ] == 128 &&
			       image.m_pixels[ 7 ] == 128 ) )
				return false;  // premultiplied blue
			if( !( decode_image( data, png.size( ), image ) && image.m_width == 2 ) )
				return false;

			if( !( !decode_png( data, png.size( ) - 20, image ) && image.m_pixels.empty( ) ) )
				return false;

			// another format isn't taken for a PNG.
			const std::uint8_t jpeg[]{ 0xFF, 0xD8, 0xFF, 0xE0, 0, 0, 0, 0 };

			return !png_file( jpeg, sizeof( jpeg ) ) && !decode_png( jpeg, sizeof( jpeg ), image );
		}

		// whether a picture by this name can be listed.
		bool allowed( const std::string& name ) {
			return name_problem( name )[ 0 ] == '\0';
		}

		// a folder with every file of a picture set.
		bool write_set( const TempFolder& folder, const std::string& name, const std::string& png ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( name.c_str( ) ) ), error );
			if( error )
				return false;

			for( const auto& side : set_files ) {
				for( const char* file : side )
					if( !write_file( folder.file( ( name + "/" + file ).c_str( ) ), png ) )
						return false;
			}

			return true;
		}

		// the folder's PNG files and complete sets, sorted; names that can't
		// be listed are left out, and named with the reason.
		bool test_picture_scan( ) {
			// good and bad picture names, and a text file.
			TempFolder        folder( "crosshair_scan" );
			const std::string png = solid_png( 2, 2, 0xFFFFFFFFu );

			if( !( write_file( folder.file( "a.png" ), png ) && write_file( folder.file( "B.PNG" ), png ) &&
			       write_file( folder.file( "bad!.png" ), png ) && write_file( folder.file( ".hidden.png" ), png ) &&
			       write_file( folder.file( "shapes.png" ), png ) && write_file( folder.file( "notes.txt" ), "x" ) ) )
				return false;

			// two complete sets, one with a bad name, and one without its first file.
			if( !( write_set( folder, "set1", png ) && write_set( folder, "set (1)", png ) &&
			       write_set( folder, "set2", png ) ) )
				return false;

			std::error_code error;
			if( !std::filesystem::remove( std::filesystem::u8path( folder.file( "set2/blue_empty.png" ) ), error ) )
				return false;

			// only the usable ones are listed.
			picture_names_t files, sets;
			scan_pictures( folder.path( ), files, sets );
			if( !( files.m_count == 2 && std::strcmp( files.m_names[ 0 ].data( ), "B" ) == 0 &&
			       std::strcmp( files.m_names[ 1 ].data( ), "a" ) == 0 ) )
				return false;

			if( !( sets.m_count == 1 && std::strcmp( sets.m_names[ 0 ].data( ), "set1" ) == 0 ) )
				return false;

			// the others are named; the last has no room.
			if( files.m_left_out !=
			    "Not listed: bad!.png (a name can only have A-Z, 0-9, spaces, dots, - and _); .hidden.png "
			    "(a name can't start with a dot or a space) and 1 more" )
				return false;

			if( sets.m_left_out != "Not listed: set (1) (a name can only have A-Z, 0-9, spaces, dots, - and _); "
			                       "set2 (blue_empty.png is missing)" )
				return false;

			// one gone: the same names, but not the same scan.
			picture_names_t again;
			if( !std::filesystem::remove( std::filesystem::u8path( folder.file( "bad!.png" ) ), error ) )
				return false;

			scan_pictures( folder.path( ), again, sets );
			if( !( again.m_count == files.m_count && again != files ) )
				return false;

			// a missing folder lists nothing.
			scan_pictures( folder.file( "missing" ), files, sets );
			if( !( files.m_count == 0 && sets.m_count == 0 && files.m_left_out.empty( ) && sets.m_left_out.empty( ) ) )
				return false;

			// which names are allowed.
			return allowed( "my cross-hair_2.0" ) && !allowed( "" ) && !allowed( " a" ) && !allowed( "shapes" ) &&
			       !allowed( std::string( max_picture_name + 1, 'a' ) ) &&
			       allowed( std::string( max_picture_name, 'a' ) );
		}

		// the line about the pictures a folder of these files leaves out.
		std::string left_out_of( const std::vector< std::string >& names ) {
			TempFolder folder( "crosshair_left_out" );

			for( const std::string& name : names )
				write_file( folder.file( name.c_str( ) ), "x" );

			picture_names_t files, sets;
			scan_pictures( folder.path( ), files, sets );

			return files.m_left_out;
		}

		// count file names with a number from 01 on in them.
		std::vector< std::string > numbered( const char* before, int count, const char* after ) {
			std::vector< std::string > names;

			for( int number = 1; number <= count; ++number ) {
				char name[ 64 ]{ };
				std::snprintf( name, sizeof( name ), "%s%02d%s", before, number, after );
				names.push_back( name );
			}

			return names;
		}

		// a picture that isn't listed is named with the reason, together with the others that have the same one; the
		// line fits its Settings row, and counts what it has no room for.
		bool test_pictures_left_out( ) {
			static_assert( max_left_out_text == sizeof( settings::row_t::m_note ) - 1, "a row's note holds the line" );

			const bool none       = left_out_of( { "dot.png", "my cross-hair_2.0.png" } ).empty( );
			const bool characters = left_out_of( { "dot.png", "dot (1).png", "r\xC3\xA9ticule.png" } ) ==
			                        "Not listed: dot (1).png, r\xC3\xA9ticule.png "
			                        "(a name can only have A-Z, 0-9, spaces, dots, - and _)";
			const bool length = left_out_of( { std::string( max_picture_name + 1, 'a' ) + ".png" } ) ==
			                    "Not listed: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\xE2\x80\xA6 "
			                    "(a name can't be over 47 characters)";
			const bool taken = left_out_of( { "shapes.png" } ) == "Not listed: shapes.png (that name is taken)";
			const bool past  = left_out_of( numbered( "p", 26, ".png" ) ) ==
			                  "Not listed: p25.png, p26.png (only the first 24 are listed)";

			// more than there is room for: five names and a count.
			const std::string many = left_out_of( numbered( "dot (", 30, ").png" ) );
			const bool        cut  = many.size( ) <= max_left_out_text &&
			                 many == "Not listed: dot (01).png, dot (02).png, dot (03).png, dot (04).png, dot (05).png "
			                         "(a name can only have A-Z, 0-9, spaces, dots, - and _) and 25 more";

			if( !( none && characters && length && taken && past && cut ) )
				std::printf( "  none=%d characters=%d length=%d taken=%d past=%d cut=%d (%s)\n", none, characters, length,
				             taken, past, cut, many.c_str( ) );

			return none && characters && length && taken && past && cut;
		}

		// a picture loads as straight RGBA; a missing, non-PNG or too large
		// one says why.
		bool test_picture_load( ) {
			// a good picture, a too wide one and a text file.
			TempFolder folder( "crosshair_load" );
			if( !( write_file( folder.file( "ok.png" ), solid_png( 3, 2, 0x80FF0000u ) ) &&
			       write_file( folder.file( "wide.png" ), solid_png( 257, 1, 0xFFFFFFFFu ) ) &&
			       write_file( folder.file( "text.png" ), "not a picture" ) ) )
				return false;

			// each loads or says why not.
			image_t image;
			if( !( load_picture( folder.file( "ok.png" ), image ) == picture_error_t::none && image.m_width == 3 &&
			       image.m_height == 2 && image.m_pixels[ 0 ] == 255 && image.m_pixels[ 3 ] == 128 ) )
				return false;

			if( !( load_picture( folder.file( "wide.png" ), image ) == picture_error_t::too_large &&
			       image.m_pixels.empty( ) ) )
				return false;

			if( load_picture( folder.file( "text.png" ), image ) != picture_error_t::not_png )
				return false;

			if( load_picture( folder.file( "missing.png" ), image ) != picture_error_t::unreadable )
				return false;

			return std::strlen( picture_error_text( picture_error_t::too_large ) ) != 0;
		}

		bool placed_at( const picture_place_t& place, std::int32_t left, std::int32_t top, std::int32_t width,
		                std::int32_t height ) {
			return place.m_left == left && place.m_top == top && place.m_width == width && place.m_height == height;
		}

		// where pictures go: centred on the centre pixel, the quickhud's sides
		// quickhud_reach from it, both scaled; the preview draws them there.
		bool test_picture_places( ) {
			// centred and side places, plain and scaled.
			if( !( placed_at( centred_place( 5, 5, 1.0f ), -2, -2, 5, 5 ) &&
			       placed_at( centred_place( 4, 6, 2.0f ), -4, -6, 8, 12 ) ) )
				return false;

			if( !( placed_at( side_place( 0, 8, 10, 1.0f ), -24, -5, 8, 10 ) &&
			       placed_at( side_place( 1, 8, 10, 1.0f ), 17, -5, 8, 10 ) ) )
				return false;

			if( !placed_at( side_place( 1, 8, 10, 2.0f ), 33, -10, 16, 20 ) )
				return false;

			// a 2 by 2 red picture centred on an 8 pixel preview covers (3, 3) to (4, 4).
			const std::vector< std::uint8_t > red{ 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
			image_t                           preview = crosshair::clear_image( 8, 8 );
			draw_picture( { red.data( ), 2, 2 }, centred_place( 2, 2, 1.0f ), preview );
			const auto alpha = [ & ]( int x, int y ) { return preview.m_pixels[ crosshair::pixel_offset( x, y, 8 ) + 3 ]; };

			if( !( alpha( 3, 3 ) == 255 && alpha( 4, 4 ) == 255 && alpha( 2, 3 ) == 0 && alpha( 5, 4 ) == 0 &&
			       preview.m_pixels[ crosshair::pixel_offset( 3, 3, 8 ) ] == 255 ) )
				return false;

			// one far outside is cut, not written past the buffer.
			draw_picture( { red.data( ), 2, 2 }, { 100, 100, 2, 2 }, preview );
			return true;
		}

		// a picture made larger for the preview: its pixels run into each other.
		bool test_filtered_picture( ) {
			const std::vector< std::uint8_t > halves{ 0, 0, 0, 255, 255, 255, 255, 255 };
			const image_t                     larger = filtered_picture( { halves.data( ), 2, 1 }, 4, 1 );
			const std::vector< std::uint8_t > mixed{ 0, 0, 0, 255, 64, 64, 64, 255, 191, 191, 191, 255, 255, 255, 255, 255 };

			// as large as it was: the same pixels.
			return larger.m_pixels == mixed && filtered_picture( { halves.data( ), 2, 1 }, 2, 1 ).m_pixels == halves;
		}

		// a crosshair picture's layers: the outline's eight black copies
		// round it, then the picture in the crosshair's colour; the preview
		// multiplies the picture by the tint.
		bool test_picture_tint( ) {
			// by default, eight outline copies and the picture.
			crosshair_options_t options{ };
			picture_layer_t     layers[ max_picture_layers ];
			std::size_t         count = crosshair_picture_layers( 5, 5, options, 1.0f, layers );
			if( !( count == max_picture_layers && layers[ 8 ].m_tint == 0xFFFFFFFFu &&
			       layers[ 8 ].m_place.m_left == -2 && layers[ 0 ].m_tint == 0xFF000000u &&
			       layers[ 0 ].m_place.m_left == -3 && layers[ 0 ].m_place.m_top == -3 &&
			       layers[ 7 ].m_place.m_left == -1 && layers[ 7 ].m_place.m_top == -1 ) )
				return false;

			// scaled: the outline too.
			count = crosshair_picture_layers( 5, 5, options, 2.0f, layers );
			if( !( count == max_picture_layers && layers[ 0 ].m_place.m_left == layers[ 8 ].m_place.m_left - 2 ) )
				return false;

			// no outline, or an unseen crosshair: the picture alone, in the colour.
			options.m_colour  = 0x8000FF00u;
			options.m_outline = 0;
			count             = crosshair_picture_layers( 5, 5, options, 1.0f, layers );
			if( !( count == 1 && layers[ 0 ].m_tint == 0x8000FF00u ) )
				return false;

			options.m_outline = 1;
			options.m_colour  = 0x0000FF00u;
			if( crosshair_picture_layers( 5, 5, options, 1.0f, layers ) != 1 )
				return false;

			// drawn as many pixels across as the size row, the height
			// kept in proportion, then scaled; 0 keeps its own size.
			options.m_pixels = 10.0f;
			if( !( crosshair_picture_layers( 5, 3, options, 1.0f, layers ) == 1 &&
			       layers[ 0 ].m_place.m_width == 10 && layers[ 0 ].m_place.m_height == 6 &&
			       crosshair_picture_layers( 5, 3, options, 1.5f, layers ) == 1 && layers[ 0 ].m_place.m_width == 15 &&
			       layers[ 0 ].m_place.m_height == 9 ) )
				return false;

			options.m_pixels = 0.0f;
			if( !( crosshair_picture_layers( 5, 3, options, 1.0f, layers ) == 1 && layers[ 0 ].m_place.m_width == 5 ) )
				return false;

			// a white pixel tinted half-opaque green; a grey one takes half the colour.
			const std::vector< std::uint8_t > white{ 255, 255, 255, 255 };
			const std::vector< std::uint8_t > grey{ 128, 128, 128, 255 };
			image_t                           preview = crosshair::clear_image( 4, 4 );
			draw_picture( { white.data( ), 1, 1 }, { 0, 0, 1, 1 }, preview, 0x8000FF00u );
			const std::uint8_t* centre = &preview.m_pixels[ crosshair::pixel_offset( 2, 2, 4 ) ];

			if( !( centre[ 0 ] == 0 && centre[ 1 ] == 255 && centre[ 2 ] == 0 && centre[ 3 ] == 128 ) )
				return false;

			draw_picture( { grey.data( ), 1, 1 }, { -1, -1, 1, 1 }, preview, 0xFFFF0000u );
			const std::uint8_t* corner = &preview.m_pixels[ crosshair::pixel_offset( 1, 1, 4 ) ];

			return corner[ 0 ] == 128 && corner[ 1 ] == 0 && corner[ 3 ] == 255;
		}

		// the styles list the pictures after their shapes.
		bool styles_list_pictures( const crosshair_rig_t& rig ) {
			const Config& config = rig.m_config;

			const setting_info_t* picture = config.info( config.find( style_setting ) );
			const setting_info_t* set     = config.info( config.find( quickhud_style_setting ) );

			if( !( picture && set && std::strcmp( config.text( config.find( style_setting ) ), stock_choice ) == 0 &&
			       picture->m_choices && std::strcmp( picture->m_choices[ 0 ].m_id, stock_choice ) == 0 &&
			       std::strcmp( picture->m_choices[ 6 ].m_id, "picture:broken" ) == 0 &&
			       std::strcmp( picture->m_choices[ 6 ].m_label, "broken (picture)" ) == 0 &&
			       std::strcmp( picture->m_choices[ 7 ].m_id, "picture:dot" ) == 0 &&
			       !picture->m_choices[ 8 ].m_id && std::strcmp( set->m_choices[ 3 ].m_id, "squares" ) == 0 &&
			       !set->m_choices[ 4 ].m_id ) )
				return false;

			return true;
		}

		std::string row_colour( crosshair_rig_t& rig, std::size_t index ) {
			return rig.picture_rows( )[ index ].m_colour;
		}

		// the rows carry the crosshair's colour (the outline's eight black copies, then the picture tinted) and follow
		// the colour, the outline and the scaling.
		bool picture_rows_follow_settings( crosshair_rig_t& rig ) {
			Config& config = rig.m_config;

			if( !( rig.picture_rows( ).size( ) == max_picture_layers &&
			       row_colour( rig, 0 ) == "#000000FF" && row_colour( rig, 8 ) == "#FFFFFFFF" ) )
				return false;

			// a new colour and no outline reach the rows.
			if( !config.set_text( config.find( colour_setting ), "#00FF0080" ) )
				return false;

			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == max_picture_layers &&
			       row_colour( rig, 0 ) == "#00000080" && row_colour( rig, 8 ) == "#00FF0080" ) )
				return false;

			if( !config.set_decimal( config.find( outline_setting ), 0.0 ) )
				return false;

			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == 1 && row_colour( rig, 0 ) == "#00FF0080" &&
			       config.set_decimal( config.find( outline_setting ), 1.0 ) ) )
				return false;

			// Point scaling loads it again, drawn nearest pixel.
			const std::string smooth = rig.picture_rows( )[ 0 ].m_source;
			image_t           image{ };
			bool              nearest{ };
			if( !config.set_text( config.find( scaling_setting ), point_choice ) )
				return false;

			rig.frame( );
			if( !( rig.picture_rows( )[ 0 ].m_source != smooth &&
			       find_ui_image( rig.picture_rows( )[ 0 ].m_source, image, &nearest ) && nearest ) )
				return false;

			return true;
		}

		// the picture settings list the folder's files and sets after the
		// shapes; without a drawing UI nothing is loaded and the shapes stay.
		bool test_picture_settings( ) {
			// a folder with a picture and a broken one.
			TempFolder        folder( "crosshair_settings" );
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );

			bool passed = std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs" ) ) ) &&
			              write_file( folder.file( "crosshairs/dot.png" ), png ) &&
			              write_file( folder.file( "crosshairs/broken.png" ), "not a picture" ) &&
			              write_file( folder.file( "crosshairs/dot (1).png" ), png ) &&
			              std::filesystem::create_directory( std::filesystem::u8path( folder.file( "crosshairs/half" ) ) );

			auto rig = std::make_unique< crosshair_rig_t >( );
			rig->m_client.set_user_data( folder.path( ) );
			passed         = passed && rig->install( );
			Config& config = rig->m_config;

			passed = passed && styles_list_pictures( *rig );

			// what the styles leave out is there for the lines under their rows.
			passed = passed && std::strstr( rig->m_crosshair.left_out_pictures( ), "dot (1).png (a name" ) &&
			         std::strstr( rig->m_crosshair.left_out_sets( ), "half (blue_empty.png is missing)" );

			// chosen, the picture is drawn by the document in place of the
			// shapes; one that isn't a PNG leaves the shapes.
			const std::size_t images = ui_image_count( );

			// the picture, and a new preview showing it.
			passed = passed && config.set_text( config.find( style_setting ), "picture:dot" ) &&
			         ui_image_count( ) == images + 2;

			// turn it on: the shapes aren't drawn.
			rig->switch_rows( true, false );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );
			passed = passed && rig->m_draw.count( ) == 0;

			passed = passed && picture_rows_follow_settings( *rig );

			// a broken picture.
			passed = passed && config.set_text( config.find( style_setting ), "picture:broken" );
			rig->frame( );
			passed = passed && rig->m_draw.count( ) == 8;

			// removing frees the pictures.
			rig->m_client.stop( );

			return passed && ui_image_count( ) <= images;
		}

		// whether the preview has a pixel like this, x from its centre pixel on the centre pixel's row.
		bool previews( const crosshair_rig_t& rig, std::int32_t x, const std::vector< std::uint8_t >& pixel ) {
			image_t image{ };
			if( !find_ui_image( rig.preview( ).c_str( ), image ) )
				return false;

			const std::size_t at = crosshair::pixel_offset( image.m_width / 2 + x, image.m_height / 2, image.m_width );
			return std::equal( pixel.begin( ), pixel.end( ), image.m_pixels.begin( ) + static_cast< std::ptrdiff_t >( at ) );
		}

		// the preview draws the player's own pictures, scaled as the game would: with Smooth their pixels run into each other,
		// with Point they stay apart.
		bool test_pictures_in_preview( ) {
			// a crosshair half red and half blue, drawn four times as large, and a green portal indicator.
			const TempFolder  folder( "crosshair_preview" );
			const std::string halves = make_png( 2, 1, { 255, 0, 0, 255, 0, 0, 255, 255 } );
			auto              rig    = std::make_unique< crosshair_rig_t >( );
			rig->m_client.set_user_data( folder.path( ) );
			rig->m_config.add( { crosshair::pixels_row, "client", crosshair::section, "Size", "", setting_type_t::integer, 8.0,
			                     0.0, 256.0, nullptr } );

			if( !( write_set( folder, "crosshairs/pads", solid_png( 4, 4, 0xFF00FF00u ) ) &&
			       write_file( folder.file( "crosshairs/halves.png" ), halves ) && rig->install( ) ) )
				return false;

			Config&  config = rig->m_config;
			checks_t check;
			check( config.set_text( config.find( style_setting ), "picture:halves" ) );
			check( config.set_text( config.find( quickhud_style_setting ), "pictures:pads" ) );
			check( previews( *rig, -3, { 255, 0, 0, 255 } ) && previews( *rig, 2, { 0, 0, 255, 255 } ) );
			check( previews( *rig, -18, { 0, 255, 0, 255 } ) && previews( *rig, 18, { 0, 255, 0, 255 } ) );

			// where the halves meet.
			check( previews( *rig, -1, { 159, 0, 96, 255 } ) );
			check( config.set_text( config.find( scaling_setting ), point_choice ) );
			check( previews( *rig, -1, { 255, 0, 0, 255 } ) && previews( *rig, 0, { 0, 0, 255, 255 } ) );

			rig->m_client.stop( );

			return check.m_passed;
		}

		// -- what a demo says of them --

		// the crosshair's loaded pictures, as the stamps ask for them.
		void loaded_files( void* context, const char* setting, std::vector< demos::setting_file_t >& files ) {
			std::vector< crosshair::picture_file_t > loaded;
			static_cast< Crosshair* >( context )->picture_files( setting, loaded );

			for( const crosshair::picture_file_t& file : loaded )
				files.push_back( { file.m_name, file.m_digest } );
		}

		// the pictures a demo opened now says it has, in its order: "<file> <BLAKE3>;". change runs while it records, and
		// then only what the demo says from there on counts.
		std::string recorded_pictures( crosshair_rig_t& rig, const TempFolder& folder, void ( *change )( Config& ) = nullptr ) {
			FakeSink                sink;
			demos::DemoStamps&      stamps  = rig.m_client.get< demos::DemoStamps >( );
			demos::stamps_sources_t sources = stamp_sources( rig.m_client.events( ), sink );

			sources.m_settings.m_config  = &rig.m_config;
			sources.m_settings.m_names   = { style_setting, scaling_setting, quickhud_style_setting };
			sources.m_settings.m_context = &rig.m_crosshair;
			sources.m_settings.m_files   = &loaded_files;

			if( !stamps.install( sources ) )
				return "not installed";

			sink.m_tick = 2;
			sink.open( );
			sink.m_tick = 20;

			if( change )
				change( rig.m_config );

			const std::string path = folder.file( "pictures.dem" );
			sink.m_tick            = 30;
			sink.close( path, false );
			stamps.flush_hashes( );
			stamps.remove( );

			demos::stamp::report_t report;
			if( !demos::stamp::read_file( path, report ) || !demos::stamp::valid( report ) )
				return "not valid";

			std::string pictures;
			for( const demos::stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == demos::stamp::message_picture && entry.m_change == ( change != nullptr ) )
					pictures += entry.m_value + ";";
			}

			return pictures;
		}

		std::string hash_of( const std::string& bytes ) {
			Blake3 hash;
			hash.update( bytes.data( ), bytes.size( ) );
			return blake3_hex( hash.finish( ) );
		}

		// what a demo says of a set whose first picture is one PNG and whose others are another.
		std::string set_text( const std::string& first, const std::string& others ) {
			return "set1/blue_empty.png " + first + ";set1/blue_placed.png " + others + ";set1/orange_empty.png " + others +
			       ";set1/orange_placed.png " + others + ";";
		}

		// a demo names the pictures that were loaded, whatever their files became since; a real reload names the new ones,
		// also while it records.
		bool test_recorded_pictures( ) {
			const TempFolder  folder( "crosshair_recorded" );
			const std::string first  = solid_png( 4, 4, 0xFFFFFFFFu );
			const std::string second = solid_png( 4, 4, 0xFF00FF00u );
			const std::string a      = hash_of( first );
			const std::string b      = hash_of( second );

			auto rig = std::make_unique< crosshair_rig_t >( );
			rig->m_client.set_user_data( folder.path( ) );

			if( !( write_set( folder, "crosshairs/set1", first ) && write_file( folder.file( "crosshairs/Dot.PNG" ), first ) &&
			       rig->install( ) ) )
				return false;

			Config&            config  = rig->m_config;
			const setting_id_t style   = config.find( style_setting );
			const setting_id_t set     = config.find( quickhud_style_setting );
			const std::string  first_a = "Dot.PNG " + a + ";" + set_text( a, a );

			// the game's own look: no picture.
			bool passed = recorded_pictures( *rig, folder ).empty( ) && config.set_text( style, "picture:Dot" ) &&
			              config.set_text( set, "pictures:set1" ) && recorded_pictures( *rig, folder ) == first_a;

			// other files under the same names, and then one gone: the loaded ones are still drawn.
			passed = passed && write_file( folder.file( "crosshairs/Dot.PNG" ), second ) &&
			         write_file( folder.file( "crosshairs/set1/blue_empty.png" ), second ) &&
			         recorded_pictures( *rig, folder ) == first_a;

			std::error_code error;
			std::filesystem::remove( std::filesystem::u8path( folder.file( "crosshairs/Dot.PNG" ) ), error );
			passed = passed && recorded_pictures( *rig, folder ) == first_a &&
			         write_file( folder.file( "crosshairs/Dot.PNG" ), second );

			// Point loads them again, here while a demo records.
			const auto        point    = []( Config& changed ) { changed.set_text( changed.find( scaling_setting ), point_choice ); };
			const std::string second_b = "Dot.PNG " + b + ";" + set_text( b, a );
			passed                     = passed && recorded_pictures( *rig, folder, point ) == second_b &&
			         recorded_pictures( *rig, folder ) == second_b;

			// pictures that can't be used, for which shapes are drawn: named, without a hash. one spoils its set.
			const auto smooth = []( Config& changed ) { changed.set_text( changed.find( scaling_setting ), "smooth" ); };
			passed            = passed && write_file( folder.file( "crosshairs/Dot.PNG" ), "not a picture" ) &&
			         write_file( folder.file( "crosshairs/set1/orange_placed.png" ), "not a picture" ) &&
			         recorded_pictures( *rig, folder, smooth ) == "Dot.PNG unreadable;" + set_text( "unreadable", "unreadable" );

			rig->m_client.stop( );

			return passed;
		}

		// when the folder was listed last.
		double Crosshair::* g_last_scan{ };

		// how many pictures are listed after a frame in which the folder's next look is due.
		std::size_t listed( crosshair_rig_t& rig ) {
			rig.m_crosshair.*g_last_scan = 0.0;
			rig.frame( );

			const setting_info_t& style = *rig.m_config.info( rig.m_config.find( style_setting ) );
			std::size_t           count{ };

			for( std::size_t index = 0; index < style.m_choice_count && style.m_choices[ index ].m_id; ++index )
				count += starts_with( style.m_choices[ index ].m_id, crosshair::picture_prefix );

			return count;
		}

		// the folder is watched at the main menu while Settings is open, with both switched off too, as they are by
		// default: a picture put in it is listed, or named with the reason. never in a map.
		bool test_folder_watched( ) {
			const TempFolder folder( "crosshair_watched" );
			const auto       rig = std::make_unique< crosshair_rig_t >( );
			rig->m_client.set_user_data( folder.path( ) );

			if( !rig->install( ) )
				return false;

			// Settings is closed, then open.
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );
			Ui&               ui  = rig->m_client.ui( );
			checks_t          check;
			check( write_file( folder.file( "crosshairs/one.png" ), png ) && listed( *rig ) == 0 );
			check( ui.add_screen( settings::SettingsScreen::screen_id, settings::SettingsScreen::document ) );
			check( ui.open( settings::SettingsScreen::screen_id ) && listed( *rig ) == 1 );

			// one that can't be used is named.
			check( write_file( folder.file( "crosshairs/two (2).png" ), png ) && listed( *rig ) == 1 );
			check( std::strstr( rig->m_crosshair.left_out_pictures( ), "two (2).png (a name" ) != nullptr );

			// a map is loaded.
			rig->switch_rows( true, true );
			rig->m_client.events( ).dispatch( level_start_event_t{ "sp_a1_intro3", 0 } );
			check( write_file( folder.file( "crosshairs/three.png" ), png ) && listed( *rig ) == 1 );

			rig->m_client.events( ).dispatch( level_end_event_t{ } );
			check( listed( *rig ) == 2 );

			return check.m_passed;
		}

		// is this row the single player's row `from` moved by x, y?
		bool moved( const crosshair_rig_t& rig, const std::vector< picture_row_t >& single, std::size_t index,
		            std::size_t from, std::int32_t x, std::int32_t y ) {
			const picture_row_t row = rig.picture_rows( )[ index ];

			return std::strcmp( row.m_source, single[ from ].m_source ) == 0 &&
			       row.m_left == single[ from ].m_left + x && row.m_top == single[ from ].m_top + y &&
			       row.m_width == single[ from ].m_width;
		}

		// split screen: each view's rows from its own robot's gun, then one set as views and guns go.
		bool draws_each_view( crosshair_rig_t& rig, const std::vector< picture_row_t >& single ) {
			const std::size_t one = max_picture_layers + 2;

			// both views: a set in each, round its own centre.
			rig.m_state.m_splitscreen    = true;
			rig.m_game.m_view_shown[ 0 ] = rig.m_game.m_view_shown[ 1 ] = true;
			rig.m_game.m_view_centre[ 0 ][ 1 ]                          = -180;
			rig.m_game.m_view_centre[ 1 ][ 1 ]                          = 180;
			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == one * 2 && moved( rig, single, 0, 0, 0, -180 ) &&
			       moved( rig, single, one - 1, one - 1, 0, -180 ) && moved( rig, single, one, 0, 0, 180 ) &&
			       moved( rig, single, one * 2 - 1, one - 1, 0, 180 ) ) )
				return false;

			// orange's gun goes: its view keeps the crosshair, loses its sides;
			// blue's is untouched.
			rig.m_game.m_portal_gun[ 1 ] = { };
			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == one * 2 - 2 &&
			       moved( rig, single, one - 1, one - 1, 0, -180 ) && moved( rig, single, one, 0, 0, 180 ) &&
			       moved( rig, single, one * 2 - 3, max_picture_layers - 1, 0, 180 ) ) )
				return false;

			// orange held full screen: orange's view alone, at the centre.
			rig.m_game.m_view_shown[ 0 ]       = false;
			rig.m_game.m_view_centre[ 1 ][ 1 ] = 0;
			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == max_picture_layers && moved( rig, single, 0, 0, 0, 0 ) ) )
				return false;

			// no view known: the controlled robot's (blue's), at the centre.
			rig.m_game.m_view_shown[ 1 ] = false;
			rig.frame( );
			if( !( rig.picture_rows( ).size( ) == one && moved( rig, single, 0, 0, 0, 0 ) &&
			       moved( rig, single, one - 1, one - 1, 0, 0 ) ) )
				return false;

			rig.m_game.m_controlled = 1;
			rig.frame( );
			if( rig.picture_rows( ).size( ) != max_picture_layers )
				return false;

			return true;
		}

		// split screen draws the pictures in each view's centre from its own robot's gun, and a gone gun changes only
		// its view. Held full screen or with no view known, one set; outside split screen as before.
		bool test_split_pictures( ) {
			// a crosshair picture and a complete set.
			TempFolder        folder( "crosshair_split" );
			const std::string png    = solid_png( 4, 4, 0xFFFFFFFFu );
			bool              passed = write_set( folder, "crosshairs/set1", png ) &&
			              write_file( folder.file( "crosshairs/dot.png" ), png );

			// both chosen, both robots holding a gun.
			auto rig = std::make_unique< crosshair_rig_t >( );
			rig->m_client.set_user_data( folder.path( ) );
			passed         = passed && rig->install( );
			Config& config = rig->m_config;
			passed         = passed && config.set_text( config.find( style_setting ), "picture:dot" ) &&
			         config.set_text( config.find( quickhud_style_setting ), "pictures:set1" );
			rig->switch_rows( true, true );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_game.m_portal_gun[ 0 ] = rig->m_game.m_portal_gun[ 1 ] = { true, { true, true }, { true, false } };

			// one player first: the crosshair's nine layers and both sides.
			rig->frame( );
			const std::size_t                  one    = max_picture_layers + 2;
			const std::vector< picture_row_t > single = rig->picture_rows( );
			passed                                    = passed && single.size( ) == one;

			passed = passed && draws_each_view( *rig, single );

			// one player again: the rows as at first.
			rig->m_state.m_splitscreen = false;
			rig->frame( );
			passed = passed && rig->picture_rows( ).size( ) == one && moved( *rig, single, 0, 0, 0, 0 ) &&
			         moved( *rig, single, one - 1, one - 1, 0, 0 );
			rig->m_client.stop( );

			return passed;
		}

		constexpr test_t tests[]{
		    { "crosshair_split_pictures", test_split_pictures },
		    { "crosshair_png_decode", test_png_decode },
		    { "crosshair_picture_scan", test_picture_scan },
		    { "crosshair_pictures_left_out", test_pictures_left_out },
		    { "crosshair_picture_load", test_picture_load },
		    { "crosshair_picture_places", test_picture_places },
		    { "crosshair_filtered_picture", test_filtered_picture },
		    { "crosshair_picture_tint", test_picture_tint },
		    { "crosshair_picture_settings", test_picture_settings },
		    { "crosshair_pictures_in_preview", test_pictures_in_preview },
		    { "crosshair_folder_watched", test_folder_watched },
		    { "crosshair_recorded_pictures", test_recorded_pictures },
		};
	}

	const add_tests_t add{ tests };

	template struct private_member_t< g_last_scan, &Crosshair::m_last_scan >;
}
