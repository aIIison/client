// the crosshair's preview in Settings: its pixels, its likeness of the game's own, and how large it is.

#include "crosshair_test_support.h"
#include "test_support.h"
#include "tests.h"

#include "config.h"
#include "hud/crosshair.h"
#include "hud/crosshair_shapes.h"
#include "render/ui_image.h"
#include "render/ui_images.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <string>

namespace p2sr::tests {
	namespace {
		using crosshair::clear_image;
		using crosshair::indicator_row;
		using crosshair::pixels_row;
		using crosshair::rasterize;
		using crosshair::rasterize_stock_indicator;
		using crosshair::rect_list_t;
		using crosshair::resolution_setting;
		using crosshair::section;
		using crosshair::stock_indicator_reach;
		using crosshair::style_setting;

		// a pixel of an image, x and y from its centre pixel: red, green, blue and alpha.
		const std::uint8_t* pixel_at( const image_t& image, std::int32_t x, std::int32_t y ) {
			return &image.m_pixels[ crosshair::pixel_offset( x + image.m_width / 2, y + image.m_height / 2, image.m_width ) ];
		}

		bool looks( const std::uint8_t* pixel, int red, int green, int blue, int alpha ) {
			const int wanted[ 4 ]{ red, green, blue, alpha };
			return std::equal( pixel, pixel + 4, wanted, []( int shown, int value ) { return std::abs( shown - value ) <= 1; } );
		}

		// rects are cut at the image's edges, and a colour with alpha is laid over another.
		bool test_rasterize( ) {
			// one solid red pixel, and one rect mostly outside a picture of 4 by 4.
			image_t     image = clear_image( 4, 4 );
			rect_list_t rects{ };
			rects.add( { 0, 0, 1, 1, 0xFFFF0000u, 1 } );
			rects.add( { -10, -10, 9, 9, 0xFF0000FFu, 2 } );  // the top-left pixel only
			rasterize( rects, image );

			// each covers only its own pixels.
			checks_t check;
			check( looks( pixel_at( image, 0, 0 ), 255, 0, 0, 255 ) );
			check( looks( pixel_at( image, -2, -2 ), 0, 0, 255, 255 ) );
			check( looks( pixel_at( image, -1, -1 ), 0, 0, 0, 0 ) );
			check( looks( pixel_at( image, 1, 1 ), 0, 0, 0, 0 ) );

			// half-opaque white over the red: pink, solid. over nothing: white, half opaque.
			rects.m_count = 0;
			rects.add( { 0, 0, 1, 1, 0x80FFFFFFu, 3 } );
			rects.add( { 1, 1, 1, 1, 0x80FFFFFFu, 4 } );
			rasterize( rects, image );
			check( looks( pixel_at( image, 0, 0 ), 255, 128, 128, 255 ) );
			check( looks( pixel_at( image, 1, 1 ), 255, 255, 255, 128 ) );

			// a fraction of a pixel: as much of it as the rect covers.
			image         = clear_image( 4, 4 );
			rects.m_count = 0;
			rects.add( { -1.5f, -2, 2, 0.5f, 0xFFFFFFFFu, 5 } );
			rasterize( rects, image );
			check( looks( pixel_at( image, -2, -2 ), 255, 255, 255, 64 ) );
			check( looks( pixel_at( image, -1, -2 ), 255, 255, 255, 128 ) );
			check( looks( pixel_at( image, 0, -2 ), 255, 255, 255, 64 ) );
			check( looks( pixel_at( image, 1, -2 ), 0, 0, 0, 0 ) );
			check( looks( pixel_at( image, -2, -1 ), 0, 0, 0, 0 ) );

			// one that is wider than high has its centre pixel in its middle too.
			image         = clear_image( 6, 2 );
			rects.m_count = 0;
			rects.add( { -3, 0, 1, 9, 0xFFFF0000u, 6 } );
			rasterize( rects, image );
			check( looks( pixel_at( image, -3, 0 ), 255, 0, 0, 255 ) && looks( pixel_at( image, -3, -1 ), 0, 0, 0, 0 ) );

			return check.m_passed;
		}

		// how opaque a pixel of the game's portal indicator is, read off a capture of it with the blue portal placed and taken
		// to what the menu needs for the same look; x and y from the centre pixel.
		struct seen_pixel_t {
			int m_x;
			int m_y;
			int m_opacity;
		};

