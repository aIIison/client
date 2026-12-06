#include "test_support.h"
#include "tests.h"

#include "config.h"
#include "crosshair/crosshair.h"
#include "crosshair/crosshair_shapes.h"
#include "events.h"
#include "settings/settings_model.h"
#include "text.h"
#include "ui_images.h"
#include "world_draw.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

// the custom crosshair and quickhud (#774): the shapes, the colours, the
// preview's pixels, the options from the settings, and the feature drawing
// into the overlay's crosshair layer.
namespace p2sr::tests {
	namespace {
		using namespace crosshair;

		bool is( const rect_t& rect, float x, float y, float width, float height ) {
			return rect.m_x == x && rect.m_y == y && rect.m_width == width && rect.m_height == height;
		}

		// the classic crosshair: four arms gap pixels from a centre block
		// thickness wide, the same on every side; the T leaves out the top
		// arm, the dot only the block; the outline comes first, black.
		bool test_crosshair_shapes( ) {
			rect_list_t         rects{ };
			crosshair_options_t options{ };
			options.m_size      = 4;
			options.m_gap       = 2;
			options.m_thickness = 1;
			options.m_outline   = 0;
			crosshair_rects( options, 1.0f, rects );
			bool ok = rects.m_count == 4 && is( rects.m_rects[ 0 ], -6, 0, 4, 1 ) && is( rects.m_rects[ 1 ], 3, 0, 4, 1 ) && is( rects.m_rects[ 2 ], 0, -6, 1, 4 ) &&
			          is( rects.m_rects[ 3 ], 0, 3, 1, 4 );

			// thickness 2: the block covers -1 to 1, the arms keep 2 from it.
			options.m_thickness = 2;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 4 && is( rects.m_rects[ 0 ], -7, -1, 4, 2 ) && is( rects.m_rects[ 1 ], 3, -1, 4, 2 );

			options.m_style = crosshair_style_t::t_shape;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 3;

			options.m_style = crosshair_style_t::dot;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 1 && is( rects.m_rects[ 0 ], -1, -1, 2, 2 );

			// classic with the centre dot and an outline: five outlines first.
			options.m_style      = crosshair_style_t::classic;
			options.m_centre_dot = true;
			options.m_outline    = 1;
			options.m_colour     = 0x8000FF00u;
			crosshair_rects( options, 1.0f, rects );
			ok = ok && rects.m_count == 10 && is( rects.m_rects[ 0 ], -8, -2, 6, 4 ) && rects.m_rects[ 0 ].m_colour == 0x80000000u && rects.m_rects[ 9 ].m_colour == 0x8000FF00u &&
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
			// half: the thickness stays a pixel at least.
			options.m_thickness = 1;
			crosshair_rects( options, 0.4f, rects );
			ok = ok && rects.m_count == 4 && rects.m_rects[ 0 ].m_height == 1.0f;
			// no arms: nothing.
			options.m_size = 0;
			crosshair_rects( options, 1.0f, rects );
			return ok && rects.m_count == 0;
		}

		// the quickhud: nothing without the gun; a side per portal the gun
		// fires, blue left and orange right, filled while placed.
		bool test_quickhud_shapes( ) {
			rect_list_t        rects{ };
			quickhud_options_t options{ };
			quickhud_state_t   state{ };
			quickhud_rects( options, state, 1.0f, rects );
			bool ok = rects.m_count == 0;

			state.m_held          = true;
			state.m_can_fire[ 0 ] = state.m_can_fire[ 1 ] = true;
			state.m_placed[ 0 ]                           = true;
			quickhud_rects( options, state, 1.0f, rects );
			// brackets: three rects a side; the placed one solid, the other a third as opaque.
			ok = ok && rects.m_count == 6 && rects.m_rects[ 0 ].m_colour == options.m_blue && rects.m_rects[ 0 ].m_x < 0.0f &&
			     rects.m_rects[ 3 ].m_colour == with_alpha( options.m_orange, 85 ) && rects.m_rects[ 3 ].m_x > 0.0f &&
			     rects.m_rects[ 0 ].m_x + rects.m_rects[ 0 ].m_width == -16.0f && rects.m_rects[ 3 ].m_x == 17.0f;

			options.m_style = quickhud_style_t::bars;
			quickhud_rects( options, state, 1.0f, rects );
			// a filled bar for blue, an outline of four for orange.
			ok = ok && rects.m_count == 5 && is( rects.m_rects[ 0 ], -20, -10, 4, 20 ) && rects.m_rects[ 1 ].m_colour == options.m_orange;

			options.m_style     = quickhud_style_t::squares;
			state.m_placed[ 1 ] = true;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 2 && is( rects.m_rects[ 0 ], -22, -3, 6, 6 ) && is( rects.m_rects[ 1 ], 17, -3, 6, 6 );

			// a gun that fires only blue: no orange side.
			state.m_can_fire[ 1 ] = false;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 1;

			state.m_held = false;
			quickhud_rects( options, state, 1.0f, rects );
			return ok && rects.m_count == 0;
		}

