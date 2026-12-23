#include "test_support.h"
#include "tests.h"

#include "config.h"
#include "hud/crosshair.h"
#include "hud/crosshair_migration.h"
#include "hud/crosshair_pictures.h"
#include "hud/crosshair_shapes.h"
#include "events.h"
#include "files.h"
#include "settings/settings_model.h"
#include "text.h"
#include "ui.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "world/world_draw.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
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
		using crosshair::centred_place;
		using crosshair::chosen_picture;
		using crosshair::colour_setting;
		using crosshair::Crosshair;
		using crosshair::crosshair_options;
		using crosshair::crosshair_options_t;
		using crosshair::crosshair_picture_layers;
		using crosshair::crosshair_rects;
		using crosshair::crosshair_sources_t;
		using crosshair::crosshair_style_t;
		using crosshair::draw_picture;
		using crosshair::hidden_choice;
		using crosshair::hidden_setting;
		using crosshair::load_picture;
		using crosshair::max_picture_layers;
		using crosshair::max_picture_name;
		using crosshair::migrate_settings;
		using crosshair::old_thickness_setting;
		using crosshair::orange_setting;
		using crosshair::outline_setting;
		using crosshair::parse_colour;
		using crosshair::picture_error_t;
		using crosshair::picture_error_text;
		using crosshair::picture_layer_t;
		using crosshair::picture_name;
		using crosshair::picture_names_t;
		using crosshair::picture_place_t;
		using crosshair::picture_setting;
		using crosshair::pixels_row;
		using crosshair::point_choice;
		using crosshair::quickhud_options;
		using crosshair::quickhud_options_t;
		using crosshair::quickhud_picture_setting;
		using crosshair::quickhud_rects;
		using crosshair::quickhud_state_t;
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
		using crosshair::scan_pictures;
		using crosshair::section;
		using crosshair::set_files;
		using crosshair::settings_version;
		using crosshair::settings_version_setting;
		using crosshair::shapes_choice;
		using crosshair::side_place;
		using crosshair::size_mode_setting;
		using crosshair::size_setting;
		using crosshair::smooth_choice;
		using crosshair::snapped_thickness;
		using crosshair::style_setting;
		using crosshair::thickness_setting;
		using crosshair::with_alpha;

		bool is( const rect_t& rect, float x, float y, float width, float height ) {
			return rect.m_x == x && rect.m_y == y && rect.m_width == width && rect.m_height == height;
		}

		// the outline first, keys that stay, and scaling, smooth or by whole pixels.
		bool outlines_and_scales( crosshair_options_t options ) {
			rect_list_t rects{ };
			bool        ok = true;

			// classic with the centre dot and an outline: five outlines first.
			options.m_style      = crosshair_style_t::classic;
			options.m_centre_dot = true;
			options.m_outline    = 1;
			options.m_colour     = 0x8000FF00u;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 10 && is( rects.m_rects[ 0 ], -8, -2, 6, 4 ) &&
			     rects.m_rects[ 0 ].m_colour == 0x80000000u && rects.m_rects[ 9 ].m_colour == 0x8000FF00u &&
			     is( rects.m_rects[ 9 ], -1, -1, 2, 2 );

			// each part keeps its key from one build to the next.
			const std::uint32_t key = rects.m_rects[ 5 ].m_key;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_rects[ 5 ].m_key == key && rects.m_rects[ 0 ].m_key != key;

			// twice as big: every length doubles.
			options.m_outline    = 0;
			options.m_centre_dot = false;
			crosshair_rects( options, 2.0f, rects );
			ok = ok && rects.m_count == 4 && is( rects.m_rects[ 0 ], -14, -2, 8, 4 );

			// smaller: smooth keeps the fraction; Point keeps whole pixels,
			// the thickness a pixel at least.
			options.m_thickness = 1;
			crosshair_rects( options, 0.4f, rects );
			ok                = ok && rects.m_count == 4 && rects.m_rects[ 0 ].m_height == 0.4f;
			options.m_scaling = scaling_t::point;
			crosshair_rects( options, 0.4f, rects );
			ok = ok && rects.m_count == 4 && rects.m_rects[ 0 ].m_height == 1.0f && rects.m_rects[ 0 ].m_width == 2.0f;
			options.m_scaling = scaling_t::smooth;

			return ok;
		}

		// fractions of a pixel, rounded by Point; no arms draw nothing.
		bool draws_fractions( crosshair_options_t options ) {
			rect_list_t rects{ };
			bool        ok = true;

			// fractions: a thickness of 0.5 round the centre pixel's
			// middle, arms 2.5 long; Point rounds them to whole pixels.
			options.m_thickness = 0.5f;
			options.m_size      = 2.5f;
			options.m_gap       = 1.5f;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 4 && is( rects.m_rects[ 0 ], -3.75f, 0.25f, 2.5f, 0.5f ) &&
			     is( rects.m_rects[ 1 ], 2.25f, 0.25f, 2.5f, 0.5f );
			options.m_scaling = scaling_t::point;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 4 && is( rects.m_rects[ 0 ], -5, 0, 3, 1 ) &&
			     is( rects.m_rects[ 1 ], 3, 0, 3, 1 );
			options.m_scaling = scaling_t::smooth;

			// no arms: nothing.
			options.m_size = 0;
			crosshair_rects( options, 1.0f, rects );

			return ok && rects.m_count == 0;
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
			bool ok = rects.m_count == 4 && is( rects.m_rects[ 0 ], -6, 0, 4, 1 ) &&
			          is( rects.m_rects[ 1 ], 3, 0, 4, 1 ) && is( rects.m_rects[ 2 ], 0, -6, 1, 4 ) &&
			          is( rects.m_rects[ 3 ], 0, 3, 1, 4 );

			// thickness 2: the block covers -1 to 1, the arms keep 2 from it.
			options.m_thickness = 2;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 4 && is( rects.m_rects[ 0 ], -7, -1, 4, 2 ) &&
			     is( rects.m_rects[ 1 ], 3, -1, 4, 2 );

			// the T has three arms, the dot only the block.
			options.m_style = crosshair_style_t::t_shape;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 3;

			options.m_style = crosshair_style_t::dot;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 1 && is( rects.m_rects[ 0 ], -1, -1, 2, 2 );

			// the outline and the fractions go on from these options, classic again.
			options.m_style = crosshair_style_t::classic;

			return ok && outlines_and_scales( options ) && draws_fractions( options );
		}

		// the quickhud: nothing without the gun; a side per portal the gun
		// fires, blue left and orange right, filled while placed.
		bool test_quickhud_shapes( ) {
			rect_list_t        rects{ };
			quickhud_options_t options{ };
			quickhud_state_t   state{ };

			// nothing to show without the gun.
			quickhud_rects( options, state, 1.0f, rects );
			bool ok = rects.m_count == 0;

			// holding a gun that fires both portals, with blue's placed.
			state.m_held          = true;
			state.m_can_fire[ 0 ] = state.m_can_fire[ 1 ] = true;
			state.m_placed[ 0 ]                           = true;
			quickhud_rects( options, state, 1.0f, rects );

			// brackets: three rects a side; the placed one solid, the other a third as opaque.
			ok = ok && rects.m_count == 6 && rects.m_rects[ 0 ].m_colour == options.m_blue &&
			     rects.m_rects[ 0 ].m_x < 0.0f && rects.m_rects[ 3 ].m_colour == with_alpha( options.m_orange, 85 ) &&
			     rects.m_rects[ 3 ].m_x > 0.0f && rects.m_rects[ 0 ].m_x + rects.m_rects[ 0 ].m_width == -16.0f &&
			     rects.m_rects[ 3 ].m_x == 17.0f;

			// the bars, with only blue placed.
			options.m_style = quickhud_style_t::bars;
			quickhud_rects( options, state, 1.0f, rects );

			// a filled bar for blue, an outline of four for orange.
			ok = ok && rects.m_count == 5 && is( rects.m_rects[ 0 ], -20, -10, 4, 20 ) &&
			     rects.m_rects[ 1 ].m_colour == options.m_orange;

			// the squares, with both placed.
			options.m_style     = quickhud_style_t::squares;
			state.m_placed[ 1 ] = true;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 2 && is( rects.m_rects[ 0 ], -22, -3, 6, 6 ) &&
			     is( rects.m_rects[ 1 ], 17, -3, 6, 6 );

			// a gun that fires only blue: no orange side.
			state.m_can_fire[ 1 ] = false;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 1;

			// and the gun put away again.
			state.m_held = false;
			quickhud_rects( options, state, 1.0f, rects );

			return ok && rects.m_count == 0;
		}

		bool test_colours( ) {
			// six digits, with or without the hash.
			std::uint32_t colour = 7;
			bool ok = parse_colour( "#40a0FF", colour ) && colour == 0xFF40A0FFu && parse_colour( "00ff00", colour ) &&
			          colour == 0xFF00FF00u;

			// alpha digits, and the short forms the colour picker reads too.
			ok = ok && parse_colour( "#00FF0080", colour ) && colour == 0x8000FF00u && parse_colour( "#0f0", colour ) &&
			     colour == 0xFF00FF00u;

			// anything else is refused and leaves the colour alone.
			colour = 7;
			ok     = ok && !parse_colour( "#12345", colour ) && !parse_colour( "#1234567", colour ) &&
			     !parse_colour( "zz0000", colour ) && !parse_colour( nullptr, colour ) && !parse_colour( "", colour ) &&
			     colour == 7;

			// alpha is replaced and kept within range.
			return ok && with_alpha( 0xFF102030u, 128 ) == 0x80102030u &&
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
			bool       ok = at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] == 0 && at( 2, 2 )[ 3 ] == 255 &&
			          at( 0, 0 )[ 2 ] == 255 && at( 0, 0 )[ 3 ] == 255 && at( 1, 1 )[ 3 ] == 0 && at( 3, 3 )[ 3 ] == 0;

			// half-opaque white over the red: pink, solid.
			rects.m_count = 0;
			rects.add( { 0, 0, 1, 1, 0x80FFFFFFu, 3 } );
			rasterize( rects, side, pixels.data( ) );
			ok = ok && at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] >= 127 && at( 2, 2 )[ 1 ] <= 129 &&
			     at( 2, 2 )[ 3 ] == 255;

			// half-opaque over nothing: the colour, half opaque.
			rects.m_count = 0;
			rects.add( { 1, 1, 1, 1, 0x80FFFFFFu, 4 } );
			rasterize( rects, side, pixels.data( ) );
			ok = ok && at( 3, 3 )[ 0 ] == 255 && at( 3, 3 )[ 3 ] == 128;

			// a fraction of a pixel: as much of it as the rect covers.
			std::fill( pixels.begin( ), pixels.end( ), std::uint8_t{ 0 } );
			rects.m_count = 0;
			rects.add( { -1.5f, -2, 2, 0.5f, 0xFFFFFFFFu, 5 } );
			rasterize( rects, side, pixels.data( ) );

			return ok && at( 0, 0 )[ 3 ] >= 63 && at( 0, 0 )[ 3 ] <= 64 && at( 1, 0 )[ 3 ] >= 127 &&
			       at( 1, 0 )[ 3 ] <= 128 && at( 2, 0 )[ 3 ] >= 63 && at( 2, 0 )[ 3 ] <= 64 && at( 3, 0 )[ 3 ] == 0 &&
			       at( 0, 1 )[ 3 ] == 0;
		}

		struct rig_t {
			Events                       m_events;
			Config                       m_config;
			game_state_t                 m_state{ };
			std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
			quickhud_state_t             m_gun{ };         // slot 0's, or the local player's
			quickhud_state_t             m_second_gun{ };  // split screen's slot 1
			unsigned                     m_slots_read{ };  // a bit for each slot read
			bool                         m_game_draws{ true };
			bool                         m_second_draws{ true };  // split screen's slot 1's HUD
			bool                         m_views[ 2 ]{ };         // split screen: each slot's view on the screen
			std::int32_t                 m_centres[ 2 ][ 2 ]{ };  // and its centre
			std::int32_t                 m_controlled{ };
			bool                         m_quickinfo{ true };
			int                          m_gun_reads{ };
			int                          m_stock_changes{ };
			float                        m_height{ 1080.0f };
			std::string                  m_preview;
			int                          m_previews{ };
			Ui*                          m_ui{ };
			const char*                  m_user_data{ };
			Crosshair                    m_crosshair;

			bool install( ) {
				crosshair_sources_t sources{ };
				sources.m_events          = &m_events;
				sources.m_config          = &m_config;
				sources.m_draw            = m_draw.get( );
				sources.m_portal_gun      = read_portal_gun;
				sources.m_game_draws      = read_game_draws;
				sources.m_view_centre     = read_view_centre;
				sources.m_controlled_slot = read_controlled_slot;
				sources.m_quickinfo       = read_quickinfo;
				sources.m_stock_changed   = count_stock_change;
				sources.m_window_height   = read_window_height;
				sources.m_set_preview     = set_preview;

				sources.m_context   = this;
				sources.m_ui        = m_ui;
				sources.m_user_data = m_user_data;

				return m_crosshair.install( sources );
			}

			// -- the game, as the crosshair asks it --

			static bool read_portal_gun( void* context, std::int32_t slot, quickhud_state_t& out ) {
				auto* rig = static_cast< rig_t* >( context );
				out       = slot == 1 ? rig->m_second_gun : rig->m_gun;
				++rig->m_gun_reads;
				rig->m_slots_read |= 1u << slot;

				return true;
			}

			static bool read_game_draws( void* context, std::int32_t slot ) {
				auto* rig = static_cast< rig_t* >( context );
				return slot == 1 ? rig->m_second_draws : rig->m_game_draws;
			}

			static bool read_view_centre( void* context, std::int32_t slot, std::int32_t& x, std::int32_t& y ) {
				auto* rig = static_cast< rig_t* >( context );
				x         = rig->m_centres[ slot ][ 0 ];
				y         = rig->m_centres[ slot ][ 1 ];

				return rig->m_views[ slot ];
			}

			static std::int32_t read_controlled_slot( void* context ) {
				return static_cast< rig_t* >( context )->m_controlled;
			}

			static bool read_quickinfo( void* context ) {
				return static_cast< rig_t* >( context )->m_quickinfo;
			}

			static void count_stock_change( void* context ) {
				++static_cast< rig_t* >( context )->m_stock_changes;
			}

			static float read_window_height( void* context ) {
				return static_cast< rig_t* >( context )->m_height;
			}

			static void set_preview( void* context, const char* source ) {
				auto* rig      = static_cast< rig_t* >( context );
				rig->m_preview = source;
				++rig->m_previews;
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
			}
		};

		// the changed settings reach both sets of options.
		bool options_follow_settings( rig_t& rig ) {
			Config& config = rig.m_config;
			bool    ok     = true;

			// change the styles, colours, thickness and scaling.
			ok = ok && config.set_text( config.find( style_setting ), "t_dot" ) &&
			     config.set_text( config.find( colour_setting ), "#00ff0080" ) &&
			     config.set_text( config.find( quickhud_style_setting ), "squares" ) &&
			     config.set_text( config.find( blue_setting ), "nonsense" ) &&
			     config.set_decimal( config.find( thickness_setting ), 0.5 ) &&
			     config.set_text( config.find( scaling_setting ), point_choice );

			// both sets of options follow.
			const crosshair_options_t options = crosshair_options( config );
			const quickhud_options_t  hud     = quickhud_options( config );
			ok = ok && options.m_style == crosshair_style_t::t_shape && options.m_colour == 0x8000FF00u &&
			     options.m_centre_dot && hud.m_style == quickhud_style_t::squares && hud.m_blue == 0xFF40A0FFu &&
			     hud.m_orange == 0xFFFFA020u && options.m_thickness == 0.5f && options.m_scaling == scaling_t::point &&
			     hud.m_scaling == scaling_t::point;

			// the styles' other choices: a picture, a picture set, hidden; Scale
			// with resolution, which tells the stock crosshair.
			const int changes = rig.m_stock_changes;
			ok                = ok && !resolution_mode( config ) && !rig.m_crosshair.resolution( ) &&
			     config.set_toggle( config.find( resolution_setting ), true ) && resolution_mode( config ) &&
			     rig.m_crosshair.resolution( ) && rig.m_stock_changes == changes + 1 &&
			     config.set_text( config.find( quickhud_style_setting ), hidden_choice ) &&
			     quickhud_options( config ).m_hidden && std::strcmp( chosen_picture( config ), "" ) == 0;

			// the hidden choice reads just Hidden; the thickness starts at a step.
			const setting_info_t* indicator = config.info( config.find( quickhud_style_setting ) );
			const setting_info_t* thickness = config.info( config.find( thickness_setting ) );
			ok = ok && indicator && std::strcmp( indicator->m_choices[ 3 ].m_id, hidden_choice ) == 0 &&
			     std::strcmp( indicator->m_choices[ 3 ].m_label, "Hidden" ) == 0 && thickness &&
			     thickness->m_minimum == 0.5;

			// a picture's size is the crosshair size row's, 0 without it.
			ok = ok && crosshair_options( config ).m_pixels == 0.0f &&
			     config.add( { pixels_row, "client", section, "Crosshair size", "", setting_type_t::integer, 21.0, 0.0,
			                   256.0, nullptr } ) != invalid_setting &&
			     crosshair_options( config ).m_pixels == 21.0f;

			return ok;
		}

		// the rows fit, the old settings are hidden, and a Config without them gives the defaults.
		bool rows_and_defaults( const Config& config ) {
			bool ok = true;

			// every row's description fits its row whole.
			for( setting_id_t setting = 0; setting < config.count( ); ++setting )
				ok = ok &&
				     std::strlen( config.info( setting )->m_description ) < sizeof( settings::row_t::m_description );

			// the old settings are hidden.
			const setting_info_t* dot = config.info( config.find( centre_dot_setting ) );
			ok                        = ok && dot && dot->m_store == setting_store_t::state &&
			     config.integer( config.find( settings_version_setting ) ) == settings_version;

			// a fresh Config without them: the defaults.
			Config empty;
			ok = ok && crosshair_options( empty ).m_size == 6 &&
			     quickhud_options( empty ).m_style == quickhud_style_t::brackets;

			return ok;
		}

		// the options are settings in the Crosshair section; bad text gives
		// the default colour.
		bool test_crosshair_options( ) {
			// the installed rig's settings, in the Crosshair section.
			auto                  rig    = std::make_unique< rig_t >( );
			bool                  ok     = rig->install( );
			Config&               config = rig->m_config;
			const setting_info_t* colour = config.info( config.find( colour_setting ) );
			ok                           = ok && colour && std::strcmp( colour->m_section, section ) == 0 &&
			     config.find( orange_setting ) != invalid_setting;

			// a fresh install gives these defaults.
			crosshair_options_t options = crosshair_options( config );
			ok = ok && options.m_style == crosshair_style_t::classic && options.m_size == 6 && options.m_gap == 3 &&
			     options.m_thickness == 2 && options.m_outline == 1 && options.m_colour == 0xFFFFFFFFu &&
			     !options.m_centre_dot;

			ok = ok && options_follow_settings( *rig ) && rows_and_defaults( config );
			rig->m_crosshair.remove( );

			return ok;
		}

		// Scale with resolution's math: off, exact pixels; on, times
		// the window's height over 1080; an unknown height keeps them exact.
		// The thickness snaps to its 0.5 steps, one step at least.
		bool test_resolution_scale( ) {
			// only the switch and a known height change the scale.
			bool ok = resolution_scale( false, 1440.0f ) == 1.0f && resolution_scale( true, 1080.0f ) == 1.0f &&
			          std::fabs( resolution_scale( true, 1440.0f ) - 4.0f / 3.0f ) < 1e-6f &&
			          std::fabs( resolution_scale( true, 720.0f ) - 2.0f / 3.0f ) < 1e-6f &&
			          resolution_scale( true, 0.0f ) == 1.0f;

			// the thickness lands on its steps.
			ok = ok && snapped_thickness( 0.25 ) == 0.5f && snapped_thickness( 0.0 ) == 0.5f &&
			     snapped_thickness( 0.75 ) == 1.0f && snapped_thickness( 1.2 ) == 1.0f &&
			     snapped_thickness( 1.3 ) == 1.5f && snapped_thickness( 2.0 ) == 2.0f &&
			     snapped_thickness( 16.0 ) == 16.0f;

			return ok;
		}

		constexpr setting_choice_t old_styles[]{ { "classic", "" }, { "classic_dot", "" }, { "t", "" },
		                                         { "t_dot", "" },   { "dot", "" },         { "picture:ring", "" } };
		constexpr setting_choice_t old_indicators[]{
		    { "brackets", "" }, { "bars", "" }, { "squares", "" }, { "hidden", "" }, { "pictures:pads", "" } };

		// "ring" is 64 pixels wide; any other picture can't be read.
		int old_picture_width( void*, const char* name ) {
			return std::strcmp( name, "ring" ) == 0 ? 64 : 0;
		}

		// every setting the folds name.
		struct old_settings_t {
			setting_id_t style, colour, hud, size, thickness, resolution, pixels, old_thickness, mode, scale, alpha,
			    dot, hidden, picture, pictures, version;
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
			    add_text( config, style_setting, setting_type_t::choice, "classic", old_styles,
			              std::size( old_styles ) ),
			    add_text( config, colour_setting, setting_type_t::text, "#FFFFFF" ),
			    add_text( config, quickhud_style_setting, setting_type_t::choice, "brackets", old_indicators,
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
			    add_number( config, settings_version_setting, setting_type_t::integer, 0.0, 0.0, 1000.0 ) };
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
			return fresh.set_text( now.picture, "missing" ) && fresh.set_decimal( now.thickness, 1.3f ) &&
			       migrate_settings( fresh ) && std::strcmp( fresh.text( now.style ), "classic" ) == 0 &&
			       !fresh.toggle( now.resolution ) && fresh.integer( now.pixels ) == 21 &&
			       fresh.decimal( now.thickness ) == 1.5f;
		}

		// Scale with resolution without a window height: on, the stock size
		// kept; a 64 pixel picture drawn as it was, 64 pixels of 1080.
		bool migrates_resolution_mode( ) {
			Config               scaled;
			const old_settings_t mode = add_old_settings( scaled );
			bool ok = scaled.set_text( mode.mode, "resolution" ) && scaled.set_text( mode.picture, "ring" ) &&
			          migrate_settings( scaled, old_picture_width, nullptr ) && scaled.toggle( mode.resolution ) &&
			          std::strcmp( scaled.text( mode.style ), "picture:ring" ) == 0 &&
			          scaled.integer( mode.pixels ) == 64;
			Config               stock;
			const old_settings_t kept = add_old_settings( stock );
			ok                        = ok && stock.set_text( kept.mode, "resolution" ) && migrate_settings( stock ) &&
			     stock.toggle( kept.resolution ) && stock.integer( kept.pixels ) == 21;

			return ok;
		}

		// a setup from before: t with a red half opaque dot, and places for coop, fullgame and Wakeup.
		bool set_old_setup( Config& config, const old_settings_t& old ) {
			const setting_variant_t dot_places[]{ { "coop", 0.0, nullptr } };
			const setting_variant_t picture_places[]{ { "fullgame", 0.0, "ring" } };
			const setting_variant_t hidden_places[]{ { "coop", 1.0, nullptr } };
			const setting_variant_t thickness_places[]{ { "coop", 0.75, nullptr } };
			const setting_variant_t scale_places[]{ { "sp_a1_wakeup", 1080.0, nullptr } };
			bool                    ok = config.set_text( old.style, "t" ) && config.set_toggle( old.dot, true ) &&
			          config.set_variants( old.dot, dot_places, 1 ) &&
			          config.set_variants( old.picture, picture_places, 1 ) &&
			          config.set_text( old.colour, "#FF0000" ) && config.set_integer( old.alpha, 128 ) &&
			          config.set_text( old.pictures, "pads" ) && config.set_variants( old.hidden, hidden_places, 1 ) &&
			          config.set_decimal( old.size, 9.0f ) && config.set_decimal( old.old_thickness, 0.25f ) &&
			          config.set_variants( old.old_thickness, thickness_places, 1 ) &&
			          config.set_text( old.mode, "pixels" ) && config.set_integer( old.scale, 720 ) &&
			          config.set_variants( old.scale, scale_places, 1 );

			return ok;
		}

		// the old choices are folded into the new settings, places included.
		bool folds_old_setup( Config& config, const old_settings_t& old ) {
			bool ok = true;

			// migrate once: the style and colour take the old choices.
			ok = ok && migrate_settings( config, old_picture_width, nullptr ) &&
			     config.integer( old.version ) == settings_version;
			ok = ok && std::strcmp( config.text( old.style ), "t_dot" ) == 0 &&
			     value_at( config, old.style, "coop" ) == "t" &&
			     value_at( config, old.style, "fullgame" ) == "picture:ring" &&
			     std::strcmp( config.text( old.colour ), "#FF000080" ) == 0 &&
			     config.variant_count( old.colour ) == 0 &&
			     std::strcmp( config.text( old.hud ), "pictures:pads" ) == 0 &&
			     value_at( config, old.hud, "coop" ) == "hidden" && config.decimal( old.size ) == 9.0f;

			// the thickness on its steps.
			ok = ok && config.decimal( old.thickness ) == 0.5f &&
			     value_at( config, old.thickness, "coop" ) == std::to_string( 1.0 );

			// a window height scaled with the window: Scale with resolution, the
			// stock 21 pixels times 1080 over 720, round(31.5); 21 in Wakeup; the
			// 64 pixel picture times 1080 over 720 in fullgame.
			ok = ok && config.toggle( old.resolution ) &&
			     value_at( config, old.resolution, "sp_a1_wakeup" ) == std::to_string( 1.0 ) &&
			     config.integer( old.pixels ) == 32 &&
			     value_at( config, old.pixels, "sp_a1_wakeup" ) == std::to_string( 21.0 ) &&
			     value_at( config, old.pixels, "coop" ) == std::to_string( 32.0 ) &&
			     value_at( config, old.pixels, "fullgame" ) == std::to_string( 96.0 );

			return ok;
		}

		// the old ones are back at their defaults, and a second run changes nothing.
		bool resets_old_settings( Config& config, const old_settings_t& old ) {
			bool ok = true;

			// the old ones are back at their defaults, without places.
			ok = ok && config.integer( old.alpha ) == 255 && !config.toggle( old.dot ) &&
			     config.variant_count( old.dot ) == 0 && config.variant_count( old.picture ) == 0 &&
			     std::strcmp( config.text( old.pictures ), shapes_choice ) == 0 &&
			     config.variant_count( old.hidden ) == 0 && config.decimal( old.old_thickness ) == 2.0f &&
			     config.variant_count( old.old_thickness ) == 0 && config.integer( old.scale ) == 0 &&
			     config.variant_count( old.scale ) == 0 && config.text( old.mode )[ 0 ] == '\0';

			// once only: a second run changes nothing.
			ok = ok && config.set_text( old.style, "dot" ) && !migrate_settings( config, old_picture_width, nullptr ) &&
			     std::strcmp( config.text( old.style ), "dot" ) == 0;

			return ok;
		}

		// the settings from before the new set fold into it once, values by
		// place included, and keep the same look; the old ones are reset.
		bool test_settings_migration( ) {
			Config               config;
			const old_settings_t old = add_old_settings( config );
			return set_old_setup( config, old ) && folds_old_setup( config, old ) &&
			       resets_old_settings( config, old ) && migrates_fresh_setup( ) && migrates_resolution_mode( );
		}

		// the preview follows Scaling: nearest pixel with Point, filtered with Smooth.
		bool preview_follows_scaling( rig_t& rig ) {
			image_t image{ };
			bool    nearest{ };
			bool    ok = find_ui_image( rig.m_preview.c_str( ), image, &nearest ) && !nearest;
			ok         = ok && rig.m_config.set_text( rig.m_config.find( scaling_setting ), point_choice ) &&
			     find_ui_image( rig.m_preview.c_str( ), image, &nearest ) && nearest;
			ok = ok && rig.m_config.set_text( rig.m_config.find( scaling_setting ), smooth_choice ) &&
			     find_ui_image( rig.m_preview.c_str( ), image, &nearest ) && !nearest;

			return ok;
		}

		// the feature: nothing drawn while off or out of a level; the shapes
		// built when switched on in a level, again when an option, the scale
		// or the portals change, and taken away at the menu.
		bool test_crosshair_feature( ) {
			// an installed rig on a map.
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( ) && !rig->m_crosshair.drawing_crosshair( );

			// the preview is on the heading from the start, and a change makes a new one.
			const int previews = rig->m_previews;
			ok                 = ok && previews == 1 && rig->m_preview.rfind( "?p2sr/image/", 0 ) == 0;

			// nothing is drawn while both are off.
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			// on at the menu: still nothing.
			rig->m_crosshair.set_enabled( true, false );
			rig->frame( );
			ok = ok && rig->m_crosshair.drawing_crosshair( ) && rig->m_draw->count( ) == 0;  // at the menu

			// on a map it draws.
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );

			// classic with the outline: four arms and their outlines.
			ok = ok && rig->m_draw->count( ) == 8;

			// another style makes a new preview and more shapes.
			const std::string before = rig->m_preview;
			ok = ok && rig->m_config.set_text( rig->m_config.find( style_setting ), "classic_dot" ) &&
			     rig->m_previews == previews + 1 && rig->m_preview != before;
			rig->frame( );
			ok = ok && rig->m_draw->count( ) >= 10;

			ok = ok && preview_follows_scaling( *rig );

			// the quickhud too: the gun's portals.
			rig->m_crosshair.set_enabled( true, true );
			rig->m_gun.m_held          = true;
			rig->m_gun.m_can_fire[ 0 ] = rig->m_gun.m_can_fire[ 1 ] = true;
			rig->frame( );
			ok = ok && rig->m_crosshair.drawing_quickhud( ) && rig->m_draw->count( ) >= 16;

			// back at the menu: the layer is cleared (its shapes fade out).
			rig->m_state.m_map[ 0 ] = '\0';
			rig->frame( );
			rig->m_crosshair.set_enabled( false, false );
			rig->frame( );
			ok = ok && !rig->m_crosshair.drawing_crosshair( );

			// removing drops the preview and its pictures.
			const std::size_t images = ui_image_count( );
			rig->m_crosshair.remove( );

			return ok && rig->m_preview.empty( ) && ui_image_count( ) < images && !rig->m_crosshair.installed( );
		}

		// where the game wouldn't draw its own crosshair (an object held, the game paused), neither draws and the
		// portal gun isn't read; they come back when it would. Without hud_quickinfo only the indicator goes.
		bool test_game_draws( ) {
			// crosshair and quickhud drawing with a held gun.
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun.m_held          = true;
			rig->m_gun.m_can_fire[ 0 ] = rig->m_gun.m_can_fire[ 1 ] = true;
			rig->m_crosshair.set_enabled( true, true );
			rig->frame( );
			const std::size_t drawn = rig->m_draw->count( );
			ok                      = ok && drawn >= 8;

			// the game wouldn't draw: nothing does.
			rig->m_game_draws = false;
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			// paused (the pause menu): hidden too, whatever the game's check says.
			rig->m_game_draws     = true;
			rig->m_state.m_paused = true;
			rig->frame( );
			ok                    = ok && rig->m_draw->count( ) == 0;
			rig->m_state.m_paused = false;
			rig->m_game_draws     = false;

			// a change the game would show waits too.
			rig->m_gun.m_placed[ 0 ] = true;
			ok = ok && rig->m_config.set_text( rig->m_config.find( style_setting ), "classic_dot" );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			// back with the centre dot: its rect and outline more.
			rig->m_game_draws = true;
			rig->frame( );
			const std::size_t dotted = rig->m_draw->count( );
			ok                       = ok && dotted == drawn + 2;

			// hud_quickinfo 0: the game draws no brackets, so the
			// portal indicator goes and the crosshair stays; back with it on.
			rig->m_quickinfo = false;
			rig->frame( );
			ok               = ok && rig->m_draw->count( ) == 10;
			rig->m_quickinfo = true;
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == dotted;
			rig->m_crosshair.remove( );

			return ok;
		}

		// draws one slot's view a fifth of a second on; returns its triangles.
		std::size_t draw_view( rig_t& rig, screen_frame_t& frame, const screen_view_t& area, std::uint8_t slot,
		                       double& now ) {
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
		std::size_t draw_sides( rig_t& rig, screen_frame_t& frame, std::uint8_t slot, double& now, bool& blue,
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
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );

			// blue's robot fires its first portal, orange's its second, both placed.
			rig->m_gun                 = { true, { true, false }, { true, false } };
			rig->m_second_gun          = { true, { false, true }, { false, true } };
			rig->m_state.m_splitscreen = true;
			rig->frame( );

			// both robots' guns are read.
			ok = ok && rig->m_slots_read == 3u;

			auto   frame = std::make_unique< screen_frame_t >( );
			double now   = 0.0;

			// after the fades, each view has its own side.
			bool blue{ }, orange{ };

			for( int fade = 0; fade < 3; ++fade )
				draw_sides( *rig, *frame, 0, now, blue, orange );

			const std::size_t first = draw_sides( *rig, *frame, 0, now, blue, orange );
			ok                      = ok && first > 8 && blue && !orange;
			ok = ok && draw_sides( *rig, *frame, 1, now, blue, orange ) == first && !blue && orange;

			// one player: only the local player's gun, its side in any view.
			rig->m_state.m_splitscreen = false;
			rig->m_slots_read          = 0;
			rig->m_gun.m_placed[ 0 ]   = false;  // a change, so it is read and built again
			rig->frame( );
			draw_sides( *rig, *frame, 1, now, blue, orange );  // the slots' own fade out
			ok = ok && rig->m_slots_read == 1u && draw_sides( *rig, *frame, 1, now, blue, orange ) == first && blue &&
			     !orange;
			rig->m_crosshair.remove( );

			return ok;
		}

		// draws one slot's view until its fades end; returns its triangles.
		std::size_t settled_triangles( rig_t& rig, screen_frame_t& frame, std::uint8_t slot, double& now ) {
			for( int fade = 0; fade < 3; ++fade )
				draw_view( rig, frame, { 0, 0, 1280, 360 }, slot, now );

			return draw_view( rig, frame, { 0, 0, 1280, 360 }, slot, now );
		}

		// split screen: the crosshair too is kept to each robot's
		// view, and drawn there only while that robot's own HUD would draw
		// it; the other view keeps its own.
		bool test_split_views( ) {
			// split screen with both robots holding a gun.
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );
			rig->m_gun = rig->m_second_gun = { true, { true, true }, { false, false } };
			rig->m_state.m_splitscreen     = true;
			rig->frame( );

			auto   frame = std::make_unique< screen_frame_t >( );
			double now   = 0.0;

			// both views draw the same crosshair.
			const std::size_t both = settled_triangles( *rig, *frame, 0, now );
			ok                     = ok && both > 16 && settled_triangles( *rig, *frame, 1, now ) == both;

			// orange's HUD hides its crosshair: orange's view goes blank, blue's stays.
			rig->m_second_draws = false;
			rig->frame( );
			ok = ok && settled_triangles( *rig, *frame, 1, now ) == 0 &&
			     settled_triangles( *rig, *frame, 0, now ) == both;

			// and back.
			rig->m_second_draws = true;
			rig->frame( );
			ok = ok && settled_triangles( *rig, *frame, 1, now ) == both &&
			     settled_triangles( *rig, *frame, 0, now ) == both;
			rig->m_crosshair.remove( );

			return ok;
		}

		// Hidden counts only with the portal indicator's row on: with it off the stock brackets show, whatever the
		// style says, and nobody is told. on again, hidden hides them.
		bool hidden_needs_the_row( rig_t& rig, setting_id_t hidden ) {
			Config& config = rig.m_config;

			rig.m_crosshair.set_enabled( false, false );
			bool ok = !rig.m_crosshair.hiding_brackets( ) && !rig.m_crosshair.quickhud_hidden( ) &&
			          config.set_text( hidden, "brackets" ) && config.set_text( hidden, hidden_choice ) &&
			          !rig.m_crosshair.hiding_brackets( ) && rig.m_stock_changes == 0;

			rig.m_crosshair.set_enabled( false, true );
			ok = ok && rig.m_crosshair.hiding_brackets( ) && rig.m_crosshair.quickhud_hidden( );

			return ok;
		}

		// a hidden portal indicator: no shapes and no portal gun read
		// per frame, the stock brackets hidden only with its row on, and
		// whoever hides them told when that changes.
		bool test_quickhud_hidden( ) {
			// a held gun has shapes to show.
			quickhud_options_t options{ };
			quickhud_state_t   state{ };
			state.m_held          = true;
			state.m_can_fire[ 0 ] = state.m_can_fire[ 1 ] = true;
			rect_list_t rects{ };
			quickhud_rects( options, state, 1.0f, rects );
			bool ok = rects.m_count != 0;

			// hidden, it has none.
			options.m_hidden = true;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 0;

			// the installed feature shows the indicator by default.
			auto rig       = std::make_unique< rig_t >( );
			ok             = ok && rig->install( ) && !quickhud_options( rig->m_config ).m_hidden;
			Config& config = rig->m_config;

			// hidden is one of the portal indicator style's choices.
			const setting_id_t hidden = config.find( quickhud_style_setting );
			const auto*        info   = config.info( hidden );
			ok = ok && info && info->m_type == setting_type_t::choice && std::strcmp( info->m_section, section ) == 0;

			// on, it draws and hides the stock brackets.
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun = state;
			rig->m_crosshair.set_enabled( false, true );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) != 0 && rig->m_gun_reads == 1 && rig->m_crosshair.hiding_brackets( ) &&
			     rig->m_stock_changes == 0;

			// hidden: the shapes go, and then nothing is read or drawn.
			ok = ok && config.set_text( hidden, hidden_choice ) && quickhud_options( config ).m_hidden &&
			     rig->m_stock_changes == 0;
			rig->frame( );
			const int reads = rig->m_gun_reads;

			for( int frame = 0; frame < 5; ++frame )
				rig->frame( );

			ok = ok && rig->m_draw->count( ) == 0 && rig->m_gun_reads == reads &&
			     !rig->m_crosshair.drawing_quickhud( ) && rig->m_crosshair.hiding_brackets( );

			// the crosshair still draws; the gun stays unread.
			rig->m_crosshair.set_enabled( true, true );
			rig->frame( );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 8 && rig->m_gun_reads == reads;

			ok = ok && hidden_needs_the_row( *rig, hidden );

			rig->m_crosshair.remove( );

			return ok && !rig->m_crosshair.hiding_brackets( );
		}

		// the section's rows in their groups, each under a smaller heading marked "# ".
		std::string listed_section( settings::SettingsModel& model ) {
			std::string listed;
			bool        in_section = false;

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const settings::row_t& row = model.rows( )[ index ];
				if( row.m_kind == static_cast< std::int32_t >( settings::row_kind_t::owner ) )
					in_section = false;

				if( row.m_anchor >= 0 )
					in_section = std::strcmp( row.m_label, section ) == 0;
				else if( in_section )
					listed += std::string( row.m_kind == static_cast< std::int32_t >( settings::row_kind_t::setting )
					                           ? ""
					                           : "# " ) +
					          row.m_label + "|";
			}

			return listed;
		}

		// the Crosshair section's heading carries the preview's source.
		bool test_heading_image( ) {
			// a settings page over the installed feature.
			auto rig = std::make_unique< rig_t >( );
			if( !rig->install( ) )
				return false;

			settings::SettingsModel model( rig->m_config );
			bool                    ok = model.set_heading_image( section, rig->m_preview.c_str( ) ) &&
			          model.reveal( rig->m_config.find( colour_setting ) );

			// the heading's row carries the picture.
			bool found = false;

			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const settings::row_t& row = model.rows( )[ index ];
				if( row.m_kind != static_cast< std::int32_t >( settings::row_kind_t::setting ) &&
				    std::strcmp( row.m_label, section ) == 0 )
					found = std::strcmp( row.m_image, rig->m_preview.c_str( ) ) == 0;
			}

			const std::string listed = listed_section( model );

			ok = ok &&
			     listed ==
			         "# Shape|Crosshair style|# Size|Scale with resolution|Arm length|Gap|Thickness|Outline|Scaling|# "
			         "Colour|Colour|# Portal indicator|Portal indicator style|"
			         "Blue portal colour|Orange portal colour|";
			if( !ok )
				std::printf( "  crosshair rows: %s\n", listed.c_str( ) );

			// an empty source takes it away.
			ok = ok && found && model.set_heading_image( section, "" );

			for( std::size_t index = 0; index < *model.row_count( ); ++index )
				ok = ok && model.rows( )[ index ].m_image[ 0 ] == '\0';

			rig->m_crosshair.remove( );
			return ok;
		}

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
			bool ok = write_file( folder.file( "a.png" ), png ) && write_file( folder.file( "B.PNG" ), png ) &&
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
			ok = ok && crosshair_picture_layers( 5, 3, options, 1.0f, layers ) == 1 && layers[ 0 ].m_place.m_width == 5;

			// a white pixel tinted half-opaque green; a grey one takes half the colour.
			const std::vector< std::uint8_t > white{ 255, 255, 255, 255 };
			const std::vector< std::uint8_t > grey{ 128, 128, 128, 255 };
			std::vector< std::uint8_t >       preview( 4 * 4 * 4, 0 );
			draw_picture( white.data( ), 1, 1, { 0, 0, 1, 1 }, 4, preview.data( ), 0x8000FF00u );
			const std::uint8_t* centre = &preview[ ( 2 * 4 + 2 ) * 4 ];
			ok = ok && centre[ 0 ] == 0 && centre[ 1 ] == 255 && centre[ 2 ] == 0 && centre[ 3 ] == 128;
			draw_picture( grey.data( ), 1, 1, { -1, -1, 1, 1 }, 4, preview.data( ), 0xFFFF0000u );
			const std::uint8_t* corner = &preview[ ( 1 * 4 + 1 ) * 4 ];

			return ok && corner[ 0 ] == 128 && corner[ 1 ] == 0 && corner[ 3 ] == 255;
		}

		// the styles list the pictures after their shapes.
		bool styles_list_pictures( rig_t& rig, const TempFolder& folder ) {
			Config& config = rig.m_config;

			const setting_info_t* picture = config.info( config.find( style_setting ) );
			const setting_info_t* set     = config.info( config.find( quickhud_style_setting ) );
			bool ok = picture && set && std::strcmp( config.text( config.find( style_setting ) ), "classic" ) == 0 &&
			          picture->m_choices && std::strcmp( picture->m_choices[ 0 ].m_id, "classic" ) == 0 &&
			          std::strcmp( picture->m_choices[ 5 ].m_id, "picture:broken" ) == 0 &&
			          std::strcmp( picture->m_choices[ 5 ].m_label, "broken (picture)" ) == 0 &&
			          std::strcmp( picture->m_choices[ 6 ].m_id, "picture:dot" ) == 0 &&
			          !picture->m_choices[ 7 ].m_id && std::strcmp( set->m_choices[ 3 ].m_id, hidden_choice ) == 0 &&
			          !set->m_choices[ 4 ].m_id;
			ok = ok && rig.m_crosshair.folder( ) == folder.file( "crosshairs" );

			return ok;
		}

		std::string row_colour( rig_t& rig, std::size_t index ) {
			return rig.m_crosshair.picture_rows( )[ index ].m_colour;
		}

		// the rows carry the crosshair's colour (the outline's eight black copies, then the picture tinted) and follow
		// the colour, the outline and the scaling.
		bool picture_rows_follow_settings( rig_t& rig ) {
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
			bool ok = std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs" ) ) ) &&
			          write_file( folder.file( "crosshairs/dot.png" ), png ) &&
			          write_file( folder.file( "crosshairs/broken.png" ), "not a picture" );

			// install with a UI, so pictures load.
			Ui   ui;  // no backend: its commands wait in the queue
			auto rig         = std::make_unique< rig_t >( );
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
		bool moved( rig_t& rig, const std::vector< Crosshair::picture_row_view_t >& single, std::size_t index,
		            std::size_t from, std::int32_t x, std::int32_t y ) {
			const Crosshair::picture_row_view_t& row = rig.m_crosshair.picture_rows( )[ index ];

			return std::strcmp( row.m_source, single[ from ].m_source ) == 0 &&
			       row.m_left == single[ from ].m_left + x && row.m_top == single[ from ].m_top + y &&
			       row.m_width == single[ from ].m_width;
		}

		// split screen: each view's rows from its own robot's gun, then one set as views and guns go.
		bool draws_each_view( rig_t& rig, const std::vector< Crosshair::picture_row_view_t >& single ) {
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
			auto rig         = std::make_unique< rig_t >( );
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
		    { "crosshair_shapes", test_crosshair_shapes },
		    { "crosshair_quickhud_shapes", test_quickhud_shapes },
		    { "crosshair_colours", test_colours },
		    { "crosshair_rasterize", test_rasterize },
		    { "crosshair_options", test_crosshair_options },
		    { "crosshair_feature", test_crosshair_feature },
		    { "crosshair_game_draws", test_game_draws },
		    { "crosshair_split_quickhud", test_split_quickhud },
		    { "crosshair_split_views", test_split_views },
		    { "crosshair_split_pictures", test_split_pictures },
		    { "crosshair_quickhud_hidden", test_quickhud_hidden },
		    { "crosshair_heading_image", test_heading_image },
		    { "crosshair_png_decode", test_png_decode },
		    { "crosshair_picture_scan", test_picture_scan },
		    { "crosshair_picture_load", test_picture_load },
		    { "crosshair_picture_places", test_picture_places },
		    { "crosshair_picture_tint", test_picture_tint },
		    { "crosshair_picture_settings", test_picture_settings },
		    { "crosshair_settings_migration", test_settings_migration },
		    { "crosshair_resolution_scale", test_resolution_scale },
		};
	}

	test_table_t crosshair_tests( ) noexcept {
		return make_table( tests );
	}
}
