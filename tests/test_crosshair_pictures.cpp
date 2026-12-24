// the player's own crosshair pictures: reading, places, tint and settings.

#include "crosshair_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "config.h"
#include "hud/crosshair.h"
#include "hud/crosshair_pictures.h"
#include "hud/crosshair_shapes.h"
#include "files.h"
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
		using crosshair::hidden_choice;
		using crosshair::load_picture;
		using crosshair::max_picture_layers;
		using crosshair::max_picture_name;
		using crosshair::outline_setting;
		using crosshair::picture_error_t;
		using crosshair::picture_error_text;
		using crosshair::picture_layer_t;
		using crosshair::picture_name;
		using crosshair::picture_names_t;
		using crosshair::picture_place_t;
		using crosshair::point_choice;
		using crosshair::quickhud_style_setting;
		using crosshair::scaling_setting;
		using crosshair::scan_pictures;
		using crosshair::set_files;
		using crosshair::side_place;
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
			bool ok = png_file( data, png.size( ) ) && decode_png( data, png.size( ), image, false ) &&
			          image.m_width == 2 && image.m_height == 1 && image.m_pixels == pixels;
			ok = ok && decode_png( data, png.size( ), image ) && image.m_pixels[ 6 ] == 128 &&
			     image.m_pixels[ 7 ] == 128;  // premultiplied blue
			ok = ok && decode_image( data, png.size( ), image ) && image.m_width == 2;
			ok = ok && !decode_png( data, png.size( ) - 20, image ) && image.m_pixels.empty( );

			// another format isn't taken for a PNG.
			const std::uint8_t jpeg[]{ 0xFF, 0xD8, 0xFF, 0xE0, 0, 0, 0, 0 };

			return ok && !png_file( jpeg, sizeof( jpeg ) ) && !decode_png( jpeg, sizeof( jpeg ), image );
		}

		// the folder's PNG files and complete sets, sorted; names that can't
		// be listed are skipped.
		bool test_picture_scan( ) {
			// good and bad picture names, and a text file.
			TempFolder        folder( "crosshair_scan" );
			const std::string png = solid_png( 2, 2, 0xFFFFFFFFu );
			bool              ok  = write_file( folder.file( "a.png" ), png ) && write_file( folder.file( "B.PNG" ), png ) &&
			          write_file( folder.file( "bad!.png" ), png ) && write_file( folder.file( ".hidden.png" ), png ) &&
			          write_file( folder.file( "shapes.png" ), png ) && write_file( folder.file( "notes.txt" ), "x" );

			// one complete set and one with a single file.
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "set1" ) ), error );
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "set2" ) ), error );

			for( const auto& side : set_files ) {
				for( const char* file : side )
					ok = ok && write_file( folder.file( ( std::string( "set1/" ) + file ).c_str( ) ), png );
			}

			ok = ok && write_file( folder.file( "set2/blue_placed.png" ), png );

			// only the usable ones are listed.
			picture_names_t files, sets;
			scan_pictures( folder.path( ), files, sets );
			ok = ok && files.m_count == 2 && std::strcmp( files.m_names[ 0 ].data( ), "B" ) == 0 &&
			     std::strcmp( files.m_names[ 1 ].data( ), "a" ) == 0;
			ok = ok && sets.m_count == 1 && std::strcmp( sets.m_names[ 0 ].data( ), "set1" ) == 0;

			// a missing folder lists nothing.
			scan_pictures( folder.file( "missing" ), files, sets );
			ok = ok && files.m_count == 0 && sets.m_count == 0;

			// which names are allowed.
			return ok && picture_name( "my cross-hair_2.0" ) && !picture_name( "" ) && !picture_name( " a" ) &&
			       !picture_name( "shapes" ) && !picture_name( std::string( max_picture_name + 1, 'a' ).c_str( ) ) &&
			       picture_name( std::string( max_picture_name, 'a' ).c_str( ) );
		}

		// a picture loads as straight RGBA; a missing, non-PNG or too large
		// one says why.
		bool test_picture_load( ) {
			// a good picture, a too wide one and a text file.
			TempFolder folder( "crosshair_load" );
			bool       ok = write_file( folder.file( "ok.png" ), solid_png( 3, 2, 0x80FF0000u ) ) &&
			          write_file( folder.file( "wide.png" ), solid_png( 257, 1, 0xFFFFFFFFu ) ) &&
			          write_file( folder.file( "text.png" ), "not a picture" );

			// each loads or says why not.
			image_t image;
			ok = ok && load_picture( folder.file( "ok.png" ), image ) == picture_error_t::none && image.m_width == 3 &&
			     image.m_height == 2 && image.m_pixels[ 0 ] == 255 && image.m_pixels[ 3 ] == 128;
			ok = ok && load_picture( folder.file( "wide.png" ), image ) == picture_error_t::too_large &&
			     image.m_pixels.empty( );
			ok = ok && load_picture( folder.file( "text.png" ), image ) == picture_error_t::not_png;
			ok = ok && load_picture( folder.file( "missing.png" ), image ) == picture_error_t::unreadable;

			return ok && std::strlen( picture_error_text( picture_error_t::too_large ) ) != 0;
		}

		bool placed_at( const picture_place_t& place, std::int32_t left, std::int32_t top, std::int32_t width,
		                std::int32_t height ) {
			return place.m_left == left && place.m_top == top && place.m_width == width && place.m_height == height;
		}

		// where pictures go: centred on the centre pixel, the quickhud's sides
		// quickhud_reach from it, both scaled; the preview draws them there.
		bool test_picture_places( ) {
			// centred and side places, plain and scaled.
			bool ok = placed_at( centred_place( 5, 5, 1.0f ), -2, -2, 5, 5 ) &&
			          placed_at( centred_place( 4, 6, 2.0f ), -4, -6, 8, 12 );
			ok = ok && placed_at( side_place( 0, 8, 10, 1.0f ), -24, -5, 8, 10 ) &&
			     placed_at( side_place( 1, 8, 10, 1.0f ), 17, -5, 8, 10 );
			ok = ok && placed_at( side_place( 1, 8, 10, 2.0f ), 33, -10, 16, 20 );

			// a 2 by 2 red picture centred on an 8 pixel preview covers (3, 3) to (4, 4).
			const std::vector< std::uint8_t > red{ 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
			std::vector< std::uint8_t >       preview( 8 * 8 * 4, 0 );
			draw_picture( red.data( ), 2, 2, centred_place( 2, 2, 1.0f ), 8, preview.data( ) );
			const auto alpha = [ & ]( int x, int y ) {
				return preview[ ( static_cast< std::size_t >( y ) * 8 + static_cast< std::size_t >( x ) ) * 4 + 3 ];
			};

			ok = ok && alpha( 3, 3 ) == 255 && alpha( 4, 4 ) == 255 && alpha( 2, 3 ) == 0 && alpha( 5, 4 ) == 0 &&
			     preview[ ( 3 * 8 + 3 ) * 4 ] == 255;

			// one far outside is cut, not written past the buffer.
			draw_picture( red.data( ), 2, 2, { 100, 100, 2, 2 }, 8, preview.data( ) );
			return ok;
		}

		// a crosshair picture's layers: the outline's eight black copies
		// round it, then the picture in the crosshair's colour; the preview
		// multiplies the picture by the tint.
		bool test_picture_tint( ) {
			// by default, eight outline copies and the picture.
			crosshair_options_t options{ };
			picture_layer_t     layers[ max_picture_layers ];
			std::size_t         count = crosshair_picture_layers( 5, 5, options, 1.0f, layers );
			bool                ok    = count == max_picture_layers && layers[ 8 ].m_tint == 0xFFFFFFFFu &&
			          layers[ 8 ].m_place.m_left == -2 && layers[ 0 ].m_tint == 0xFF000000u &&
			          layers[ 0 ].m_place.m_left == -3 && layers[ 0 ].m_place.m_top == -3 &&
			          layers[ 7 ].m_place.m_left == -1 && layers[ 7 ].m_place.m_top == -1;

			// scaled: the outline too.
			count = crosshair_picture_layers( 5, 5, options, 2.0f, layers );
			ok    = ok && count == max_picture_layers && layers[ 0 ].m_place.m_left == layers[ 8 ].m_place.m_left - 2;

			// no outline, or an unseen crosshair: the picture alone, in the colour.
			options.m_colour  = 0x8000FF00u;
			options.m_outline = 0;
			count             = crosshair_picture_layers( 5, 5, options, 1.0f, layers );
			ok                = ok && count == 1 && layers[ 0 ].m_tint == 0x8000FF00u;
			options.m_outline = 1;
			options.m_colour  = 0x0000FF00u;
			ok                = ok && crosshair_picture_layers( 5, 5, options, 1.0f, layers ) == 1;

			// drawn as many pixels across as the size row, the height
			// kept in proportion, then scaled; 0 keeps its own size.
			options.m_pixels = 10.0f;
			ok               = ok && crosshair_picture_layers( 5, 3, options, 1.0f, layers ) == 1 &&
			     layers[ 0 ].m_place.m_width == 10 && layers[ 0 ].m_place.m_height == 6 &&
			     crosshair_picture_layers( 5, 3, options, 1.5f, layers ) == 1 && layers[ 0 ].m_place.m_width == 15 &&
			     layers[ 0 ].m_place.m_height == 9;
			options.m_pixels = 0.0f;
			ok               = ok && crosshair_picture_layers( 5, 3, options, 1.0f, layers ) == 1 && layers[ 0 ].m_place.m_width == 5;

			// a white pixel tinted half-opaque green; a grey one takes half the colour.
			const std::vector< std::uint8_t > white{ 255, 255, 255, 255 };
			const std::vector< std::uint8_t > grey{ 128, 128, 128, 255 };
			std::vector< std::uint8_t >       preview( 4 * 4 * 4, 0 );
			draw_picture( white.data( ), 1, 1, { 0, 0, 1, 1 }, 4, preview.data( ), 0x8000FF00u );
			const std::uint8_t* centre = &preview[ ( 2 * 4 + 2 ) * 4 ];
			ok                         = ok && centre[ 0 ] == 0 && centre[ 1 ] == 255 && centre[ 2 ] == 0 && centre[ 3 ] == 128;
			draw_picture( grey.data( ), 1, 1, { -1, -1, 1, 1 }, 4, preview.data( ), 0xFFFF0000u );
			const std::uint8_t* corner = &preview[ ( 1 * 4 + 1 ) * 4 ];

			return ok && corner[ 0 ] == 128 && corner[ 1 ] == 0 && corner[ 3 ] == 255;
		}

		// the styles list the pictures after their shapes.
		bool styles_list_pictures( crosshair_rig_t& rig, const TempFolder& folder ) {
			Config& config = rig.m_config;

			const setting_info_t* picture = config.info( config.find( style_setting ) );
			const setting_info_t* set     = config.info( config.find( quickhud_style_setting ) );
			bool                  ok      = picture && set && std::strcmp( config.text( config.find( style_setting ) ), "classic" ) == 0 &&
			          picture->m_choices && std::strcmp( picture->m_choices[ 0 ].m_id, "classic" ) == 0 &&
			          std::strcmp( picture->m_choices[ 5 ].m_id, "picture:broken" ) == 0 &&
			          std::strcmp( picture->m_choices[ 5 ].m_label, "broken (picture)" ) == 0 &&
			          std::strcmp( picture->m_choices[ 6 ].m_id, "picture:dot" ) == 0 &&
			          !picture->m_choices[ 7 ].m_id && std::strcmp( set->m_choices[ 3 ].m_id, hidden_choice ) == 0 &&
			          !set->m_choices[ 4 ].m_id;
			ok = ok && rig.m_crosshair.folder( ) == folder.file( "crosshairs" );

			return ok;
		}

		std::string row_colour( crosshair_rig_t& rig, std::size_t index ) {
			return rig.m_crosshair.picture_rows( )[ index ].m_colour;
		}

		// the rows carry the crosshair's colour (the outline's eight black copies, then the picture tinted) and follow
		// the colour, the outline and the scaling.
		bool picture_rows_follow_settings( crosshair_rig_t& rig ) {
			Config& config = rig.m_config;

			bool ok = rig.m_crosshair.picture_row_count( ) == max_picture_layers &&
			          row_colour( rig, 0 ) == "#000000FF" && row_colour( rig, 8 ) == "#FFFFFFFF";

			// a new colour and no outline reach the rows.
			ok = ok && config.set_text( config.find( colour_setting ), "#00FF0080" );
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == max_picture_layers &&
			     row_colour( rig, 0 ) == "#00000080" && row_colour( rig, 8 ) == "#00FF0080";
			ok = ok && config.set_decimal( config.find( outline_setting ), 0.0 );
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == 1 && row_colour( rig, 0 ) == "#00FF0080" &&
			     config.set_decimal( config.find( outline_setting ), 1.0 );

			// Point scaling loads it again, drawn nearest pixel.
			const std::string smooth = rig.m_crosshair.picture_rows( )[ 0 ].m_source;
			image_t           image{ };
			bool              nearest{ };
			ok = ok && config.set_text( config.find( scaling_setting ), point_choice );
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_rows( )[ 0 ].m_source != smooth &&
			     find_ui_image( rig.m_crosshair.picture_rows( )[ 0 ].m_source, image, &nearest ) && nearest;

			return ok;
		}

		// the picture settings list the folder's files and sets after the
		// shapes; without a drawing UI nothing is loaded and the shapes stay.
		bool test_picture_settings( ) {
			// a folder with a picture and a broken one.
			TempFolder        folder( "crosshair_settings" );
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );
			bool              ok  = std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs" ) ) ) &&
			          write_file( folder.file( "crosshairs/dot.png" ), png ) &&
			          write_file( folder.file( "crosshairs/broken.png" ), "not a picture" );

			// install with a UI, so pictures load.
			Ui   ui;  // no backend: its commands wait in the queue
			auto rig         = std::make_unique< crosshair_rig_t >( );
			rig->m_ui        = &ui;
			rig->m_user_data = folder.path( );
			ok               = ok && rig->install( );
			Config& config   = rig->m_config;

			ok = ok && styles_list_pictures( *rig, folder );

			// chosen, the picture is drawn by the document in place of the
			// shapes; one that isn't a PNG leaves the shapes.
			const std::size_t images = ui_image_count( );

			// the picture, and a new preview showing it.
			ok = ok && config.set_text( config.find( style_setting ), "picture:dot" ) &&
			     ui_image_count( ) == images + 2;

			// turn it on: the shapes aren't drawn.
			rig->m_crosshair.set_enabled( true, false );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			ok = ok && picture_rows_follow_settings( *rig );

			// a broken picture.
			ok = ok && config.set_text( config.find( style_setting ), "picture:broken" );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 8;

			// removing frees the pictures.
			rig->m_crosshair.remove( );

			return ok && ui_image_count( ) <= images;
		}

		// is this row the single player's row `from` moved by x, y?
		bool moved( crosshair_rig_t& rig, const std::vector< Crosshair::picture_row_view_t >& single, std::size_t index,
		            std::size_t from, std::int32_t x, std::int32_t y ) {
			const Crosshair::picture_row_view_t& row = rig.m_crosshair.picture_rows( )[ index ];

			return std::strcmp( row.m_source, single[ from ].m_source ) == 0 &&
			       row.m_left == single[ from ].m_left + x && row.m_top == single[ from ].m_top + y &&
			       row.m_width == single[ from ].m_width;
		}

		// split screen: each view's rows from its own robot's gun, then one set as views and guns go.
		bool draws_each_view( crosshair_rig_t& rig, const std::vector< Crosshair::picture_row_view_t >& single ) {
			const std::size_t one = max_picture_layers + 2;

			// both views: a set in each, round its own centre.
			rig.m_state.m_splitscreen = true;
			rig.m_views[ 0 ] = rig.m_views[ 1 ] = true;
			rig.m_centres[ 0 ][ 1 ]             = -180;
			rig.m_centres[ 1 ][ 1 ]             = 180;
			rig.frame( );
			bool ok = rig.m_crosshair.picture_row_count( ) == one * 2 && moved( rig, single, 0, 0, 0, -180 ) &&
			          moved( rig, single, one - 1, one - 1, 0, -180 ) && moved( rig, single, one, 0, 0, 180 ) &&
			          moved( rig, single, one * 2 - 1, one - 1, 0, 180 );

			// orange's gun goes: its view keeps the crosshair, loses its sides;
			// blue's is untouched.
			rig.m_second_gun = { };
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == one * 2 - 2 &&
			     moved( rig, single, one - 1, one - 1, 0, -180 ) && moved( rig, single, one, 0, 0, 180 ) &&
			     moved( rig, single, one * 2 - 3, max_picture_layers - 1, 0, 180 );

			// orange held full screen: orange's view alone, at the centre.
			rig.m_views[ 0 ]        = false;
			rig.m_centres[ 1 ][ 1 ] = 0;
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == max_picture_layers && moved( rig, single, 0, 0, 0, 0 );

			// no view known: the controlled robot's (blue's), at the centre.
			rig.m_views[ 1 ] = false;
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == one && moved( rig, single, 0, 0, 0, 0 ) &&
			     moved( rig, single, one - 1, one - 1, 0, 0 );
			rig.m_controlled = 1;
			rig.frame( );
			ok = ok && rig.m_crosshair.picture_row_count( ) == max_picture_layers;

			return ok;
		}

		// split screen draws the pictures in each view's centre from its own robot's gun, and a gone gun changes only
		// its view. Held full screen or with no view known, one set; outside split screen as before.
		bool test_split_pictures( ) {
			// a crosshair picture and a complete set.
			TempFolder        folder( "crosshair_split" );
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );
			bool              ok =
			    std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs/set1" ) ) ) &&
			    write_file( folder.file( "crosshairs/dot.png" ), png );

			for( const auto& side : set_files ) {
				for( const char* file : side )
					ok = ok && write_file( folder.file( ( std::string( "crosshairs/set1/" ) + file ).c_str( ) ), png );
			}

			// both chosen, both robots holding a gun.
			Ui   ui;  // no backend: its commands wait in the queue
			auto rig         = std::make_unique< crosshair_rig_t >( );
			rig->m_ui        = &ui;
			rig->m_user_data = folder.path( );
			ok               = ok && rig->install( );
			Config& config   = rig->m_config;
			ok               = ok && config.set_text( config.find( style_setting ), "picture:dot" ) &&
			     config.set_text( config.find( quickhud_style_setting ), "pictures:set1" );
			rig->m_crosshair.set_enabled( true, true );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_gun = rig->m_second_gun = { true, { true, true }, { true, false } };

			// one player first: the crosshair's nine layers and both sides.
			rig->frame( );
			const std::size_t                            one = max_picture_layers + 2;
			std::vector< Crosshair::picture_row_view_t > single( rig->m_crosshair.picture_rows( ),
			                                                     rig->m_crosshair.picture_rows( ) +
			                                                         rig->m_crosshair.picture_row_count( ) );
			ok = ok && single.size( ) == one;

			ok = ok && draws_each_view( *rig, single );

			// one player again: the rows as at first.
			rig->m_state.m_splitscreen = false;
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == one && moved( *rig, single, 0, 0, 0, 0 ) &&
			     moved( *rig, single, one - 1, one - 1, 0, 0 );
			rig->m_crosshair.remove( );

			return ok;
		}

		constexpr test_t tests[]{
		    { "crosshair_split_pictures", test_split_pictures },
		    { "crosshair_png_decode", test_png_decode },
		    { "crosshair_picture_scan", test_picture_scan },
		    { "crosshair_picture_load", test_picture_load },
		    { "crosshair_picture_places", test_picture_places },
		    { "crosshair_picture_tint", test_picture_tint },
		    { "crosshair_picture_settings", test_picture_settings },
		};
	}

	test_table_t crosshair_pictures_tests( ) noexcept {
		return make_table( tests );
	}
}