		// the blue bracket, filled: its tip, a row through its outline, a gap, the filling, a gap and the outline, and its tail.
		constexpr seen_pixel_t blue_pixels[]{
		    { -12, -38, 208 },
		    { -10, -38, 83 },
		    { -5, -38, 255 },
		    { 4, -38, 255 },
		    { 13, -36, 201 },
		    { -26, -20, 0 },
		    { -24, -20, 195 },
		    { -22, -20, 137 },
		    { -20, -20, 255 },
		    { -18, -20, 254 },
		    { -16, -20, 137 },
		    { -14, -20, 189 },
		    { -12, -20, 0 },
		    { -28, 0, 226 },
		    { -25, 0, 253 },
		    { -22, 0, 164 },
		    { -27, 15, 169 },
		    { -24, 15, 183 },
		    { -27, 23, 0 },
		};

		// the orange one, whose portal isn't placed: only its outline, from its tail to its tip.
		constexpr seen_pixel_t orange_pixels[]{
		    { 24, -24, 0 },
		    { 22, -18, 153 },
		    { 25, -18, 123 },
		    { 20, 0, 109 },
		    { 23, 0, 0 },
		    { 26, 0, 134 },
		    { 10, 20, 0 },
		    { 13, 20, 123 },
		    { 17, 20, 0 },
		    { 22, 20, 129 },
		    { 25, 20, 0 },
		    { -13, 36, 116 },
		    { 0, 37, 0 },
		    { 12, 36, 148 },
		    { -7, 40, 150 },
		    { 6, 40, 151 },
		};

		// is each pixel as opaque as the game's, and in its bracket's colour? ours has an outline of its own, so up to a tenth
		// is no difference.
		template < std::size_t count >
		bool looks_like( const image_t& image, const seen_pixel_t ( &pixels )[ count ], int red, int green, int blue ) {
			bool alike = true;

			for( const seen_pixel_t& seen : pixels ) {
				const std::uint8_t* const pixel    = pixel_at( image, seen.m_x, seen.m_y );
				const bool                coloured = pixel[ 3 ] == 0 || looks( pixel, red, green, blue, pixel[ 3 ] );
				if( coloured && std::abs( pixel[ 3 ] - seen.m_opacity ) <= 26 )
					continue;

				std::printf( "\n  at %d %d: %d %d %d, opacity %d instead of %d", seen.m_x, seen.m_y, pixel[ 0 ], pixel[ 1 ],
				             pixel[ 2 ], pixel[ 3 ], seen.m_opacity );
				alike = false;
			}

			return alike;
		}

		// how many of an image's bytes aren't 0.
		std::ptrdiff_t drawn_bytes( const image_t& image ) {
			const auto empty = std::count( image.m_pixels.begin( ), image.m_pixels.end( ), std::uint8_t{ 0 } );
			return static_cast< std::ptrdiff_t >( image.m_pixels.size( ) ) - empty;
		}

		// the preview's likeness of the game's own: five dots, and around them the portal indicator's two brackets.
		bool test_stock_likeness( ) {
			rect_list_t dots{ };
			crosshair::stock_crosshair_rects( 2.0f, dots );
			if( !( dots.m_count == 5 && dots.m_rects[ 0 ].m_x == 0.0f && dots.m_rects[ 1 ].m_x == -20.0f &&
			       dots.m_rects[ 4 ].m_y == 20.0f && dots.m_rects[ 4 ].m_width == 1.0f ) )
				return false;

			// the brackets, as the game's are.
			image_t image = clear_image( 256, 256 );
			rasterize_stock_indicator( 1.0f, image );
			const bool blue   = looks_like( image, blue_pixels, 111, 184, 255 );
			const bool orange = looks_like( image, orange_pixels, 255, 184, 86 );

			// none of it is further out than the preview's picture makes room for.
			constexpr int side{ 2 * static_cast< int >( stock_indicator_reach ) };
			image_t       fitted = clear_image( side, side );
			rasterize_stock_indicator( 1.0f, fitted );
			const bool whole = drawn_bytes( fitted ) == drawn_bytes( image );

			// twice as large, the filling is twice as far out.
			image = clear_image( 256, 256 );
			rasterize_stock_indicator( 2.0f, image );
			const bool larger = pixel_at( image, -38, -39 )[ 3 ] == 255 && pixel_at( image, -20, -20 )[ 3 ] == 0 &&
			                    pixel_at( image, -52, -40 )[ 3 ] == 0;

			if( !( blue && orange && whole && larger ) )
				std::printf( "\n  blue=%d orange=%d whole=%d larger=%d\n", blue, orange, whole, larger );

			return blue && orange && whole && larger;
		}

		// the preview as it is shown; empty when the page would stretch it.
		image_t shown_preview( const crosshair_rig_t& rig ) {
			image_t image{ };
			if( !find_ui_image( rig.preview( ).c_str( ), image ) || image.m_width != rig.preview_width( ) )
				return { };

			return image;
		}