		bool test_colours( ) {
			std::uint32_t colour = 7;
			bool          ok     = parse_colour( "#40a0FF", colour ) && colour == 0xFF40A0FFu && parse_colour( "00ff00", colour ) && colour == 0xFF00FF00u;
			colour               = 7;
			ok                   = ok && !parse_colour( "#12345", colour ) && !parse_colour( "#1234567", colour ) && !parse_colour( "zz0000", colour ) && !parse_colour( nullptr, colour ) &&
			     !parse_colour( "", colour ) && colour == 7;
			return ok && with_alpha( 0xFF102030u, 128 ) == 0x80102030u && with_alpha( 0xFF102030u, 300 ) == 0xFF102030u && with_alpha( 0xFF102030u, -1 ) == 0x00102030u;
		}

		// the preview's pixels: the centre pixel at side / 2, cut at the edges,
		// and a colour with alpha laid over another.
		bool test_rasterize( ) {
			constexpr std::int32_t      side = 4;
			std::vector< std::uint8_t > pixels( side * side * 4, 0 );
			rect_list_t                 rects{ };
			rects.add( { 0, 0, 1, 1, 0xFFFF0000u, 1 } );
			rects.add( { -10, -10, 9, 9, 0xFF0000FFu, 2 } );  // the top-left pixel only
			rasterize( rects, side, pixels.data( ) );
			const auto at = [ & ]( int x, int y ) {
				return pixels.data( ) + ( y * side + x ) * 4;
			};
			bool ok = at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] == 0 && at( 2, 2 )[ 3 ] == 255 && at( 0, 0 )[ 2 ] == 255 && at( 0, 0 )[ 3 ] == 255 && at( 1, 1 )[ 3 ] == 0 &&
			          at( 3, 3 )[ 3 ] == 0;

			// half-opaque white over the red: pink, solid.
			rects.m_count = 0;
			rects.add( { 0, 0, 1, 1, 0x80FFFFFFu, 3 } );
			rasterize( rects, side, pixels.data( ) );
			ok = ok && at( 2, 2 )[ 0 ] == 255 && at( 2, 2 )[ 1 ] >= 127 && at( 2, 2 )[ 1 ] <= 129 && at( 2, 2 )[ 3 ] == 255;
			// half-opaque over nothing: the colour, half opaque.
			rects.m_count = 0;
			rects.add( { 1, 1, 1, 1, 0x80FFFFFFu, 4 } );
			rasterize( rects, side, pixels.data( ) );
			return ok && at( 3, 3 )[ 0 ] == 255 && at( 3, 3 )[ 3 ] == 128;
		}

		struct rig_t {
			Events                       m_events;
			Config                       m_config;
			game_state_t                 m_state{ };
			std::unique_ptr< WorldDraw > m_draw{ std::make_unique< WorldDraw >( ) };
			quickhud_state_t             m_gun{ };
			float                        m_scale{ 1.0f };
			std::string                  m_preview;
			int                          m_previews{ };
			Crosshair                    m_crosshair;

			bool install( ) {
				crosshair_sources_t sources{ };
				sources.m_events     = &m_events;
				sources.m_config     = &m_config;
				sources.m_draw       = m_draw.get( );
				sources.m_portal_gun = []( void* context, quickhud_state_t& out ) {
					out = static_cast< rig_t* >( context )->m_gun;
					return true;
				};
				sources.m_scale = []( void* context ) {
					return static_cast< rig_t* >( context )->m_scale;
				};
				sources.m_set_preview = []( void* context, const char* source ) {
					auto* rig      = static_cast< rig_t* >( context );
					rig->m_preview = source;
					++rig->m_previews;
				};
				sources.m_context = this;
				return m_crosshair.install( sources );
			}

			void frame( ) {
				m_events.dispatch( frame_event_t{ 0, 1.0f / 60.0f, &m_state } );
			}
		};

