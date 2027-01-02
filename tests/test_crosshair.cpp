#include "crosshair_test_support.h"
#include "tests.h"

#include "config.h"
#include "hud/crosshair.h"
#include "hud/crosshair_migration.h"
#include "hud/crosshair_pictures.h"
#include "hud/crosshair_shapes.h"
#include "settings/settings_model.h"
#include "text.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "world/world_draw.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// the custom crosshair and quickhud: the shapes, the colours, the
// preview's pixels, the options from the settings, and the feature drawing
// into the overlay's crosshair layer.
namespace p2sr::tests {
	namespace {
		using crosshair::alpha_setting;
		using crosshair::blue_setting;
		using crosshair::centre_dot_setting;
		using crosshair::chosen_picture;
		using crosshair::colour_setting;
		using crosshair::crosshair_options;
		using crosshair::crosshair_options_t;
		using crosshair::crosshair_rects;
		using crosshair::crosshair_style_t;
		using crosshair::hidden_choice;
		using crosshair::hidden_setting;
		using crosshair::indicator_row;
		using crosshair::max_picture_side;
		using crosshair::migrate_settings;
		using crosshair::old_crosshair_row;
		using crosshair::old_indicator_row;
		using crosshair::old_thickness_setting;
		using crosshair::orange_setting;
		using crosshair::parse_colour;
		using crosshair::picture_setting;
		using crosshair::pixels_row;
		using crosshair::point_choice;
		using crosshair::quickhud_options;
		using crosshair::quickhud_options_t;
		using crosshair::quickhud_picture_setting;
		using crosshair::quickhud_rects;
		using crosshair::quickhud_style_setting;
		using crosshair::quickhud_style_t;
		using crosshair::rasterize;
		using crosshair::rect_list_t;
		using crosshair::rect_t;
		using crosshair::resolution_mode;
		using crosshair::resolution_scale;
		using crosshair::resolution_setting;
		using crosshair::scale_row;
		using crosshair::scaling_setting;
		using crosshair::scaling_t;
		using crosshair::section;
		using crosshair::set_files;
		using crosshair::settings_version;
		using crosshair::settings_version_setting;
		using crosshair::shapes_choice;
		using crosshair::size_mode_setting;
		using crosshair::size_setting;
		using crosshair::snapped_thickness;
		using crosshair::stock_choice;
		using crosshair::style_setting;
		using crosshair::thickness_setting;

		bool is( const rect_t& rect, float x, float y, float width, float height ) {
			return rect.m_x == x && rect.m_y == y && rect.m_width == width && rect.m_height == height;
		}

		// the outline first, keys that stay, and scaling, smooth or by whole pixels.
		bool outlines_and_scales( crosshair_options_t options ) {
			rect_list_t rects{ };

			// classic with the centre dot and an outline: five outlines first.
			options.m_style      = crosshair_style_t::classic;
			options.m_centre_dot = true;
			options.m_outline    = 1;
			options.m_colour     = 0x8000FF00u;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 10 && is( rects.m_rects[ 0 ], -8, -2, 6, 4 ) &&
			       rects.m_rects[ 0 ].m_colour == 0x80000000u && rects.m_rects[ 9 ].m_colour == 0x8000FF00u &&
			       is( rects.m_rects[ 9 ], -1, -1, 2, 2 ) ) )
				return false;