		// how far its pixels go along its middle row.
		std::int32_t drawn_width( const crosshair_rig_t& rig ) {
			const image_t image = shown_preview( rig );
			std::int32_t  first = image.m_width;
			std::int32_t  last  = -1;

			for( std::int32_t x = 0; x < image.m_width; ++x ) {
				if( !pixel_at( image, x - image.m_width / 2, 0 )[ 3 ] )
					continue;

				first = std::min( first, x );
				last  = x;
			}

			return std::max( last - first + 1, 0 );
		}

		// the preview is as large as the crosshair in the game: in the window's pixels, and with Scale with resolution drawn
		// again when its height changes, at the menu too.
		bool test_preview_size( ) {
			// the crosshair alone, in its own size.
			auto               rig       = std::make_unique< crosshair_rig_t >( );
			Config&            config    = rig->m_config;
			const setting_id_t indicator = config.add( { indicator_row, "client", section, "Portal indicator", "",
			                                             setting_type_t::toggle, 1.0, 0.0, 0.0, nullptr } );
			const setting_id_t pixels    = config.add( { pixels_row, "client", section, "Size", "", setting_type_t::integer,
			                                             21.0, 0.0, 256.0, nullptr } );
			if( !rig->install( ) || !config.set_toggle( indicator, false ) )
				return false;

			rig->switch_rows( true, true );

			// its picture is no larger than it has to be, so that a dragged slider draws little.
			const bool stock = drawn_width( *rig ) == 21 && rig->preview_width( ) == 22;
			config.set_integer( pixels, 42 );
			const bool sized = drawn_width( *rig ) == 41;

			// the game's crosshair stays as it is at 0, whatever the window.
			rig->set_window_height( 2160.0f );
			config.set_integer( pixels, 0 );
			config.set_toggle( config.find( resolution_setting ), true );
			const bool left_alone = drawn_width( *rig ) == 21;

			// 2 in the middle and each way a gap of 3, an arm of 6 and an outline of 1: twice as large, then not.
			config.set_text( config.find( style_setting ), "classic" );
			const bool        scaled = drawn_width( *rig ) == 44;
			const std::string before = rig->preview( );
			rig->frame( );
			const bool still = rig->preview( ) == before;
			rig->set_window_height( 1080.0f );
			rig->frame( );
			const bool follows = rig->preview( ) != before && drawn_width( *rig ) == 22;
			rig->m_client.stop( );

			if( !( stock && sized && left_alone && scaled && still && follows ) )
				std::printf( "\n  stock=%d sized=%d left alone=%d scaled=%d still=%d follows=%d\n", stock, sized, left_alone,
				             scaled, still, follows );

			return stock && sized && left_alone && scaled && still && follows;
		}

		// the game's portal indicator in the preview: it goes by the size row as in the game, and a large one is drawn no
		// higher than the page can show it.
		bool test_preview_indicator( ) {
			auto               rig    = std::make_unique< crosshair_rig_t >( );
			Config&            config = rig->m_config;
			const setting_id_t pixels = config.add( { pixels_row, "client", section, "Size", "", setting_type_t::integer,
			                                          21.0, 0.0, 256.0, nullptr } );
			rig->set_window_height( 2160.0f );
			if( !rig->install( ) || !config.set_toggle( config.find( resolution_setting ), true ) )
				return false;

			// twice as large as at 1080p, beside a shape too.
			constexpr int stock_width{ 2 * static_cast< int >( stock_indicator_reach ) };
			const bool    scaled = rig->preview_width( ) == 2 * stock_width;
			config.set_text( config.find( style_setting ), "classic" );
			const bool beside = rig->preview_width( ) == 2 * stock_width;

			// at 0 the game draws it at its stock size, whatever the crosshair is.
			config.set_integer( pixels, 0 );
			const bool left_alone = rig->preview_width( ) == stock_width;

			// the page has no room for more than 372 of 900 dp.
			config.set_text( config.find( style_setting ), crosshair::stock_choice );
			config.set_integer( pixels, 256 );
			const image_t large = shown_preview( *rig );
			const bool    cut   = large.m_width > large.m_height && large.m_height >= 892 && large.m_height <= 894;
			rig->m_client.stop( );

			if( !( scaled && beside && left_alone && cut ) )
				std::printf( "\n  scaled=%d beside=%d left alone=%d cut=%d (%d by %d)\n", scaled, beside, left_alone, cut,
				             large.m_width, large.m_height );

			return scaled && beside && left_alone && cut;
		}

		constexpr test_t tests[]{
		    { "crosshair_rasterize", test_rasterize },
		    { "crosshair_stock_likeness", test_stock_likeness },
		    { "crosshair_preview_size", test_preview_size },
		    { "crosshair_preview_indicator", test_preview_indicator },
		};
	}

	const add_tests_t add{ tests };
}
