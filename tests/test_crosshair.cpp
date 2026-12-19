#include "test_support.h"
#include "tests.h"

#include "config.h"
#include "crosshair/crosshair.h"
#include "crosshair/crosshair_pictures.h"
#include "crosshair/crosshair_shapes.h"
#include "events.h"
#include "files.h"
#include "settings/settings_model.h"
#include "text.h"
#include "ui.h"
#include "ui_image.h"
#include "ui_images.h"
#include "world_draw.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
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
			int                          m_brackets_changes{ };
			float                        m_scale{ 1.0f };
			std::string                  m_preview;
			int                          m_previews{ };
			Ui*                          m_ui{ };
			const char*                  m_user_data{ };
			Crosshair                    m_crosshair;

			bool install( ) {
				crosshair_sources_t sources{ };
				sources.m_events     = &m_events;
				sources.m_config     = &m_config;
				sources.m_draw       = m_draw.get( );
				sources.m_portal_gun = []( void* context, std::int32_t slot, quickhud_state_t& out ) {
					auto* rig = static_cast< rig_t* >( context );
					out       = slot == 1 ? rig->m_second_gun : rig->m_gun;
					++rig->m_gun_reads;
					rig->m_slots_read |= 1u << slot;
					return true;
				};
				sources.m_game_draws = []( void* context, std::int32_t slot ) {
					auto* rig = static_cast< rig_t* >( context );
					return slot == 1 ? rig->m_second_draws : rig->m_game_draws;
				};
				sources.m_view_centre = []( void* context, std::int32_t slot, std::int32_t& x, std::int32_t& y ) {
					auto* rig = static_cast< rig_t* >( context );
					x         = rig->m_centres[ slot ][ 0 ];
					y         = rig->m_centres[ slot ][ 1 ];
					return rig->m_views[ slot ];
				};
				sources.m_controlled_slot = []( void* context ) {
					return static_cast< rig_t* >( context )->m_controlled;
				};
				sources.m_quickinfo = []( void* context ) {
					return static_cast< rig_t* >( context )->m_quickinfo;
				};
				sources.m_brackets_changed = []( void* context ) {
					++static_cast< rig_t* >( context )->m_brackets_changes;
				};
				sources.m_scale = []( void* context ) {
					return static_cast< rig_t* >( context )->m_scale;
				};
				sources.m_set_preview = []( void* context, const char* source ) {
					auto* rig      = static_cast< rig_t* >( context );
					rig->m_preview = source;
					++rig->m_previews;
				};
				sources.m_context   = this;
				sources.m_ui        = m_ui;
				sources.m_user_data = m_user_data;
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

		// where the game wouldn't draw its own crosshair (#957: its check says
		// no, as while an object is held, #1001; or the game is paused),
		// neither draws, and the portal gun isn't read; they come back when
		// it would. Without hud_quickinfo only the portal indicator goes.
		bool test_game_draws( ) {
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun.m_held          = true;
			rig->m_gun.m_can_fire[ 0 ] = rig->m_gun.m_can_fire[ 1 ] = true;
			rig->m_crosshair.set_enabled( true, true );
			rig->frame( );
			const std::size_t drawn = rig->m_draw->count( );
			ok                      = ok && drawn >= 8;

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
			ok                       = ok && rig->m_config.set_toggle( rig->m_config.find( centre_dot_setting ), true );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;

			// back with the centre dot: its rect and outline more.
			rig->m_game_draws = true;
			rig->frame( );
			const std::size_t dotted = rig->m_draw->count( );
			ok                       = ok && dotted == drawn + 2;

			// hud_quickinfo 0 (#1001): the game draws no brackets, so the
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

		// split screen (#1399): each robot's portal indicator comes from its
		// own portal gun and shows in its own view only; the crosshair in
		// both. Outside split screen one, from the local player, in any view.
		bool test_split_quickhud( ) {
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );
			// blue's robot fires its first portal, orange's its second, both placed.
			rig->m_gun                 = { true, { true, false }, { true, false } };
			rig->m_second_gun          = { true, { false, true }, { false, true } };
			rig->m_state.m_splitscreen = true;
			rig->frame( );
			ok = ok && rig->m_slots_read == 3u;

			// a slot's view: whether it shows the blue side, the orange side.
			auto       frame = std::make_unique< screen_frame_t >( );
			double     now   = 0.0;
			const auto sides = [ & ]( std::uint8_t slot, bool& blue, bool& orange ) {
				rig->m_draw->set_slot( slot );
				rig->m_draw->frame_view( *frame, view_matrix_t{ }, { 0, 0, 640, 720 }, slot, 1280, 720, now );
				now += 0.2;
				blue = orange = false;
				for( std::size_t vertex = 0; vertex < frame->m_triangles * 3; ++vertex ) {
					const std::uint32_t colour = frame->m_vertices[ vertex ].m_colour & 0xFFFFFFu;
					blue                       = blue || colour == 0x40A0FFu;
					orange                     = orange || colour == 0xFFA020u;
				}
				return frame->m_triangles;
			};
			bool blue{ }, orange{ };
			for( int fade = 0; fade < 3; ++fade )
				sides( 0, blue, orange );
			const std::size_t first = sides( 0, blue, orange );
			ok                      = ok && first > 8 && blue && !orange;
			ok                      = ok && sides( 1, blue, orange ) == first && !blue && orange;

			// one player: only the local player's gun, its side in any view.
			rig->m_state.m_splitscreen = false;
			rig->m_slots_read          = 0;
			rig->m_gun.m_placed[ 0 ]   = false;  // a change, so it is read and built again
			rig->frame( );
			sides( 1, blue, orange );  // the slots' own fade out
			ok = ok && rig->m_slots_read == 1u && sides( 1, blue, orange ) == first && blue && !orange;
			rig->m_crosshair.remove( );
			return ok;
		}

		// split screen (#1412): the crosshair too is kept to each robot's
		// view, and drawn there only while that robot's own HUD would draw
		// it; the other view keeps its own.
		bool test_split_views( ) {
			auto rig = std::make_unique< rig_t >( );
			bool ok  = rig->install( );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_crosshair.set_enabled( true, true );
			rig->m_gun = rig->m_second_gun = { true, { true, true }, { false, false } };
			rig->m_state.m_splitscreen     = true;
			rig->frame( );

			auto       frame     = std::make_unique< screen_frame_t >( );
			double     now       = 0.0;
			const auto triangles = [ & ]( std::uint8_t slot ) {
				for( int fade = 0; fade < 4; ++fade ) {
					rig->m_draw->set_slot( slot );
					rig->m_draw->frame_view( *frame, view_matrix_t{ }, { 0, 0, 1280, 360 }, slot, 1280, 720, now );
					now += 0.2;
				}
				return frame->m_triangles;
			};
			const std::size_t both = triangles( 0 );
			ok                     = ok && both > 16 && triangles( 1 ) == both;

			// orange's HUD hides its crosshair: orange's view goes blank, blue's stays.
			rig->m_second_draws = false;
			rig->frame( );
			ok = ok && triangles( 1 ) == 0 && triangles( 0 ) == both;
			// and back.
			rig->m_second_draws = true;
			rig->frame( );
			ok = ok && triangles( 1 ) == both && triangles( 0 ) == both;
			rig->m_crosshair.remove( );
			return ok;
		}

		// a hidden portal indicator (#953): no shapes and no portal gun read
		// per frame, the stock brackets hidden even with its row off, and
		// whoever hides them told when that changes.
		bool test_quickhud_hidden( ) {
			quickhud_options_t options{ };
			quickhud_state_t   state{ };
			state.m_held          = true;
			state.m_can_fire[ 0 ] = state.m_can_fire[ 1 ] = true;
			rect_list_t rects{ };
			quickhud_rects( options, state, 1.0f, rects );
			bool ok          = rects.m_count != 0;
			options.m_hidden = true;
			quickhud_rects( options, state, 1.0f, rects );
			ok = ok && rects.m_count == 0;

			auto rig                  = std::make_unique< rig_t >( );
			ok                        = ok && rig->install( ) && !quickhud_options( rig->m_config ).m_hidden;
			Config&            config = rig->m_config;
			const setting_id_t hidden = config.find( hidden_setting );
			const auto*        info   = config.info( hidden );
			ok                        = ok && info && info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, section ) == 0;

			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->m_gun = state;
			rig->m_crosshair.set_enabled( false, true );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) != 0 && rig->m_gun_reads == 1 && rig->m_crosshair.hiding_brackets( ) && rig->m_brackets_changes == 0;

			// hidden: the shapes go, and then nothing is read or drawn.
			ok = ok && config.set_toggle( hidden, true ) && quickhud_options( config ).m_hidden && rig->m_brackets_changes == 0;
			rig->frame( );
			const int reads = rig->m_gun_reads;
			for( int frame = 0; frame < 5; ++frame )
				rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0 && rig->m_gun_reads == reads && !rig->m_crosshair.drawing_quickhud( ) && rig->m_crosshair.hiding_brackets( );

			// the crosshair still draws; the gun stays unread.
			rig->m_crosshair.set_enabled( true, true );
			rig->frame( );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 8 && rig->m_gun_reads == reads;

			// with the portal indicator's row off, the brackets stay hidden;
			// showing it again brings them back, and says so.
			rig->m_crosshair.set_enabled( false, false );
			ok = ok && rig->m_crosshair.hiding_brackets( ) && config.set_toggle( hidden, false ) && !rig->m_crosshair.hiding_brackets( ) && rig->m_brackets_changes == 1;
			ok = ok && config.set_toggle( hidden, true ) && rig->m_brackets_changes == 2;
			rig->m_crosshair.remove( );
			return ok && !rig->m_crosshair.hiding_brackets( );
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

		// ---- pictures (#781) ---------------------------------------------------

		void put_u32( std::string& out, std::uint32_t value ) {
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
			std::string raw;
			for( std::uint32_t y = 0; y < height; ++y ) {
				raw += '\0';  // filter: none
				raw.append( reinterpret_cast< const char* >( rgba.data( ) ) + static_cast< std::size_t >( y ) * width * 4, static_cast< std::size_t >( width ) * 4 );
			}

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
			std::uint32_t a = 1, b = 0;
			for( const char character : raw ) {
				a = ( a + static_cast< std::uint8_t >( character ) ) % 65521;
				b = ( b + a ) % 65521;
			}
			put_u32( zlib, b << 16 | a );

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
			const std::vector< std::uint8_t > pixels{ 255, 0, 0, 255, 0, 0, 255, 128 };
			const std::string                 png  = make_png( 2, 1, pixels );
			const auto*                       data = reinterpret_cast< const std::uint8_t* >( png.data( ) );
			image_t                           image;
			bool                              ok = png_file( data, png.size( ) ) && decode_png( data, png.size( ), image, false ) && image.m_width == 2 && image.m_height == 1 &&
			          image.m_pixels == pixels;
			ok = ok && decode_png( data, png.size( ), image ) && image.m_pixels[ 6 ] == 128 && image.m_pixels[ 7 ] == 128;  // premultiplied blue
			ok = ok && decode_image( data, png.size( ), image ) && image.m_width == 2;
			ok = ok && !decode_png( data, png.size( ) - 20, image ) && image.m_pixels.empty( );
			const std::uint8_t jpeg[]{ 0xFF, 0xD8, 0xFF, 0xE0, 0, 0, 0, 0 };
			return ok && !png_file( jpeg, sizeof( jpeg ) ) && !decode_png( jpeg, sizeof( jpeg ), image );
		}

		// the folder's PNG files and complete sets, sorted; names that can't
		// be listed are skipped.
		bool test_picture_scan( ) {
			TempFolder        folder( "crosshair_scan" );
			const std::string png = solid_png( 2, 2, 0xFFFFFFFFu );
			bool              ok  = write_file( folder.file( "a.png" ), png ) && write_file( folder.file( "B.PNG" ), png ) && write_file( folder.file( "bad!.png" ), png ) &&
			          write_file( folder.file( ".hidden.png" ), png ) && write_file( folder.file( "shapes.png" ), png ) && write_file( folder.file( "notes.txt" ), "x" );
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "set1" ) ), error );
			std::filesystem::create_directories( std::filesystem::u8path( folder.file( "set2" ) ), error );
			for( const auto& side : set_files ) {
				for( const char* file : side )
					ok = ok && write_file( folder.file( ( std::string( "set1/" ) + file ).c_str( ) ), png );
			}
			ok = ok && write_file( folder.file( "set2/blue_placed.png" ), png );

			picture_names_t files, sets;
			scan_pictures( folder.path( ), files, sets );
			ok = ok && files.m_count == 2 && std::strcmp( files.m_names[ 0 ].data( ), "B" ) == 0 && std::strcmp( files.m_names[ 1 ].data( ), "a" ) == 0;
			ok = ok && sets.m_count == 1 && std::strcmp( sets.m_names[ 0 ].data( ), "set1" ) == 0;

			scan_pictures( folder.file( "missing" ), files, sets );
			ok = ok && files.m_count == 0 && sets.m_count == 0;
			return ok && picture_name( "my cross-hair_2.0" ) && !picture_name( "" ) && !picture_name( " a" ) && !picture_name( "shapes" ) &&
			       !picture_name( std::string( max_picture_name + 1, 'a' ).c_str( ) ) && picture_name( std::string( max_picture_name, 'a' ).c_str( ) );
		}

		// a picture loads as straight RGBA; a missing, non-PNG or too large
		// one says why.
		bool test_picture_load( ) {
			TempFolder folder( "crosshair_load" );
			bool       ok = write_file( folder.file( "ok.png" ), solid_png( 3, 2, 0x80FF0000u ) ) && write_file( folder.file( "wide.png" ), solid_png( 257, 1, 0xFFFFFFFFu ) ) &&
			          write_file( folder.file( "text.png" ), "not a picture" );
			image_t image;
			ok = ok && load_picture( folder.file( "ok.png" ), image ) == picture_error_t::none && image.m_width == 3 && image.m_height == 2 && image.m_pixels[ 0 ] == 255 &&
			     image.m_pixels[ 3 ] == 128;
			ok = ok && load_picture( folder.file( "wide.png" ), image ) == picture_error_t::too_large && image.m_pixels.empty( );
			ok = ok && load_picture( folder.file( "text.png" ), image ) == picture_error_t::not_png;
			ok = ok && load_picture( folder.file( "missing.png" ), image ) == picture_error_t::unreadable;
			return ok && std::strlen( picture_error_text( picture_error_t::too_large ) ) != 0;
		}

		// where pictures go: centred on the centre pixel, the quickhud's sides
		// quickhud_reach from it, both scaled; the preview draws them there.
		bool test_picture_places( ) {
			const auto is_place = []( const picture_place_t& place, std::int32_t left, std::int32_t top, std::int32_t width, std::int32_t height ) {
				return place.m_left == left && place.m_top == top && place.m_width == width && place.m_height == height;
			};
			bool ok = is_place( centred_place( 5, 5, 1.0f ), -2, -2, 5, 5 ) && is_place( centred_place( 4, 6, 2.0f ), -4, -6, 8, 12 );
			ok      = ok && is_place( side_place( 0, 8, 10, 1.0f ), -24, -5, 8, 10 ) && is_place( side_place( 1, 8, 10, 1.0f ), 17, -5, 8, 10 );
			ok      = ok && is_place( side_place( 1, 8, 10, 2.0f ), 33, -10, 16, 20 );

			// a 2 by 2 red picture centred on an 8 pixel preview covers (3, 3) to (4, 4).
			const std::vector< std::uint8_t > red{ 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
			std::vector< std::uint8_t >       preview( 8 * 8 * 4, 0 );
			draw_picture( red.data( ), 2, 2, centred_place( 2, 2, 1.0f ), 8, preview.data( ) );
			const auto alpha = [ & ]( int x, int y ) {
				return preview[ ( static_cast< std::size_t >( y ) * 8 + static_cast< std::size_t >( x ) ) * 4 + 3 ];
			};
			ok = ok && alpha( 3, 3 ) == 255 && alpha( 4, 4 ) == 255 && alpha( 2, 3 ) == 0 && alpha( 5, 4 ) == 0 && preview[ ( 3 * 8 + 3 ) * 4 ] == 255;
			// one far outside is cut, not written past the buffer.
			draw_picture( red.data( ), 2, 2, { 100, 100, 2, 2 }, 8, preview.data( ) );
			return ok;
		}

		// a crosshair picture's layers (#952): the outline's eight black copies
		// round it, then the picture in the crosshair's colour; the preview
		// multiplies the picture by the tint.
		bool test_picture_tint( ) {
			crosshair_options_t options{ };
			picture_layer_t     layers[ max_picture_layers ];
			std::size_t         count = crosshair_picture_layers( 5, 5, options, 1.0f, layers );
			bool                ok    = count == max_picture_layers && layers[ 8 ].m_tint == 0xFFFFFFFFu && layers[ 8 ].m_place.m_left == -2 && layers[ 0 ].m_tint == 0xFF000000u &&
			          layers[ 0 ].m_place.m_left == -3 && layers[ 0 ].m_place.m_top == -3 && layers[ 7 ].m_place.m_left == -1 && layers[ 7 ].m_place.m_top == -1;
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

		// the picture settings list the folder's files and sets after the
		// shapes; without a drawing UI nothing is loaded and the shapes stay.
		bool test_picture_settings( ) {
			TempFolder        folder( "crosshair_settings" );
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );
			bool              ok  = std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs" ) ) ) &&
			          write_file( folder.file( "crosshairs/dot.png" ), png ) && write_file( folder.file( "crosshairs/broken.png" ), "not a picture" );

			Ui   ui;  // no backend: its commands wait in the queue
			auto rig                      = std::make_unique< rig_t >( );
			rig->m_ui                     = &ui;
			rig->m_user_data              = folder.path( );
			ok                            = ok && rig->install( );
			Config&               config  = rig->m_config;
			const setting_info_t* picture = config.info( config.find( picture_setting ) );
			const setting_info_t* set     = config.info( config.find( quickhud_picture_setting ) );
			ok                            = ok && picture && set && std::strcmp( config.text( config.find( picture_setting ) ), shapes_choice ) == 0 && picture->m_choices &&
			     std::strcmp( picture->m_choices[ 0 ].m_id, shapes_choice ) == 0 && std::strcmp( picture->m_choices[ 1 ].m_id, "broken" ) == 0 &&
			     std::strcmp( picture->m_choices[ 2 ].m_id, "dot" ) == 0 && !picture->m_choices[ 3 ].m_id &&
			     !set->m_choices[ 1 ].m_id;
			ok = ok && rig->m_crosshair.folder( ) == folder.file( "crosshairs" );

			// chosen, the picture is drawn by the document in place of the
			// shapes; one that isn't a PNG leaves the shapes.
			const std::size_t images = ui_image_count( );
			// the picture, and a new preview showing it.
			ok = ok && config.set_text( config.find( picture_setting ), "dot" ) && ui_image_count( ) == images + 2;
			rig->m_crosshair.set_enabled( true, false );
			copy_text( rig->m_state.m_map, "sp_a1_intro3" );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 0;
			// the picture carries the crosshair's colour (#952): its outline's
			// eight black copies, then the picture tinted.
			const auto row_colour = [ & ]( std::size_t index ) {
				return std::string( rig->m_crosshair.picture_rows( )[ index ].m_colour );
			};
			ok = ok && rig->m_crosshair.picture_row_count( ) == max_picture_layers && row_colour( 0 ) == "#000000FF" && row_colour( 8 ) == "#FFFFFFFF";
			ok = ok && config.set_text( config.find( colour_setting ), "#00FF00" ) && config.set_integer( config.find( alpha_setting ), 128 );
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == max_picture_layers && row_colour( 0 ) == "#00000080" && row_colour( 8 ) == "#00FF0080";
			ok = ok && config.set_integer( config.find( outline_setting ), 0 );
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == 1 && row_colour( 0 ) == "#00FF0080" && config.set_integer( config.find( outline_setting ), 1 );
			ok = ok && config.set_text( config.find( picture_setting ), "broken" );
			rig->frame( );
			ok = ok && rig->m_draw->count( ) == 8;
			rig->m_crosshair.remove( );
			return ok && ui_image_count( ) <= images;
		}

		// split screen (#1412): the crosshair picture and the indicator's
		// picture set are drawn for each view on the screen, centred in it and
		// from its own robot's gun; one gun gone changes only its view's
		// rows. Held full screen, the one view's; with no view known, the
		// controlled robot's at the centre; outside split screen the one set,
		// as before.
		bool test_split_pictures( ) {
			TempFolder        folder( "crosshair_split" );
			const std::string png = solid_png( 4, 4, 0xFFFFFFFFu );
			bool              ok  = std::filesystem::create_directories( std::filesystem::u8path( folder.file( "crosshairs/set1" ) ) ) &&
			          write_file( folder.file( "crosshairs/dot.png" ), png );
			for( const auto& side : set_files ) {
				for( const char* file : side )
					ok = ok && write_file( folder.file( ( std::string( "crosshairs/set1/" ) + file ).c_str( ) ), png );
			}

			Ui   ui;  // no backend: its commands wait in the queue
			auto rig         = std::make_unique< rig_t >( );
			rig->m_ui        = &ui;
			rig->m_user_data = folder.path( );
			ok               = ok && rig->install( );
			Config& config   = rig->m_config;
			ok               = ok && config.set_text( config.find( picture_setting ), "dot" ) && config.set_text( config.find( quickhud_picture_setting ), "set1" );
			rig->m_crosshair.set_enabled( true, true );
			copy_text( rig->m_state.m_map, "mp_coop_doors" );
			rig->m_gun = rig->m_second_gun = { true, { true, true }, { true, false } };

			// one player first: the crosshair's nine layers and both sides.
			rig->frame( );
			const std::size_t                            one = max_picture_layers + 2;
			std::vector< Crosshair::picture_row_view_t > single( rig->m_crosshair.picture_rows( ), rig->m_crosshair.picture_rows( ) + rig->m_crosshair.picture_row_count( ) );
			ok = ok && single.size( ) == one;
			// a row as the single player's moved by x, y.
			const auto moved = [ & ]( std::size_t index, std::size_t from, std::int32_t x, std::int32_t y ) {
				const Crosshair::picture_row_view_t& row = rig->m_crosshair.picture_rows( )[ index ];
				return std::strcmp( row.m_source, single[ from ].m_source ) == 0 && row.m_left == single[ from ].m_left + x && row.m_top == single[ from ].m_top + y &&
				       row.m_width == single[ from ].m_width;
			};

			// both views: a set in each, round its own centre.
			rig->m_state.m_splitscreen = true;
			rig->m_views[ 0 ] = rig->m_views[ 1 ] = true;
			rig->m_centres[ 0 ][ 1 ]              = -180;
			rig->m_centres[ 1 ][ 1 ]              = 180;
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == one * 2 && moved( 0, 0, 0, -180 ) && moved( one - 1, one - 1, 0, -180 ) && moved( one, 0, 0, 180 ) &&
			     moved( one * 2 - 1, one - 1, 0, 180 );

			// orange's gun goes: its view keeps the crosshair, loses its sides;
			// blue's is untouched.
			rig->m_second_gun = { };
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == one * 2 - 2 && moved( one - 1, one - 1, 0, -180 ) && moved( one, 0, 0, 180 ) &&
			     moved( one * 2 - 3, max_picture_layers - 1, 0, 180 );

			// orange held full screen: orange's view alone, at the centre.
			rig->m_views[ 0 ]        = false;
			rig->m_centres[ 1 ][ 1 ] = 0;
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == max_picture_layers && moved( 0, 0, 0, 0 );
			// no view known: the controlled robot's (blue's), at the centre.
			rig->m_views[ 1 ] = false;
			rig->frame( );
			ok                = ok && rig->m_crosshair.picture_row_count( ) == one && moved( 0, 0, 0, 0 ) && moved( one - 1, one - 1, 0, 0 );
			rig->m_controlled = 1;
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == max_picture_layers;

			// one player again: the rows as at first.
			rig->m_state.m_splitscreen = false;
			rig->frame( );
			ok = ok && rig->m_crosshair.picture_row_count( ) == one && moved( 0, 0, 0, 0 ) && moved( one - 1, one - 1, 0, 0 );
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
		};
	}

	test_table_t crosshair_tests( ) noexcept {
		return make_table( tests );
	}
}