		// the options are settings in the Crosshair section; bad text gives
		// the default colour.
		bool test_crosshair_options( ) {
			auto                  rig    = std::make_unique< rig_t >( );
			bool                  ok     = rig->install( );
			Config&               config = rig->m_config;
			const setting_info_t* colour = config.info( config.find( colour_setting ) );
			ok                           = ok && colour && std::strcmp( colour->m_section, section ) == 0 && config.find( orange_setting ) != invalid_setting;

			crosshair_options_t options = crosshair_options( config );
			ok                          = ok && options.m_style == crosshair_style_t::classic && options.m_size == 6 && options.m_gap == 3 && options.m_thickness == 2 && options.m_outline == 1 &&
			     options.m_colour == 0xFFFFFFFFu && !options.m_centre_dot;

			ok = ok && config.set_text( config.find( style_setting ), "t" ) && config.set_text( config.find( colour_setting ), "#00ff00" ) &&
			     config.set_integer( config.find( alpha_setting ), 128 ) && config.set_toggle( config.find( centre_dot_setting ), true ) &&
			     config.set_text( config.find( quickhud_style_setting ), "squares" ) && config.set_text( config.find( blue_setting ), "nonsense" );
			options                      = crosshair_options( config );
			const quickhud_options_t hud = quickhud_options( config );
			ok                           = ok && options.m_style == crosshair_style_t::t_shape && options.m_colour == 0x8000FF00u && options.m_centre_dot && hud.m_style == quickhud_style_t::squares &&
			     hud.m_blue == 0xFF40A0FFu && hud.m_orange == 0xFFFFA020u;

			// a fresh Config without them: the defaults.
			Config empty;
			ok = ok && crosshair_options( empty ).m_size == 6 && quickhud_options( empty ).m_style == quickhud_style_t::brackets;
			rig->m_crosshair.remove( );
			return ok;
		}

		// the feature: nothing drawn while off or out of a level; the shapes
		// built when switched on in a level, again when an option, the scale
		// or the portals change, and taken away at the menu.
		bool test_crosshair_feature( ) {
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( ) && !rig->m_crosshair.drawing_crosshair( );
			// the preview is on the heading from the start, and a change makes a new one.
			const int previews = rig->m_previews;
			ok                 = ok && previews == 1 && rig->m_preview.rfind( "?p2sr/image/", 0 ) == 0;

			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			rig->m_crosshair.set_enabled( true, false );
			rig->frame( );
			ok = ok && rig->m_crosshair.drawing_crosshair( ) && rig->m_draw->count( ) == 0;  // at the menu

			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );
			// classic with the outline: four arms and their outlines.
			ok = ok && rig->m_draw->count( ) == 8;

			const std::string before = rig->m_preview;
			ok                       = ok && rig->m_config.set_toggle( rig->m_config.find( centre_dot_setting ), true ) && rig->m_previews == previews + 1 && rig->m_preview != before;
			rig->frame( );
			ok = ok && rig->m_draw->count( ) >= 10;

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

			const std::size_t images = ui_image_count( );
			rig->m_crosshair.remove( );
			return ok && rig->m_preview.empty( ) && ui_image_count( ) < images && !rig->m_crosshair.installed( );
		}

		// the Crosshair section's heading carries the preview's source.
		bool test_heading_image( ) {
			auto rig = std::make_unique< rig_t >( );
			if( !rig->install( ) )
				return false;

			settings::SettingsModel model( rig->m_config );
			bool                    ok    = model.set_heading_image( section, rig->m_preview.c_str( ) ) && model.reveal( rig->m_config.find( colour_setting ) );
			bool                    found = false;
			for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
				const settings::row_t& row = model.rows( )[ index ];
				if( row.m_kind != static_cast< std::int32_t >( settings::row_kind_t::setting ) && std::strcmp( row.m_label, section ) == 0 )
					found = std::strcmp( row.m_image, rig->m_preview.c_str( ) ) == 0;
			}
			// an empty source takes it away.
			ok = ok && found && model.set_heading_image( section, "" );
			for( std::size_t index = 0; index < *model.row_count( ); ++index )
				ok = ok && model.rows( )[ index ].m_image[ 0 ] == '\0';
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
		    { "crosshair_heading_image", test_heading_image },
		};
	}

	test_table_t crosshair_tests( ) noexcept {
		return make_table( tests );
	}
}