			// each part keeps its key from one build to the next.
			const std::uint32_t key = rects.m_rects[ 5 ].m_key;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_rects[ 5 ].m_key == key && rects.m_rects[ 0 ].m_key != key ) )
				return false;

			// twice as big: every length doubles.
			options.m_outline    = 0;
			options.m_centre_dot = false;
			crosshair_rects( options, 2.0f, rects );
			if( !( rects.m_count == 4 && is( rects.m_rects[ 0 ], -14, -2, 8, 4 ) ) )
				return false;

			// smaller: smooth keeps the fraction; Point keeps whole pixels,
			// the thickness a pixel at least.
			options.m_thickness = 1;
			crosshair_rects( options, 0.4f, rects );
			if( !( rects.m_count == 4 && rects.m_rects[ 0 ].m_height == 0.4f ) )
				return false;

			options.m_scaling = scaling_t::point;
			crosshair_rects( options, 0.4f, rects );
			if( !( rects.m_count == 4 && rects.m_rects[ 0 ].m_height == 1.0f && rects.m_rects[ 0 ].m_width == 2.0f ) )
				return false;

			options.m_scaling = scaling_t::smooth;

			return true;
		}

		// fractions of a pixel, rounded by Point; no arms draw nothing.
		bool draws_fractions( crosshair_options_t options ) {
			rect_list_t rects{ };

			// fractions: a thickness of 0.5 round the centre pixel's
			// middle, arms 2.5 long; Point rounds them to whole pixels.
			options.m_thickness = 0.5f;
			options.m_size      = 2.5f;
			options.m_gap       = 1.5f;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 4 && is( rects.m_rects[ 0 ], -3.75f, 0.25f, 2.5f, 0.5f ) &&
			       is( rects.m_rects[ 1 ], 2.25f, 0.25f, 2.5f, 0.5f ) ) )
				return false;

			options.m_scaling = scaling_t::point;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 4 && is( rects.m_rects[ 0 ], -5, 0, 3, 1 ) &&
			       is( rects.m_rects[ 1 ], 3, 0, 3, 1 ) ) )
				return false;

			options.m_scaling = scaling_t::smooth;

			// no arms: nothing.
			options.m_size = 0;
			crosshair_rects( options, 1.0f, rects );

			return rects.m_count == 0;
		}

		// the classic crosshair: four arms gap pixels from a centre block
		// thickness wide, the same on every side; the T leaves out the top
		// arm, the dot only the block; the outline comes first, black.
		bool test_crosshair_shapes( ) {
			rect_list_t         rects{ };
			crosshair_options_t options{ };

			// a plain classic crosshair: no outline, one pixel thick.
			options.m_size      = 4;
			options.m_gap       = 2;
			options.m_thickness = 1;
			options.m_outline   = 0;

			// each arm starts at the gap and reaches the size past it.
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 4 && is( rects.m_rects[ 0 ], -6, 0, 4, 1 ) &&
			       is( rects.m_rects[ 1 ], 3, 0, 4, 1 ) && is( rects.m_rects[ 2 ], 0, -6, 1, 4 ) &&
			       is( rects.m_rects[ 3 ], 0, 3, 1, 4 ) ) )
				return false;

			// thickness 2: the block covers -1 to 1, the arms keep 2 from it.
			options.m_thickness = 2;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 4 && is( rects.m_rects[ 0 ], -7, -1, 4, 2 ) &&
			       is( rects.m_rects[ 1 ], 3, -1, 4, 2 ) ) )
				return false;

			// the T has three arms, the dot only the block.
			options.m_style = crosshair_style_t::t_shape;
			crosshair_rects( options, 1.0f, rects );
			if( rects.m_count != 3 )
				return false;

			options.m_style = crosshair_style_t::dot;
			crosshair_rects( options, 1.0f, rects );
			if( !( rects.m_count == 1 && is( rects.m_rects[ 0 ], -1, -1, 2, 2 ) ) )
				return false;

			// the outline and the fractions go on from these options, classic again.
			options.m_style = crosshair_style_t::classic;

			return outlines_and_scales( options ) && draws_fractions( options );
		}

		// the quickhud: nothing without the gun; a side per portal the gun
		// fires, blue left and orange right, filled while placed.
		bool test_quickhud_shapes( ) {
			rect_list_t        rects{ };
			quickhud_options_t options{ };
			quickhud_state_t   state{ };

			// nothing to show without the gun.
			quickhud_rects( options, state, 1.0f, rects );
			if( rects.m_count != 0 )
				return false;

			// holding a gun that fires both portals, with blue's placed.
			state.m_held          = true;
			state.m_can_fire[ 0 ] = state.m_can_fire[ 1 ] = true;
			state.m_placed[ 0 ]                           = true;
			quickhud_rects( options, state, 1.0f, rects );

			// brackets: three rects a side; the placed one solid, the other a third as opaque.
			if( !( rects.m_count == 6 && rects.m_rects[ 0 ].m_colour == options.m_blue &&
			       rects.m_rects[ 0 ].m_x < 0.0f && rects.m_rects[ 3 ].m_colour == with_alpha( options.m_orange, 85 ) &&
			       rects.m_rects[ 3 ].m_x > 0.0f && rects.m_rects[ 0 ].m_x + rects.m_rects[ 0 ].m_width == -16.0f &&
			       rects.m_rects[ 3 ].m_x == 17.0f ) )
				return false;

			// the bars, with only blue placed.
			options.m_style = quickhud_style_t::bars;
			quickhud_rects( options, state, 1.0f, rects );

			// a filled bar for blue, an outline of four for orange.
			if( !( rects.m_count == 5 && is( rects.m_rects[ 0 ], -20, -10, 4, 20 ) &&
			       rects.m_rects[ 1 ].m_colour == options.m_orange ) )
				return false;

			// the squares, with both placed.
			options.m_style     = quickhud_style_t::squares;
			state.m_placed[ 1 ] = true;
			quickhud_rects( options, state, 1.0f, rects );
			if( !( rects.m_count == 2 && is( rects.m_rects[ 0 ], -22, -3, 6, 6 ) &&
			       is( rects.m_rects[ 1 ], 17, -3, 6, 6 ) ) )
				return false;

			// a gun that fires only blue: no orange side.
			state.m_can_fire[ 1 ] = false;
			quickhud_rects( options, state, 1.0f, rects );
			if( rects.m_count != 1 )
				return false;

			// and the gun put away again.
			state.m_held = false;
			quickhud_rects( options, state, 1.0f, rects );

			return rects.m_count == 0;
		}

		bool test_colours( ) {
			// six digits, with or without the hash.
			std::uint32_t colour = 7;

			if( !( parse_colour( "#40a0FF", colour ) && colour == 0xFF40A0FFu && parse_colour( "00ff00", colour ) &&
			       colour == 0xFF00FF00u ) )
				return false;

			// alpha digits, and the short forms the colour picker reads too.
			if( !( parse_colour( "#00FF0080", colour ) && colour == 0x8000FF00u && parse_colour( "#0f0", colour ) &&
			       colour == 0xFF00FF00u ) )
				return false;

			// anything else is refused and leaves the colour alone.
			colour = 7;
			if( !( !parse_colour( "#12345", colour ) && !parse_colour( "#1234567", colour ) &&
			       !parse_colour( "zz0000", colour ) && !parse_colour( nullptr, colour ) && !parse_colour( "", colour ) &&
			       colour == 7 ) )
				return false;

			// alpha is replaced and kept within range.
			return with_alpha( 0xFF102030u, 128 ) == 0x80102030u &&
			       with_alpha( 0xFF102030u, 300 ) == 0xFF102030u && with_alpha( 0xFF102030u, -1 ) == 0x00102030u;
		}

		// the preview's pixels: the centre pixel at side / 2, cut at the edges,
		// and a colour with alpha laid over another.
		bool test_rasterize( ) {
			// one solid red pixel, and one rect mostly outside a 4 pixel picture.
			constexpr std::int32_t      side = 4;
			std::vector< std::uint8_t > pixels( side * side * 4, 0 );
			rect_list_t                 rects{ };
			rects.add( { 0, 0, 1, 1, 0xFFFF0000u, 1 } );
			rects.add( { -10, -10, 9, 9, 0xFF0000FFu, 2 } );  // the top-left pixel only
			rasterize( rects, side, pixels.data( ) );

			// each covers only its own pixels.
			const auto at = [ & ]( int x, int y ) { return pixels.data( ) + ( y * side + x ) * 4; };
			if( !( at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] == 0 && at( 2, 2 )[ 3 ] == 255 &&
			       at( 0, 0 )[ 2 ] == 255 && at( 0, 0 )[ 3 ] == 255 && at( 1, 1 )[ 3 ] == 0 && at( 3, 3 )[ 3 ] == 0 ) )
				return false;

			// half-opaque white over the red: pink, solid.
			rects.m_count = 0;
			rects.add( { 0, 0, 1, 1, 0x80FFFFFFu, 3 } );
			rasterize( rects, side, pixels.data( ) );
			if( !( at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] >= 127 && at( 2, 2 )[ 1 ] <= 129 &&
			       at( 2, 2 )[ 3 ] == 255 ) )
				return false;

			// half-opaque over nothing: the colour, half opaque.
			rects.m_count = 0;
			rects.add( { 1, 1, 1, 1, 0x80FFFFFFu, 4 } );
			rasterize( rects, side, pixels.data( ) );
			if( !( at( 3, 3 )[ 0 ] == 255 && at( 3, 3 )[ 3 ] == 128 ) )
				return false;

			// a fraction of a pixel: as much of it as the rect covers.
			std::fill( pixels.begin( ), pixels.end( ), std::uint8_t{ 0 } );
			rects.m_count = 0;
			rects.add( { -1.5f, -2, 2, 0.5f, 0xFFFFFFFFu, 5 } );
			rasterize( rects, side, pixels.data( ) );

			return at( 0, 0 )[ 3 ] >= 63 && at( 0, 0 )[ 3 ] <= 64 && at( 1, 0 )[ 3 ] >= 127 &&
			       at( 1, 0 )[ 3 ] <= 128 && at( 2, 0 )[ 3 ] >= 63 && at( 2, 0 )[ 3 ] <= 64 && at( 3, 0 )[ 3 ] == 0 &&
			       at( 0, 1 )[ 3 ] == 0;
		}

		// how opaque a pixel of the game's portal indicator is, read off a capture of it with the blue portal placed and taken
		// to what the menu needs for the same look; x and y from the centre pixel.
		struct seen_pixel_t {
			int m_x;
			int m_y;
			int m_opacity;
		};

		// a row through the blue half: its outline, a gap, the filling, a gap and the outline. then one through the orange
		// half, which is only its outline.
		constexpr seen_pixel_t seen_pixels[]{
		    { -26, -20, 0 },
		    { -24, -20, 195 },
		    { -22, -20, 137 },
		    { -20, -20, 255 },
		    { -18, -20, 254 },
		    { -16, -20, 137 },
		    { -14, -20, 189 },
		    { -12, -20, 0 },
		    { 10, 20, 0 },
		    { 13, 20, 123 },
		    { 17, 20, 0 },
		    { 22, 20, 129 },
		    { 25, 20, 0 },
		};

		// the preview's likeness of the game's own: five dots, and around them the two halves of the portal indicator.
		bool test_stock_likeness( ) {
			rect_list_t dots{ };
			crosshair::stock_crosshair_rects( 2.0f, dots );
			if( !( dots.m_count == 5 && dots.m_rects[ 0 ].m_x == 0.0f && dots.m_rects[ 1 ].m_x == -20.0f &&
			       dots.m_rects[ 4 ].m_y == 20.0f && dots.m_rects[ 4 ].m_width == 1.0f ) )
				return false;

			constexpr std::int32_t      side = 256;
			std::vector< std::uint8_t > pixels( side * side * 4, 0 );
			const auto                  at = [ & ]( int x, int y ) { return &pixels[ crosshair::pixel_offset( x + side / 2, y + side / 2, side ) ]; };

			// as opaque as the game's, and each half in its colour.
			crosshair::rasterize_stock_indicator( 1.0f, side, pixels.data( ) );

			for( const seen_pixel_t& seen : seen_pixels ) {
				const std::uint8_t* const pixel = at( seen.m_x, seen.m_y );
				const int                 blue  = seen.m_x < 0 ? 255 : 86;

				if( std::abs( pixel[ 3 ] - seen.m_opacity ) > 20 || ( pixel[ 3 ] > 0 && pixel[ 2 ] != blue ) ) {
					std::printf( "\n  at %d %d: opacity %d, blue %d\n", seen.m_x, seen.m_y, pixel[ 3 ], pixel[ 2 ] );
					return false;
				}
			}

			// none of it is further out than the preview's picture makes room for.
			constexpr int               reach{ static_cast< int >( crosshair::stock_indicator_reach ) };
			std::vector< std::uint8_t > fitted( reach * 2 * reach * 2 * 4, 0 );
			crosshair::rasterize_stock_indicator( 1.0f, reach * 2, fitted.data( ) );

			if( std::count( pixels.begin( ), pixels.end( ), std::uint8_t{ 0 } ) - std::count( fitted.begin( ), fitted.end( ), std::uint8_t{ 0 } ) !=
			    static_cast< std::ptrdiff_t >( pixels.size( ) - fitted.size( ) ) ) {
				std::printf( "\n  the indicator is cut at its reach\n" );
				return false;
			}

			// twice as large, the filling is twice as far out.
			std::fill( pixels.begin( ), pixels.end( ), std::uint8_t{ 0 } );
			crosshair::rasterize_stock_indicator( 2.0f, side, pixels.data( ) );
			return at( -38, -39 )[ 3 ] == 255 && at( -20, -20 )[ 3 ] == 0 && at( -52, -40 )[ 3 ] == 0;
		}

		// the changed settings reach both sets of options.
		bool options_follow_settings( crosshair_rig_t& rig ) {
			Config& config = rig.m_config;

			// change the styles, colours, thickness and scaling.
			if( !( config.set_text( config.find( style_setting ), "t_dot" ) &&
			       config.set_text( config.find( colour_setting ), "#00ff0080" ) &&
			       config.set_text( config.find( quickhud_style_setting ), "squares" ) &&
			       config.set_text( config.find( blue_setting ), "nonsense" ) &&
			       config.set_decimal( config.find( thickness_setting ), 0.5 ) &&
			       config.set_text( config.find( scaling_setting ), point_choice ) ) )
				return false;

			// both sets of options follow.
			const crosshair_options_t options = crosshair_options( config );
			const quickhud_options_t  hud     = quickhud_options( config );

			if( !( options.m_style == crosshair_style_t::t_shape && options.m_colour == 0x8000FF00u &&
			       options.m_centre_dot && hud.m_style == quickhud_style_t::squares && hud.m_blue == 0xFF40A0FFu &&
			       hud.m_orange == 0xFFFFA020u && options.m_thickness == 0.5f && options.m_scaling == scaling_t::point &&
			       hud.m_scaling == scaling_t::point ) )
				return false;

			// Scale with resolution, which tells the stock crosshair.
			const int changes = rig.m_stock_changes;
			if( !( !resolution_mode( config ) && !rig.m_crosshair.resolution( ) &&
			       config.set_toggle( config.find( resolution_setting ), true ) && resolution_mode( config ) &&
			       rig.m_crosshair.resolution( ) && rig.m_stock_changes == changes + 1 &&
			       std::strcmp( chosen_picture( config ), "" ) == 0 ) )
				return false;

			// the game's own look leads both lists, and Hidden is in none; the thickness starts at a step.
			const setting_info_t* style     = config.info( config.find( style_setting ) );
			const setting_info_t* indicator = config.info( config.find( quickhud_style_setting ) );
			const setting_info_t* thickness = config.info( config.find( thickness_setting ) );

			if( !( indicator && std::strcmp( indicator->m_choices[ 0 ].m_id, stock_choice ) == 0 &&
			       std::strcmp( style->m_choices[ 0 ].m_id, stock_choice ) == 0 && !indicator->m_choices[ 4 ].m_id && thickness &&
			       thickness->m_minimum == 0.5 ) )
				return false;

			// a picture's size is the crosshair size row's, 0 without it.
			if( !( crosshair_options( config ).m_pixels == 0.0f &&
			       config.add( { pixels_row, "client", section, "Crosshair size", "", setting_type_t::integer, 21.0, 0.0,
			                     256.0, nullptr } ) != invalid_setting &&
			       crosshair_options( config ).m_pixels == 21.0f ) )
				return false;

			return true;
		}

		// the rows fit, the old settings are hidden, and a Config without them gives the defaults.
		bool rows_and_defaults( const Config& config ) {
			// every row's description fits its row whole.
			for( setting_id_t setting = 0; setting < config.count( ); ++setting )
				if( !( std::strlen( config.info( setting )->m_description ) < sizeof( settings::row_t::m_description ) ) )
					return false;

			// the styles say what the player's own pictures have to be.
			const char* picture = config.info( config.find( style_setting ) )->m_description;
			const char* set     = config.info( config.find( quickhud_style_setting ) )->m_description;
			if( !std::strstr( picture, std::to_string( max_picture_side ).c_str( ) ) )
				return false;

			for( const auto& side : set_files ) {
				for( const char* file : side )
					if( !std::strstr( set, file ) )
						return false;
			}

			// the old settings are hidden.
			const setting_info_t* dot = config.info( config.find( centre_dot_setting ) );
			if( !( dot && dot->m_store == setting_store_t::state &&
			       config.integer( config.find( settings_version_setting ) ) == settings_version ) )
				return false;

			// a fresh Config without them: the defaults.
			Config empty;
			if( !( crosshair_options( empty ).m_size == 6 &&
			       quickhud_options( empty ).m_style == quickhud_style_t::brackets ) )
				return false;

			return true;
		}

		// the options are settings in the Crosshair section; bad text gives
		// the default colour.
		bool test_crosshair_options( ) {
			// the installed rig's settings, in the Crosshair section.
			auto                  rig    = std::make_unique< crosshair_rig_t >( );
			bool                  passed = rig->install_own_styles( );
			Config&               config = rig->m_config;
			const setting_info_t* colour = config.info( config.find( colour_setting ) );
			passed                       = passed && colour && std::strcmp( colour->m_section, section ) == 0 &&
			         config.find( orange_setting ) != invalid_setting;

			// a fresh install gives these defaults.
			crosshair_options_t options = crosshair_options( config );

			passed = passed && options.m_style == crosshair_style_t::classic && options.m_size == 6 && options.m_gap == 3 &&
			         options.m_thickness == 2 && options.m_outline == 1 && options.m_colour == 0xFFFFFFFFu &&
			         !options.m_centre_dot;

			passed = passed && options_follow_settings( *rig ) && rows_and_defaults( config );
			rig->m_crosshair.remove( );

			return passed;
		}

		// Scale with resolution's math: off, exact pixels; on, times
		// the window's height over 1080; an unknown height keeps them exact.
		// The thickness snaps to its 0.5 steps, one step at least.
		bool test_resolution_scale( ) {
			// only the switch and a known height change the scale.
			if( !( resolution_scale( false, 1440.0f ) == 1.0f && resolution_scale( true, 1080.0f ) == 1.0f &&
			       std::fabs( resolution_scale( true, 1440.0f ) - 4.0f / 3.0f ) < 1e-6f &&
			       std::fabs( resolution_scale( true, 720.0f ) - 2.0f / 3.0f ) < 1e-6f &&
			       resolution_scale( true, 0.0f ) == 1.0f ) )
				return false;

			// the thickness lands on its steps.
			if( !( snapped_thickness( 0.25 ) == 0.5f && snapped_thickness( 0.0 ) == 0.5f &&
			       snapped_thickness( 0.75 ) == 1.0f && snapped_thickness( 1.2 ) == 1.0f &&
			       snapped_thickness( 1.3 ) == 1.5f && snapped_thickness( 2.0 ) == 2.0f &&
			       snapped_thickness( 16.0 ) == 16.0f ) )
				return false;

			return true;
		}

		constexpr setting_choice_t old_styles[]{ { stock_choice, "" }, { "classic", "" }, { "classic_dot", "" }, { "t", "" }, { "t_dot", "" }, { "dot", "" }, { "picture:ring", "" } };
		constexpr setting_choice_t old_indicators[]{
		    { stock_choice, "" }, { "brackets", "" }, { "bars", "" }, { "squares", "" }, { "hidden", "" }, { "pictures:pads", "" } };

		// "ring" is 64 pixels wide; any other picture can't be read.
		int old_picture_width( void*, const char* name ) {
			return std::strcmp( name, "ring" ) == 0 ? 64 : 0;
		}

		// every setting the folds name.
		struct old_settings_t {
			setting_id_t m_style, m_colour, m_hud, m_size, m_thickness, m_resolution, m_pixels, m_old_thickness, m_mode, m_scale, m_alpha,
			    m_dot, m_hidden, m_picture, m_pictures, m_version, m_indicator, m_old_crosshair, m_old_indicator;
		};

		setting_id_t add_number( Config& config, const char* name, setting_type_t type, double value, double minimum,
		                         double maximum ) {
			return config.add( { name, "client", section, name, "", type, value, minimum, maximum, nullptr } );
		}

		setting_id_t add_text( Config& config, const char* name, setting_type_t type, const char* text,
		                       const setting_choice_t* choices = nullptr, std::size_t count = 0 ) {
			return config.add( { name, "client", section, name, "", type, 0.0, 0.0, 0.0, text, choices, count } );
		}

		old_settings_t add_old_settings( Config& config ) {
			return old_settings_t{
			    add_text( config, style_setting, setting_type_t::choice, stock_choice, old_styles,
			              std::size( old_styles ) ),
			    add_text( config, colour_setting, setting_type_t::text, "#FFFFFF" ),
			    add_text( config, quickhud_style_setting, setting_type_t::choice, stock_choice, old_indicators,
			              std::size( old_indicators ) ),
			    add_number( config, size_setting, setting_type_t::decimal, 6.0, 0.0, 64.0 ),
			    add_number( config, thickness_setting, setting_type_t::decimal, 2.0, 0.5, 16.0 ),
			    add_number( config, resolution_setting, setting_type_t::toggle, 0.0, 0.0, 0.0 ),
			    add_number( config, pixels_row, setting_type_t::integer, 21.0, 0.0, 256.0 ),
			    add_number( config, old_thickness_setting, setting_type_t::decimal, 2.0, 0.25, 16.0 ),
			    add_text( config, size_mode_setting, setting_type_t::text, nullptr ),
			    add_number( config, scale_row, setting_type_t::integer, 0.0, 0.0, 4320.0 ),
			    add_number( config, alpha_setting, setting_type_t::integer, 255.0, 0.0, 255.0 ),
			    add_number( config, centre_dot_setting, setting_type_t::toggle, 0.0, 0.0, 0.0 ),
			    add_number( config, hidden_setting, setting_type_t::toggle, 0.0, 0.0, 0.0 ),
			    add_text( config, picture_setting, setting_type_t::text, shapes_choice ),
			    add_text( config, quickhud_picture_setting, setting_type_t::text, shapes_choice ),
			    add_number( config, settings_version_setting, setting_type_t::integer, 0.0, 0.0, 1000.0 ),
			    add_number( config, indicator_row, setting_type_t::toggle, 1.0, 0.0, 0.0 ),
			    add_number( config, old_crosshair_row, setting_type_t::toggle, 0.0, 0.0, 0.0 ),
			    add_number( config, old_indicator_row, setting_type_t::toggle, 0.0, 0.0, 0.0 ) };
		}

		// a setting's value at one place, as text; "(none)" without one.
		std::string value_at( const Config& config, setting_id_t setting, const char* place ) {
			const setting_type_t type    = config.info( setting )->m_type;
			const bool           numbers = type != setting_type_t::text && type != setting_type_t::choice;

			for( std::size_t index = 0; index < config.variant_count( setting ); ++index ) {
				setting_variant_t variant{ };
				if( !config.variant( setting, index, variant ) || std::strcmp( variant.m_place, place ) != 0 )
					continue;

				if( numbers )
					return std::to_string( variant.m_value );

				return variant.m_text ? variant.m_text : "";
			}

			return std::string( "(none)" );
		}

		// a fresh setup: the stock size and exact pixels stay; a picture gone
		// from the list leaves the style as it was. A setup written by hand
		// without the version keeps its values, a thickness off the steps snapped.
		bool migrates_fresh_setup( ) {
			Config               fresh;
			const old_settings_t now = add_old_settings( fresh );
			return fresh.set_toggle( now.m_old_crosshair, true ) && fresh.set_text( now.m_picture, "missing" ) && fresh.set_decimal( now.m_thickness, 1.3f ) &&
			       migrate_settings( fresh ) && std::strcmp( fresh.text( now.m_style ), "classic" ) == 0 &&
			       !fresh.toggle( now.m_resolution ) && fresh.integer( now.m_pixels ) == 21 &&
			       fresh.decimal( now.m_thickness ) == 1.5f;
		}

		// Scale with resolution without a window height: on, the stock size
		// kept; a 64 pixel picture drawn as it was, 64 pixels of 1080.
		bool migrates_resolution_mode( ) {
			Config               scaled;
			const old_settings_t mode = add_old_settings( scaled );

			if( !( scaled.set_toggle( mode.m_old_crosshair, true ) && scaled.set_text( mode.m_mode, "resolution" ) && scaled.set_text( mode.m_picture, "ring" ) &&
			       migrate_settings( scaled, old_picture_width, nullptr ) && scaled.toggle( mode.m_resolution ) &&
			       std::strcmp( scaled.text( mode.m_style ), "picture:ring" ) == 0 &&
			       scaled.integer( mode.m_pixels ) == 64 ) )
				return false;

			Config               stock;
			const old_settings_t kept = add_old_settings( stock );
			if( !( stock.set_text( kept.m_mode, "resolution" ) && migrate_settings( stock ) &&
			       stock.toggle( kept.m_resolution ) && stock.integer( kept.m_pixels ) == 21 ) )
				return false;

			return true;
		}

		// a setup from before: t with a red half opaque dot, and places for coop, fullgame and Wakeup.
		bool set_old_setup( Config& config, const old_settings_t& old ) {
			const setting_variant_t dot_places[]{ { "coop", 0.0, nullptr } };
			const setting_variant_t picture_places[]{ { "fullgame", 0.0, "ring" } };
			const setting_variant_t hidden_places[]{ { "coop", 1.0, nullptr } };
			const setting_variant_t thickness_places[]{ { "coop", 0.75, nullptr } };
			const setting_variant_t scale_places[]{ { "sp_a1_wakeup", 1080.0, nullptr } };
			if( !( config.set_toggle( old.m_old_crosshair, true ) && config.set_toggle( old.m_old_indicator, true ) &&
			       config.set_text( old.m_style, "t" ) && config.set_toggle( old.m_dot, true ) &&
			       config.set_variants( old.m_dot, dot_places, 1 ) &&
			       config.set_variants( old.m_picture, picture_places, 1 ) &&
			       config.set_text( old.m_colour, "#FF0000" ) && config.set_integer( old.m_alpha, 128 ) &&
			       config.set_text( old.m_pictures, "pads" ) && config.set_variants( old.m_hidden, hidden_places, 1 ) &&
			       config.set_decimal( old.m_size, 9.0f ) && config.set_decimal( old.m_old_thickness, 0.25f ) &&
			       config.set_variants( old.m_old_thickness, thickness_places, 1 ) &&
			       config.set_text( old.m_mode, "pixels" ) && config.set_integer( old.m_scale, 720 ) &&
			       config.set_variants( old.m_scale, scale_places, 1 ) ) )
				return false;

			return true;
		}

		// the old choices are folded into the new settings, places included.
		bool folds_old_setup( Config& config, const old_settings_t& old ) {
			// migrate once: the style and colour take the old choices.
			if( !( migrate_settings( config, old_picture_width, nullptr ) &&
			       config.integer( old.m_version ) == settings_version ) )
				return false;

			if( !( std::strcmp( config.text( old.m_style ), "t_dot" ) == 0 &&
			       value_at( config, old.m_style, "coop" ) == "t" &&
			       value_at( config, old.m_style, "fullgame" ) == "picture:ring" &&
			       std::strcmp( config.text( old.m_colour ), "#FF000080" ) == 0 &&
			       config.variant_count( old.m_colour ) == 0 &&
			       std::strcmp( config.text( old.m_hud ), "pictures:pads" ) == 0 &&
			       value_at( config, old.m_hud, "coop" ) == stock_choice && config.toggle( old.m_indicator ) &&
			       value_at( config, old.m_indicator, "coop" ) == std::to_string( 0.0 ) && config.decimal( old.m_size ) == 9.0f ) )
				return false;

			// the thickness on its steps.
			if( !( config.decimal( old.m_thickness ) == 0.5f &&
			       value_at( config, old.m_thickness, "coop" ) == std::to_string( 1.0 ) ) )
				return false;

			// a window height scaled with the window: Scale with resolution, the
			// stock 21 pixels times 1080 over 720, round(31.5); 21 in Wakeup; the
			// 64 pixel picture times 1080 over 720 in fullgame.
			if( !( config.toggle( old.m_resolution ) &&
			       value_at( config, old.m_resolution, "sp_a1_wakeup" ) == std::to_string( 1.0 ) &&
			       config.integer( old.m_pixels ) == 32 &&
			       value_at( config, old.m_pixels, "sp_a1_wakeup" ) == std::to_string( 21.0 ) &&
			       value_at( config, old.m_pixels, "coop" ) == std::to_string( 32.0 ) &&
			       value_at( config, old.m_pixels, "fullgame" ) == std::to_string( 96.0 ) ) )
				return false;

			return true;
		}

		// the old ones are back at their defaults, and a second run changes nothing.
		bool resets_old_settings( Config& config, const old_settings_t& old ) {
			// the old ones are back at their defaults, without places.
			if( !( config.integer( old.m_alpha ) == 255 && !config.toggle( old.m_dot ) &&
			       config.variant_count( old.m_dot ) == 0 && config.variant_count( old.m_picture ) == 0 &&
			       std::strcmp( config.text( old.m_pictures ), shapes_choice ) == 0 &&
			       config.variant_count( old.m_hidden ) == 0 && config.decimal( old.m_old_thickness ) == 2.0f &&
			       config.variant_count( old.m_old_thickness ) == 0 && config.integer( old.m_scale ) == 0 &&
			       config.variant_count( old.m_scale ) == 0 && config.text( old.m_mode )[ 0 ] == '\0' ) )
				return false;

			// once only: a second run changes nothing.
			if( !( config.set_text( old.m_style, "dot" ) && !migrate_settings( config, old_picture_width, nullptr ) &&
			       std::strcmp( config.text( old.m_style ), "dot" ) == 0 ) )
				return false;

			return true;
		}

		// what a setup from just before off hid everything becomes: off was the game's own, the Hidden style none at all.
		struct switch_case_t {
			bool        m_old;    // the custom crosshair's switch, and the indicator's
			const char* m_style;  // null for none set, which was classic and brackets
			const char* m_hud;
			const char* m_style_now;
			const char* m_hud_now;
			bool        m_indicator_now;
		};

		constexpr switch_case_t switch_cases[]{
		    { false, nullptr, nullptr, stock_choice, stock_choice, true },
		    { false, "t", hidden_choice, stock_choice, stock_choice, true },
		    { true, nullptr, nullptr, "classic", "brackets", true },
		    { true, "picture:ring", "squares", "picture:ring", "squares", true },
		    { true, "dot", hidden_choice, "dot", stock_choice, false },
		};

		bool migrates_switches( ) {
			for( const switch_case_t& row : switch_cases ) {
				Config               config;
				const old_settings_t old = add_old_settings( config );
				config.set_integer( old.m_version, 2 );
				config.set_integer( old.m_pixels, 84 );
				config.set_toggle( old.m_old_crosshair, row.m_old );
				config.set_toggle( old.m_old_indicator, row.m_old );

				if( row.m_style )
					config.set_text( old.m_style, row.m_style );

				if( row.m_hud )
					config.set_text( old.m_hud, row.m_hud );

				// version 2's folds don't run again: a picture would set the size.
				if( !( migrate_settings( config, old_picture_width, nullptr ) && config.integer( old.m_pixels ) == 84 &&
				       std::strcmp( config.text( old.m_style ), row.m_style_now ) == 0 &&
				       std::strcmp( config.text( old.m_hud ), row.m_hud_now ) == 0 &&
				       config.toggle( old.m_indicator ) == row.m_indicator_now && !config.toggle( old.m_old_crosshair ) &&
				       !config.toggle( old.m_old_indicator ) ) )
					return false;
			}

			return true;
		}

		// a place where the custom crosshair was on keeps it there, the game's own everywhere else.
		bool migrates_switch_places( ) {
			Config                  config;
			const old_settings_t    old = add_old_settings( config );
			const setting_variant_t on_in_coop[]{ { "coop", 1.0, nullptr } };

			return config.set_integer( old.m_version, 2 ) && config.set_variants( old.m_old_crosshair, on_in_coop, 1 ) &&
			       migrate_settings( config ) && std::strcmp( config.text( old.m_style ), stock_choice ) == 0 &&
			       value_at( config, old.m_style, "coop" ) == "classic";
		}

		// the settings from before the new set fold into it once, values by
		// place included, and keep the same look; the old ones are reset.
		bool test_settings_migration( ) {
			Config               config;
			const old_settings_t old = add_old_settings( config );
			return set_old_setup( config, old ) && folds_old_setup( config, old ) &&
			       resets_old_settings( config, old ) && migrates_fresh_setup( ) && migrates_resolution_mode( ) &&
			       migrates_switches( ) && migrates_switch_places( );
		}

		// how far the preview's pixels go along its middle row.
		std::int32_t preview_width( const crosshair_rig_t& rig ) {
			image_t image{ };
			if( !find_ui_image( rig.m_preview.c_str( ), image ) )
				return 0;

			std::int32_t first = image.m_width;
			std::int32_t last  = -1;
			for( std::int32_t x = 0; x < image.m_width; ++x ) {
				const std::int32_t pixel = image.m_height / 2 * image.m_width + x;
				if( !image.m_pixels[ static_cast< std::size_t >( pixel ) * 4 + 3 ] )
					continue;

				first = std::min( first, x );
				last  = x;
			}

			return last - first + 1;
		}

		// the feature: nothing drawn while off or out of a level; the shapes
		// built when switched on in a level, again when an option, the scale
		// or the portals change, and taken away at the menu.
		bool test_crosshair_feature( ) {
			// an installed rig on a map.
			auto rig    = std::make_unique< crosshair_rig_t >( );
			bool passed = rig->install_own_styles( ) && !rig->m_crosshair.drawing_crosshair( );

			// the preview is there from the start, and a change makes a new one.
			const int previews = rig->m_previews;
			passed             = passed && previews > 0 && rig->m_preview.rfind( "?p2sr/image/", 0 ) == 0;

			// nothing is drawn while both are off.
			rig->frame( );
			passed = passed && rig->m_draw->count( ) == 0;

			// on at the menu: still nothing.
			rig->m_crosshair.set_enabled( true, false );
			rig->frame( );
			passed = passed && rig->m_crosshair.drawing_crosshair( ) && rig->m_draw->count( ) == 0;  // at the menu

			// on a map it draws.
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );

			// classic with the outline: four arms and their outlines.
			passed = passed && rig->m_draw->count( ) == 8;

			// another style makes a new preview and more shapes.
			const std::string before = rig->m_preview;

			passed = passed && rig->m_config.set_text( rig->m_config.find( style_setting ), "classic_dot" ) &&
			         rig->m_previews == previews + 1 && rig->m_preview != before;
			rig->frame( );
			passed = passed && rig->m_draw->count( ) >= 10;

			// the quickhud too: the gun's portals.
			rig->m_crosshair.set_enabled( true, true );
			rig->m_gun.m_held          = true;
			rig->m_gun.m_can_fire[ 0 ] = rig->m_gun.m_can_fire[ 1 ] = true;
			rig->frame( );
			passed = passed && rig->m_crosshair.drawing_quickhud( ) && rig->m_draw->count( ) >= 16;

			// back at the menu: the layer is cleared (its shapes fade out).
			rig->m_state.m_map[ 0 ] = '\0';
			rig->frame( );
			rig->m_crosshair.set_enabled( false, false );
			rig->frame( );
			passed = passed && !rig->m_crosshair.drawing_crosshair( );

			// removing drops the preview and its pictures.
			const std::size_t images = ui_image_count( );
			rig->m_crosshair.remove( );

			return passed && rig->m_preview.empty( ) && ui_image_count( ) < images && !rig->m_crosshair.installed( );
		}

		// where the game wouldn't draw its own crosshair (an object held, the game paused), neither draws and the
		// portal gun isn't read; they come back when it would. Without hud_quickinfo only the indicator goes.
		bool test_game_draws( ) {
			// crosshair and quickhud drawing with a held gun.
			auto rig    = std::make_unique< crosshair_rig_t >( );
			bool passed = rig->install_own_styles( );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun.m_held          = true;
			rig->m_gun.m_can_fire[ 0 ] = rig->m_gun.m_can_fire[ 1 ] = true;
			rig->m_crosshair.set_enabled( true, true );
			rig->frame( );
			const std::size_t drawn = rig->m_draw->count( );
			passed                  = passed && drawn >= 8;

			// the game wouldn't draw: nothing does.
			rig->m_game_draws = false;
			rig->frame( );
			passed = passed && rig->m_draw->count( ) == 0;

			// paused (the pause menu): hidden too, whatever the game's check says.
			rig->m_game_draws     = true;
			rig->m_state.m_paused = true;
			rig->frame( );
			passed                = passed && rig->m_draw->count( ) == 0;
			rig->m_state.m_paused = false;
			rig->m_game_draws     = false;

			// a change the game would show waits too.
			rig->m_gun.m_placed[ 0 ] = true;

			passed = passed && rig->m_config.set_text( rig->m_config.find( style_setting ), "classic_dot" );
			rig->frame( );
			passed = passed && rig->m_draw->count( ) == 0;

			// back with the centre dot: its rect and outline more.
			rig->m_game_draws = true;
			rig->frame( );
			const std::size_t dotted = rig->m_draw->count( );
			passed                   = passed && dotted == drawn + 2;

			// hud_quickinfo 0: the game draws no brackets, so the
			// portal indicator goes and the crosshair stays; back with it on.
			rig->m_quickinfo = false;
			rig->frame( );
			passed           = passed && rig->m_draw->count( ) == 10;
			rig->m_quickinfo = true;
			rig->frame( );
			passed = passed && rig->m_draw->count( ) == dotted;
			rig->m_crosshair.remove( );

			return passed;
		}

		// draws one slot's view a fifth of a second on; returns its triangles.
		std::size_t draw_view( crosshair_rig_t& rig, screen_frame_t& frame, const screen_view_t& area,
		                       std::uint8_t slot, double& now ) {
			rig.m_draw->set_slot( slot );
			rig.m_draw->frame_view( frame, view_matrix_t{ }, area, slot, 1280, 720, now );
			now += 0.2;

			return frame.m_triangles;
		}

		bool draws_colour( const screen_frame_t& frame, std::uint32_t colour ) {
			for( std::size_t vertex = 0; vertex < frame.m_triangles * 3; ++vertex ) {
				if( ( frame.m_vertices[ vertex ].m_colour & 0xFFFFFFu ) == colour )
					return true;
			}

			return false;
		}

		// draws one slot's view; whether it shows the blue side, the orange side.
		std::size_t draw_sides( crosshair_rig_t& rig, screen_frame_t& frame, std::uint8_t slot, double& now, bool& blue,
		                        bool& orange ) {
			const std::size_t drawn = draw_view( rig, frame, { 0, 0, 640, 720 }, slot, now );
			blue                    = draws_colour( frame, 0x40A0FFu );
			orange                  = draws_colour( frame, 0xFFA020u );

			return drawn;
		}

		// split screen: each robot's portal indicator comes from its
		// own portal gun and shows in its own view only; the crosshair in
		// both. Outside split screen one, from the local player, in any view.
		bool test_split_quickhud( ) {
			// split screen, both on.
			auto rig    = std::make_unique< crosshair_rig_t >( );
			bool passed = rig->install_own_styles( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );

			// blue's robot fires its first portal, orange's its second, both placed.
			rig->m_gun                 = { true, { true, false }, { true, false } };
			rig->m_second_gun          = { true, { false, true }, { false, true } };
			rig->m_state.m_splitscreen = true;
			rig->frame( );

			// both robots' guns are read.
			passed = passed && rig->m_slots_read == 3u;

			auto   frame = std::make_unique< screen_frame_t >( );
			double now   = 0.0;

			// after the fades, each view has its own side.
			bool blue{ }, orange{ };

			for( int fade = 0; fade < 3; ++fade )
				draw_sides( *rig, *frame, 0, now, blue, orange );

			const std::size_t first = draw_sides( *rig, *frame, 0, now, blue, orange );
			passed                  = passed && first > 8 && blue && !orange;
			passed                  = passed && draw_sides( *rig, *frame, 1, now, blue, orange ) == first && !blue && orange;

			// one player: only the local player's gun, its side in any view.
			rig->m_state.m_splitscreen = false;
			rig->m_slots_read          = 0;
			rig->m_gun.m_placed[ 0 ]   = false;  // a change, so it is read and built again
			rig->frame( );
			draw_sides( *rig, *frame, 1, now, blue, orange );  // the slots' own fade out
			passed = passed && rig->m_slots_read == 1u && draw_sides( *rig, *frame, 1, now, blue, orange ) == first && blue &&
			         !orange;
			rig->m_crosshair.remove( );

			return passed;
		}

		// draws one slot's view until its fades end; returns its triangles.
		std::size_t settled_triangles( crosshair_rig_t& rig, screen_frame_t& frame, std::uint8_t slot, double& now ) {
			for( int fade = 0; fade < 3; ++fade )
				draw_view( rig, frame, { 0, 0, 1280, 360 }, slot, now );

			return draw_view( rig, frame, { 0, 0, 1280, 360 }, slot, now );
		}

		// split screen: the crosshair too is kept to each robot's
		// view, and drawn there only while that robot's own HUD would draw
		// it; the other view keeps its own.
		bool test_split_views( ) {
			// split screen with both robots holding a gun.
			auto rig    = std::make_unique< crosshair_rig_t >( );
			bool passed = rig->install_own_styles( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );
			rig->m_gun = rig->m_second_gun = { true, { true, true }, { false, false } };
			rig->m_state.m_splitscreen     = true;
			rig->frame( );

			auto   frame = std::make_unique< screen_frame_t >( );
			double now   = 0.0;

			// both views draw the same crosshair.
			const std::size_t both = settled_triangles( *rig, *frame, 0, now );
			passed                 = passed && both > 16 && settled_triangles( *rig, *frame, 1, now ) == both;

			// orange's HUD hides its crosshair: orange's view goes blank, blue's stays.
			rig->m_second_draws = false;
			rig->frame( );
			passed = passed && settled_triangles( *rig, *frame, 1, now ) == 0 &&
			         settled_triangles( *rig, *frame, 0, now ) == both;

			// and back.
			rig->m_second_draws = true;
			rig->frame( );
			passed = passed && settled_triangles( *rig, *frame, 1, now ) == both &&
			         settled_triangles( *rig, *frame, 0, now ) == both;
			rig->m_crosshair.remove( );

			return passed;
		}

		// what shows, and who draws it: the game's own by default, with nothing read or drawn per frame; off, nothing of
		// the game's either; in a style of the client's, that in its place.
		bool test_stock_and_off( ) {
			auto rig    = std::make_unique< crosshair_rig_t >( );
			bool passed = rig->install( );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun                  = { true, { true, true }, { true, false } };
			Crosshair&         drawn    = rig->m_crosshair;
			Config&            config   = rig->m_config;
			const setting_id_t shape    = config.find( style_setting );
			const setting_id_t quickhud = config.find( quickhud_style_setting );

			// the game's own, as it comes.
			drawn.set_enabled( true, true );
			for( int frame = 0; frame < 5; ++frame )
				rig->frame( );

			passed = passed && !drawn.hiding_dots( ) && !drawn.hiding_brackets( ) && rig->m_draw->count( ) == 0 &&
			         rig->m_gun_reads == 0;

			// a style of the client's hides the game's, each its own.
			passed = passed && config.set_text( shape, "classic" ) && drawn.hiding_dots( ) && !drawn.hiding_brackets( );
			rig->frame( );
			passed = passed && rig->m_draw->count( ) == 8 && rig->m_gun_reads == 0;

			passed = passed && config.set_text( quickhud, "bars" ) && drawn.hiding_brackets( );
			rig->frame( );
			passed = passed && rig->m_draw->count( ) > 8 && rig->m_gun_reads == 1;

			// off: nothing at all, whatever the style.
			drawn.set_enabled( false, false );
			rig->frame( );
			passed = passed && drawn.hiding_dots( ) && drawn.hiding_brackets( ) && rig->m_draw->count( ) == 0;

			passed = passed && config.set_text( shape, stock_choice ) && config.set_text( quickhud, stock_choice ) &&
			         drawn.hiding_dots( ) && drawn.hiding_brackets( );
			drawn.remove( );

			return passed && !drawn.hiding_dots( ) && !drawn.hiding_brackets( );
		}

		// the preview is as large as the crosshair in the game: in the window's pixels, and with Scale with resolution
		// drawn again when its height changes, at the menu too.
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

			// its picture is no larger than it has to be, so that a dragged slider draws little.
			image_t    picture{ };
			const bool stock = preview_width( *rig ) == 21 && find_ui_image( rig->m_preview.c_str( ), picture ) &&
			                   picture.m_width == 22 && picture.m_height == 22;

			config.set_integer( pixels, 42 );
			const bool sized = preview_width( *rig ) == 41;

			// the game's crosshair stays as it is at 0, whatever the window.
			rig->m_height = 2160.0f;
			config.set_integer( pixels, 0 );
			config.set_toggle( config.find( resolution_setting ), true );
			const bool left_alone = preview_width( *rig ) == 21;

			// 2 in the middle and each way a gap of 3, an arm of 6 and an outline of 1: twice as large, then not.
			config.set_text( config.find( style_setting ), "classic" );
			const bool scaled = preview_width( *rig ) == 44;
			const int  before = rig->m_previews;
			rig->frame( );
			const bool still = rig->m_previews == before;
			rig->m_height    = 1080.0f;
			rig->frame( );
			const bool follows = rig->m_previews == before + 1 && preview_width( *rig ) == 22;
			rig->m_crosshair.remove( );

			if( !( stock && sized && left_alone && scaled && still && follows ) )
				std::printf( "\n  stock=%d sized=%d left alone=%d scaled=%d still=%d follows=%d\n", stock, sized,
				             left_alone, scaled, still, follows );

			return stock && sized && left_alone && scaled && still && follows;
		}

		constexpr test_t tests[]{
		    { "crosshair_shapes", test_crosshair_shapes },
		    { "crosshair_quickhud_shapes", test_quickhud_shapes },
		    { "crosshair_colours", test_colours },
		    { "crosshair_rasterize", test_rasterize },
		    { "crosshair_stock_likeness", test_stock_likeness },
		    { "crosshair_options", test_crosshair_options },
		    { "crosshair_feature", test_crosshair_feature },
		    { "crosshair_game_draws", test_game_draws },
		    { "crosshair_split_quickhud", test_split_quickhud },
		    { "crosshair_split_views", test_split_views },
		    { "crosshair_stock_and_off", test_stock_and_off },
		    { "crosshair_preview_size", test_preview_size },
		    { "crosshair_settings_migration", test_settings_migration },
		    { "crosshair_resolution_scale", test_resolution_scale },
		};
	}

	const add_tests_t add{ tests };
}
