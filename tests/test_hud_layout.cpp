#include "tests.h"

#include "config.h"
#include "config_file.h"
#include "events.h"
#include "files.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_layout.h"
#include "hud_test_support.h"
#include "test_support.h"
#include "triggers/triggers.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// one stored layout on three screens: 16:9, ultrawide 21:9 and 5:4,
		// with the element scaled with the screen height. each anchor keeps
		// its edge distance or its centring.
		bool test_layout_anchors( ) {
			using hud::anchor_choices;
			using hud::anchor_count;
			using hud::anchor_label;
			using hud::anchor_name;
			using hud::anchor_named;
			using hud::anchor_t;
			using hud::anchor_x;
			using hud::anchor_y;
			using hud::box_layout;
			using hud::box_t;
			using hud::layout_box;
			using hud::layout_t;
			using hud::nearest_anchor;
			const float screens[][ 2 ]{ { 1600.0f, 900.0f }, { 2560.0f, 1080.0f }, { 1280.0f, 1024.0f } };

			for( const auto& screen : screens ) {
				const float width  = screen[ 0 ];
				const float height = screen[ 1 ];
				const float scale  = height / 900.0f;
				const float w      = 320.0f * scale;
				const float h      = 90.0f * scale;

				// top right, 2.5% in from the right and 4% down: the right edge
				// stays 2.5% of the width from the screen's right edge.
				const box_t right = layout_box( { anchor_t::top_right, -0.025f, 0.04f }, w, h, width, height );
				if( !( near_to( width - ( right.m_x + right.m_width ), 0.025f * width ) &&
				       near_to( right.m_y, 0.04f * height ) ) )
					return false;

				// bottom centre, 5% up: centred, the bottom edge 5% above the screen's.
				const box_t bottom = layout_box( { anchor_t::bottom, 0.0f, -0.05f }, w, h, width, height );
				if( !( near_to( bottom.m_x + bottom.m_width * 0.5f, width * 0.5f ) &&
				       near_to( height - ( bottom.m_y + bottom.m_height ), 0.05f * height ) ) )
					return false;

				// top left: the old top-left fractions, unchanged.
				const box_t left = layout_box( { anchor_t::top_left, 0.025f, 0.044f }, w, h, width, height );
				if( !( near_to( left.m_x, 0.025f * width ) && near_to( left.m_y, 0.044f * height ) ) )
					return false;

				// any anchor gives back the box it was measured from.
				for( std::size_t anchor = 0; anchor < anchor_count; ++anchor ) {
					const box_t    box{ 0.3f * width, 0.6f * height, w, h };
					const layout_t layout = box_layout( box, static_cast< anchor_t >( anchor ), width, height );
					if( !same_box( layout_box( layout, w, h, width, height ), box ) )
						return false;
				}
			}

			// anchors by name, the choice list and the nearest anchor by thirds.
			anchor_t   named{ };
			const bool names = anchor_named( "bottom_right", named ) && named == anchor_t::bottom_right &&
			                   !anchor_named( "middle", named ) &&
			                   std::strcmp( anchor_choices( )[ 4 ].m_id, "center" ) == 0 &&
			                   std::strcmp( anchor_label( anchor_t::top ), "Top" ) == 0 &&
			                   anchor_x( anchor_t::right ) == 1.0f && anchor_y( anchor_t::right ) == 0.5f &&
			                   anchor_name( anchor_t::count ) == nullptr;
			const bool thirds =
			    nearest_anchor( { 1400.0f, 20.0f, 160.0f, 40.0f }, 1600.0f, 900.0f ) == anchor_t::top_right &&
			    nearest_anchor( { 700.0f, 800.0f, 200.0f, 60.0f }, 1600.0f, 900.0f ) == anchor_t::bottom &&
			    nearest_anchor( { 40.0f, 400.0f, 100.0f, 100.0f }, 1600.0f, 900.0f ) == anchor_t::left;

			return names && thirds;
		}

		// a growing element stays on its anchor: small and large ones at one layout put their anchor point on
		// the same screen spot, so a right-anchored one grows to the left and a bottom-anchored one upward.
		bool test_anchor_resize( ) {
			using hud::anchor_count;
			using hud::anchor_t;
			using hud::anchor_x;
			using hud::anchor_y;
			using hud::box_t;
			using hud::layout_box;
			using hud::layout_t;
			const float sizes[][ 2 ]{ { 120.0f, 40.0f }, { 360.0f, 130.0f }, { 0.0f, 0.0f } };
			const float width = 1600.0f, height = 900.0f;

			for( std::size_t index = 0; index < anchor_count; ++index ) {
				const auto     anchor = static_cast< anchor_t >( index );
				const float    ax     = anchor_x( anchor );
				const float    ay     = anchor_y( anchor );
				const layout_t layout{ anchor, ( 0.5f - ax ) * 0.05f, ( 0.5f - ay ) * 0.08f };
				const float    spot_x = ( ax + layout.m_x ) * width;
				const float    spot_y = ( ay + layout.m_y ) * height;

				for( const auto& size : sizes ) {
					const box_t box = layout_box( layout, size[ 0 ], size[ 1 ], width, height );
					if( !( near_to( box.m_x + ax * box.m_width, spot_x ) &&
					       near_to( box.m_y + ay * box.m_height, spot_y ) ) )
						return false;
				}
			}

			return true;
		}

		// does this element sit at that anchor and offset in the selected layout?
		bool anchored_at( hud::Hud& hud, const char* id, hud::anchor_t anchor, float x, float y ) {
			const hud::layout_t layout = hud.registry( ).layout( element_index( hud.registry( ), id ) );

			return layout.m_anchor == anchor && near_to( layout.m_x, x, 0.0001f ) && near_to( layout.m_y, y, 0.0001f );
		}

		// the client's elements anchored where they sit, 2.5% and 40 of 900
		// pixels in from the screen's edges.
		bool test_default_anchors( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;

			hud::Hud          hud;
			hud::SpeedElement speed;
			if( !hud.install( sources ) || !speed.join( ui, hud ) )
				return false;

			const bool anchored = anchored_at( hud, "timer", hud::anchor_t::top_left, 0.025f, 0.044f ) &&
			                      anchored_at( hud, "status", hud::anchor_t::top_right, -0.025f, 0.044f ) &&
			                      anchored_at( hud, "inputs", hud::anchor_t::bottom_left, 0.025f, -0.044f ) &&
			                      anchored_at( hud, "speed", hud::anchor_t::bottom, 0.0f, -0.044f ) &&
			                      anchored_at( hud, "attempt", hud::anchor_t::bottom_right, -0.025f, -0.044f );
			speed.remove( );
			hud.remove( );

			return anchored;
		}

		// each mode and map picks its layout, and the layouts' names read back.
		bool layout_names_work( ) {
			using hud::layout_id_t;

			const bool choose = hud::choose_layout( run_mode_t::run, true ) == layout_id_t::challenge_mode &&
			                    hud::choose_layout( run_mode_t::run, false ) == layout_id_t::fullgame &&
			                    hud::choose_layout( run_mode_t::practice, true ) == layout_id_t::practice &&
			                    hud::choose_layout( run_mode_t::practice, false ) == layout_id_t::practice;

			bool names = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				layout_id_t named{ };
				names = names && hud::layout_named( hud::layout_name( static_cast< layout_id_t >( index ) ), named ) &&
				        named == static_cast< layout_id_t >( index ) && hud::layout_label( named ) != nullptr;
			}

			layout_id_t coop{ };
			names = names && !hud::layout_named( "coop", coop ) && !hud::layout_named( nullptr, coop ) &&
			        !hud::layout_name( layout_id_t::count );

			return choose && names;
		}

		// a placement's setting text, written and read.
		bool placement_text_works( ) {
			const hud::placement_t placement{ { hud::anchor_t::top_right, -0.025f, 0.044f }, true };
			hud::placement_t       read{ };
			const bool             text =
			    hud::format_placement( placement ) == "1 top_right -0.025 0.044" &&
			    hud::parse_placement( "1 top_right -0.025 0.044", read ) && hud::same_placement( read, placement ) &&
			    hud::parse_placement( "0 center 0 -0.5", read ) && !read.m_visible &&
			    read.m_layout.m_anchor == hud::anchor_t::center && !hud::parse_placement( "1 top_right 0.1", read ) &&
			    !hud::parse_placement( "2 top_left 0 0", read ) && !hud::parse_placement( "1 top_left 0 0 0", read ) &&
			    !hud::parse_placement( "1 top_left 1.5 0", read ) && !hud::parse_placement( "1 nowhere 0 0", read ) &&
			    !hud::parse_placement( nullptr, read ) && read.m_layout.m_anchor == hud::anchor_t::center;

			return text;
		}

		// one frame of that state, and the layout the HUD uses after it.
		hud::layout_id_t layout_after_frame( Events& events, const hud::Hud& hud, const game_state_t& state ) {
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );

			return hud.layout( );
		}

		// each mode uses its layout: practice mode always, else challenge mode or fullgame by the map's flag,
		// coop included. the HUD picks it only when the mode or the flag changes.
		bool test_layout_choice( ) {
			using hud::layout_id_t;

			const bool names = layout_names_work( ) && placement_text_works( );

			// a coop host in a challenge mode map: the challenge mode layout.
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			game_state_t state{ };
			state.m_map[ 0 ]       = 'x';
			state.m_challenge_mode = true;
			state.m_coop_role      = coop_role_t::host;
			const bool coop_cm     = layout_after_frame( events, hud, state ) == layout_id_t::challenge_mode &&
			                     hud.registry( ).selected( ) == layout_id_t::challenge_mode;

			// the pause menu's switch to practice and back, then a fullgame map.
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practice = hud.layout( ) == layout_id_t::practice &&
			                      layout_after_frame( events, hud, state ) == layout_id_t::practice;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const bool run = hud.layout( ) == layout_id_t::challenge_mode;

			// the status chips sit elsewhere in the fullgame layout, so they move.
			hud.registry( ).set_placement( 1, layout_id_t::fullgame,
			                               { { hud::anchor_t::top_left, 0.1f, 0.1f }, true } );
			state.m_challenge_mode = false;
			const bool fullgame    = layout_after_frame( events, hud, state ) == layout_id_t::fullgame;

			// the HUD shows, so the switch fades: the elements that go fade out
			// first, and the rest follow once the fade's time has passed.
			const bool fading = hud.registry( ).switching( );

			for( int step = 0; step < 10; ++step )
				layout_after_frame( events, hud, state );

			const bool done = !hud.registry( ).switching( ) && hud.registry( ).selected( ) == layout_id_t::fullgame;
			hud.remove( );

			return names && coop_cm && practice && run && fullgame && fading && done;
		}

		// is this element shown in that layout?
		bool shows( const hud::HudRegistry& registry, const char* id, hud::layout_id_t layout ) {
			const std::size_t index = element_index( registry, id );

			return index < registry.count( ) && registry.placement( index, layout ).m_visible;
		}

		// the default layouts: challenge mode and practice show the CM timer, fullgame shows the fullgame
		// timer in the same corner and no attempt element.
		bool test_layout_defaults( ) {
			Events             events;
			Config             config;
			Ui                 ui;
			hud::Hud           hud;
			hud::SpeedElement  speed;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_config = &config;
			sources.m_events = &events;
			fullgame::FullgameHud fullgame_hud;

			if( !hud.install( sources ) || !speed.join( ui, hud ) ||
			    !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			using hud::layout_id_t;
			const bool cm = shows( registry, "timer", layout_id_t::challenge_mode ) &&
			                !shows( registry, "fullgame", layout_id_t::challenge_mode ) &&
			                shows( registry, "status", layout_id_t::challenge_mode );
			const bool full = shows( registry, "fullgame", layout_id_t::fullgame ) &&
			                  !shows( registry, "timer", layout_id_t::fullgame ) &&
			                  shows( registry, "status", layout_id_t::fullgame );
			const bool practice = shows( registry, "timer", layout_id_t::practice ) &&
			                      !shows( registry, "fullgame", layout_id_t::practice ) &&
			                      shows( registry, "status", layout_id_t::practice );

			// a lighter default: no inputs, speed, velocity or attempt
			// in any mode's layout; each is in the editor's picker.
			bool light = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				for( const char* id : { "inputs", "speed", "velocity", "attempt" } )
					light = light && !shows( registry, id, static_cast< layout_id_t >( index ) );
			}

			const bool corner = stored_text( registry, "fullgame", "fullgame" ) == "1 top_left 0.025 0.044" &&
			                    stored_text( registry, "cm", "fullgame" ) == "0 top_left 0.025 0.044";
			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			return cm && full && practice && light && corner;
		}

		// frames past a layout switch's fade, then how many of the CM timer and the attempts draw: 2 or 0.
		int drawn_after_fade( Events& events, const hud::HudRegistry& registry, const game_state_t& state,
		                      std::size_t attempt ) {
			for( int step = 0; step < 20; ++step )
				events.dispatch( frame_event_t{ 0, 0.016f, &state } );

			return static_cast< int >( registry.drawn( 0 ) ) + static_cast< int >( registry.drawn( attempt ) );
		}

		// practice out of challenge mode has no chamber timer to run: the CM
		// timer and the attempts stay away there, back in challenge mode and in
		// the editor's preview, and the layout keeps them.
		bool test_practice_out_of_challenge( ) {
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			if( !hud.install( sources ) )
				return false;

			hud::HudRegistry& registry = hud.registry( );
			const std::size_t attempt  = element_index( registry, "attempt" );

			registry.set_placement( attempt, hud::layout_id_t::practice, { registry.layout( attempt ), true } );

			game_state_t state{ };
			state.m_map[ 0 ] = 'x';

			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const int story = drawn_after_fade( events, registry, state, attempt );
			hud.set_preview( true );
			const int preview = drawn_after_fade( events, registry, state, attempt );
			hud.set_preview( false );
			const int after        = drawn_after_fade( events, registry, state, attempt );
			state.m_challenge_mode = true;
			const int challenge    = drawn_after_fade( events, registry, state, attempt );

			// a fullgame map in Run mode, and back to practice there.
			state.m_challenge_mode = false;
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			const int run = drawn_after_fade( events, registry, state, attempt );
			events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const int  again = drawn_after_fade( events, registry, state, attempt );
			const bool kept  = registry.placement( 0, hud::layout_id_t::practice ).m_visible;
			hud.remove( );

			if( story != 0 || preview != 2 || after != 0 || challenge != 2 || run != 0 || again != 0 || !kept )
				std::printf( "    practice out of challenge mode: story %d preview %d after %d challenge %d run %d "
				             "again %d kept %d\n",
				             story, preview, after, challenge, run, again, kept );

			return story == 0 && preview == 2 && after == 0 && challenge == 2 && run == 0 && again == 0 && kept;
		}

		// what a coop session is played as.
		struct coop_mode_t {
			run_mode_t       m_run_mode;
			bool             m_challenge_mode;
			hud::layout_id_t m_layout;
			bool             m_chamber;  // the CM timer shows
			bool             m_run;      // the full game timer shows
		};

		// only the mode's layout draws: its own timer, and nothing another layout has.
		bool only_mode_draws( const hud::HudRegistry& registry, const coop_mode_t& mode ) {
			bool passed = registry.selected( ) == mode.m_layout && !registry.switching( ) &&
			              registry.drawn( element_index( registry, "timer" ) ) == mode.m_chamber &&
			              registry.drawn( element_index( registry, "fullgame" ) ) == mode.m_run;

			for( std::size_t index = 0; index < registry.count( ); ++index )
				passed = passed && ( !registry.drawn( index ) || registry.placement( index, mode.m_layout ).m_visible );

			return passed;
		}

		// the session goes on in the mode: the pause menu's switch, then the map as it is played now.
		void play_as( Events& events, game_state_t& state, const coop_mode_t& mode, run_mode_t& mode_now ) {
			if( mode.m_run_mode != mode_now )
				events.dispatch( mode_changed_event_t{ mode.m_run_mode, mode_now } );

			mode_now               = mode.m_run_mode;
			state.m_challenge_mode = mode.m_challenge_mode;

			events.dispatch( map_loaded_event_t{ state.m_map } );
			events.dispatch( frame_event_t{ 0, 0.016f, &state } );
		}

		// a coop session goes from every mode to every other, on the host and the guest, also when the next change
		// comes while the last one still fades.
		bool test_coop_modes( ) {
			using hud::layout_id_t;
			Events                events;
			Ui                    ui;
			hud::Hud              hud;
			fullgame::Timer       timer;
			fullgame::FullgameHud fullgame_hud;
			game_state_t          state{ };

			hud::hud_sources_t sources{ };
			sources.m_ui     = &ui;
			sources.m_events = &events;

			fullgame::fullgame_sources_t run{ &events, nullptr, nullptr, nullptr };
			run.m_state = &state;

			if( !hud.install( sources ) || !timer.install( run ) || !timer.set_category( "coop_amc", false ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			const coop_mode_t modes[]{
			    { run_mode_t::run, true, layout_id_t::challenge_mode, true, false },
			    { run_mode_t::run, false, layout_id_t::fullgame, false, true },
			    { run_mode_t::practice, true, layout_id_t::practice, true, false },
			    { run_mode_t::practice, false, layout_id_t::practice, false, false },
			};

			std::snprintf( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			run_mode_t mode_now = run_mode_t::run;
			bool       passed   = true;

			for( const coop_role_t role : { coop_role_t::host, coop_role_t::guest } ) {
				state.m_coop_role = role;

				for( const coop_mode_t& from : modes ) {
					for( const coop_mode_t& to : modes ) {
						// at once, then after the fade.
						play_as( events, state, from, mode_now );
						play_as( events, state, to, mode_now );

						for( int step = 0; step < 20; ++step )
							events.dispatch( frame_event_t{ 0, 0.016f, &state } );

						passed = passed && only_mode_draws( hud.registry( ), to );
					}
				}
			}

			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			return passed;
		}

		// is this element so placed in that layout?
		bool placed_at( const hud::HudRegistry& registry, const char* id, hud::layout_id_t layout, bool visible,
		                hud::anchor_t anchor, float x, float y ) {
			const std::size_t index = element_index( registry, id );
			if( index >= registry.count( ) )
				return false;

			const hud::placement_t place = registry.placement( index, layout );

			return place.m_visible == visible && place.m_layout.m_anchor == anchor &&
			       near_to( place.m_layout.m_x, x, 0.0001f ) && near_to( place.m_layout.m_y, y, 0.0001f );
		}

		// one start on the old config: every layout has what the player changed, and the old settings are gone.
		bool single_layout_moved( const TempFolder& folder, bool first ) {
			using hud::layout_id_t;
			Config             config;
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::SpeedElement  speed;
			fullgame::Timer    timer;
			hud::hud_sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_config    = &config;
			sources.m_events    = &events;
			sources.m_user_data = folder.path( );
			fullgame::FullgameHud fullgame_hud;

			if( !config.load( folder.path( ) ) || !hud.install( sources ) || !speed.join( ui, hud ) ||
			    !timer.install( { &events, nullptr, &config, nullptr } ) ||
			    !fullgame_hud.install( ui, events, hud.registry( ), timer ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			bool                    passed   = true;

			for( std::size_t index = 0; index < hud::layout_count; ++index ) {
				const auto layout  = static_cast< layout_id_t >( index );
				const bool chamber = layout != layout_id_t::fullgame;

				passed = passed && placed_at( registry, "status", layout, true, hud::anchor_t::top_right, -0.025f, 0.044f ) &&
				         placed_at( registry, "speed", layout, true, hud::anchor_t::bottom, 0.0f, -0.044f ) &&
				         placed_at( registry, "inputs", layout, false, hud::anchor_t::bottom_left, 0.025f, -0.044f ) &&
				         placed_at( registry, "attempt", layout, chamber, hud::anchor_t::top_left, 0.5f, 0.5f ) &&
				         placed_at( registry, "timer", layout, chamber, hud::anchor_t::top_left, 0.3f, 0.044f ) &&
				         placed_at( registry, "fullgame", layout, !chamber, hud::anchor_t::top_left, 0.1f, 0.3f );
			}

			// the first start reset them; the second doesn't register them.
			const bool reset = first ? near_to( config.decimal( config.find( "hud_timer_x" ) ), 0.025f ) &&
			                               !config.toggle( config.find( "hud_inputs_visible" ) ) &&
			                               std::strcmp( config.text( config.find( "hud_attempt_anchor" ) ),
			                                            "bottom_right" ) == 0
			                         : config.find( "hud_timer_x" ) == invalid_setting &&
			                               config.find( "hud.cm.timer" ) == invalid_setting;

			if( first && !config.save( ) )
				return false;

			fullgame_hud.remove( );
			timer.remove( );
			hud.remove( );

			return passed && reset;
		}

		// a one-layout config moves once: what the player changed goes into every layout it is right for,
		// and the old settings go back to their defaults.
		bool test_single_layout_migration( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_single_layout" };
			write_file( folder.file( config_file_name ),
			            "version = 2\nhud_status_anchor = top_left\nhud_status_x = 0.805\nhud_status_y = "
			            "0.044\nhud_attempt_anchor = top_left\n"
			            "hud_attempt_x = 0.5\nhud_attempt_y = 0.5\nhud_attempt_visible = 1\nhud_speed_visible = "
			            "1\nhud_inputs_visible = 0\nhud_timer_x = 0.3\nhud_fullgame_x = 0.1\nhud_fullgame_y = 0.3\n" );
			// the second time, from the saved layouts alone.
			return single_layout_moved( folder, true ) && single_layout_moved( folder, false );
		}

		// snapping to the screen's edges, centre and safe margin and to other
		// boxes, the guides for each, Alt (distance 0), and clamping.
		bool test_snap( ) {
			using hud::box_t;
			using hud::clamp_box;
			using hud::guide_source_t;
			using hud::hit_box;
			using hud::snap_box;
			using hud::snap_t;
			const float width = 1600.0f, height = 900.0f, margin = 40.0f, distance = 8.0f;

			// 5 px from the left edge: snaps onto it, with a vertical guide at 0.
			snap_t     snap = snap_box( { 5.0f, 300.0f, 200.0f, 100.0f }, { nullptr, 0, width, height, margin, distance } );
			const bool edge = near_to( snap.m_box.m_x, 0.0f ) && near_to( snap.m_box.m_y, 300.0f ) &&
			                  snap.m_guide_count == 1 && snap.m_guides[ 0 ].m_vertical &&
			                  near_to( snap.m_guides[ 0 ].m_position, 0.0f ) &&
			                  snap.m_guides[ 0 ].m_source == guide_source_t::screen_edge;

			// centre 6 px right of the screen's centre: centred.
			snap              = snap_box( { 706.0f, 300.0f, 200.0f, 100.0f }, { nullptr, 0, width, height, margin, distance } );
			const bool centre = near_to( snap.m_box.m_x, 700.0f ) && snap.m_guide_count == 1 &&
			                    snap.m_guides[ 0 ].m_source == guide_source_t::screen_center;

			// bottom edge 3 px past the safe margin: onto it, horizontal guide at 860.
			snap              = snap_box( { 300.0f, 763.0f, 200.0f, 100.0f }, { nullptr, 0, width, height, margin, distance } );
			const bool safety = near_to( snap.m_box.m_y, 760.0f ) && snap.m_guide_count == 1 &&
			                    !snap.m_guides[ 0 ].m_vertical && near_to( snap.m_guides[ 0 ].m_position, 860.0f ) &&
			                    snap.m_guides[ 0 ].m_source == guide_source_t::safe_margin;

			// another element: its right edge (520) and top (200); both snap.
			const box_t other[]{ { 300.0f, 200.0f, 220.0f, 80.0f } };
			snap             = snap_box( { 524.0f, 202.0f, 150.0f, 60.0f }, { other, 1, width, height, margin, distance } );
			bool both_guides = snap.m_guide_count == 2;

			for( std::size_t index = 0; index < snap.m_guide_count; ++index )
				both_guides = both_guides && snap.m_guides[ index ].m_source == guide_source_t::element;

			const bool element = near_to( snap.m_box.m_x, 520.0f ) && near_to( snap.m_box.m_y, 200.0f ) && both_guides;

			// out of reach of everything: stays, no guides.
			snap             = snap_box( { 250.0f, 333.0f, 200.0f, 100.0f }, { other, 1, width, height, margin, distance } );
			const bool stays = near_to( snap.m_box.m_x, 250.0f ) && near_to( snap.m_box.m_y, 333.0f ) &&
			                   snap.m_guide_count == 0;

			// Alt: no snapping and no guides, even 2 px from an edge.
			snap            = snap_box( { 2.0f, 300.0f, 200.0f, 100.0f }, { other, 1, width, height, 0.0f, 0.0f } );
			const bool free = near_to( snap.m_box.m_x, 2.0f ) && snap.m_guide_count == 0;

			// dragged past the corner: back on the screen, snapping or not.
			snap               = snap_box( { 1500.0f, -60.0f, 200.0f, 100.0f }, { nullptr, 0, width, height, 0.0f, 0.0f } );
			const bool clamped = same_box( snap.m_box, { 1400.0f, 0.0f, 200.0f, 100.0f } ) &&
			                     same_box( clamp_box( { -50.0f, 870.0f, 200.0f, 100.0f }, width, height ),
			                               { 0.0f, 800.0f, 200.0f, 100.0f } ) &&
			                     same_box( clamp_box( { 30.0f, 30.0f, 2000.0f, 100.0f }, width, height ),
			                               { 0.0f, 30.0f, 2000.0f, 100.0f } );

			// the topmost box under a point; empty boxes are never hit.
			const box_t boxes[]{
			    { 0.0f, 0.0f, 100.0f, 100.0f }, { 50.0f, 50.0f, 100.0f, 100.0f }, { 60.0f, 60.0f, 0.0f, 0.0f } };
			const bool hits = hit_box( boxes, 3, 70.0f, 70.0f ) == 1 && hit_box( boxes, 3, 10.0f, 10.0f ) == 0 &&
			                  hit_box( boxes, 3, 300.0f, 10.0f ) == -1 && hit_box( nullptr, 0, 1.0f, 1.0f ) == -1;

			return edge && centre && safety && element && stays && free && clamped && hits;
		}

		// the registry keeps one placement per layout and element; set and reset change the selected layout
		// only, for a mod's element too.
		bool test_registry_layout( ) {
			using hud::layout_id_t;
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );
			const bool added =
			    registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } ) &&
			    registry.add( { "hud_value_chip", "/mods/hud_value/chip.rml", "Value chip", 0.4f, 0.2f, true } );

			const bool fresh = added && stored_text( registry, "cm", "timer" ) == "1 top_left 0.025 0.044" &&
			                   registry.selected( ) == layout_id_t::challenge_mode &&
			                   registry.layout( 0 ).m_anchor == hud::anchor_t::top_left &&
			                   near_to( registry.layout( 0 ).m_x, 0.025f );

			// a layout anchored to the bottom right, in this layout alone.
			const bool set = registry.set_layout( 1, { hud::anchor_t::bottom_right, -0.02f, -0.05f } ) &&
			                 stored_text( registry, "cm", "hud_value_chip" ) == "1 bottom_right -0.02 -0.05" &&
			                 registry.layout( 1 ).m_anchor == hud::anchor_t::bottom_right &&
			                 registry.placement( 1, layout_id_t::fullgame ).m_layout.m_anchor ==
			                     hud::anchor_t::top_left;
			const bool refuse = !registry.set_layout( 1, { hud::anchor_t::top_left, 1.5f, 0.0f } ) &&
			                    !registry.set_layout( 7, { } ) && !registry.set_placement( 0, layout_id_t::count, { } );
			const bool hidden = registry.set_visible( 1, false ) && !registry.visible( 1 ) &&
			                    registry.placement( 1, layout_id_t::practice ).m_visible;

			// another layout shows its own placements; reset changes only it.
			registry.select( layout_id_t::practice, 0.0, false );
			const bool other = registry.selected( ) == layout_id_t::practice && registry.visible( 1 ) &&
			                   registry.layout( 1 ).m_anchor == hud::anchor_t::top_left;
			registry.set_layout( 1, { hud::anchor_t::center, 0.0f, 0.1f } );
			registry.reset( 1 );
			const bool reset =
			    registry.layout( 1 ).m_anchor == hud::anchor_t::top_left && near_to( registry.layout( 1 ).m_x, 0.4f ) &&
			    near_to( registry.layout( 1 ).m_y, 0.2f ) && registry.visible( 1 ) &&
			    registry.placement( 1, layout_id_t::challenge_mode ).m_layout.m_anchor == hud::anchor_t::bottom_right;

			// without a config the registry keeps the layouts itself.
			hud::HudRegistry bare;
			bare.install( ui, nullptr );
			const bool kept = bare.add( { "bare", "x.rml", "Bare", 0.1f, 0.1f, true } ) &&
			                  bare.set_layout( 0, { hud::anchor_t::center, 0.0f, 0.1f } ) &&
			                  bare.layout( 0 ).m_anchor == hud::anchor_t::center &&
			                  near_to( bare.layout( 0 ).m_y, 0.1f ) &&
			                  bare.placement( 0, layout_id_t::fullgame ).m_layout.m_anchor == hud::anchor_t::top_left;
			bare.remove( );
			registry.remove( );

			return fresh && set && refuse && hidden && other && reset && kept;
		}

		// another version and broken JSON are refused; wrong fields leave the defaults.
		bool layouts_file_refusals( ) {
			hud::stored_layouts_t layouts;
			const bool            refused = !hud::read_layouts( "{ \"version\": 2, \"layouts\": { } }", layouts ) &&
			                     !hud::read_layouts( "{ \"version\": 1, ", layouts ) &&
			                     hud::read_layouts( "{ \"version\": 1, \"layouts\": { \"nowhere\": { \"name\": \"x\" "
			                                        "}, \"cm\": { \"elements\": { \"a\": 1, \"b\": { } } } } }",
			                                        layouts ) &&
			                     layouts[ 0 ].m_ids.size( ) == 1 && layouts[ 0 ].m_ids[ 0 ] == "b";

			// fields of the wrong type or out of range leave the defaults.
			hud::placement_t      place{ { hud::anchor_t::top_left, 0.1f, 0.1f }, true };
			hud::option_values_t  values = hud::default_values( { sample_options, 4 } );
			hud::stored_layouts_t odd;
			hud::read_layouts( "{ \"version\": 1, \"layouts\": { \"cm\": { \"elements\": { \"a\": { \"shown\": 0, "
			                   "\"anchor\": \"nowhere\", \"x\": 3, \"y\": \"0.5\", "
			                   "\"options\": { \"count\": 7, \"size\": true } } } } } }",
			                   odd );
			hud::read_fields( odd[ 0 ].m_fields[ 0 ], { sample_options, 4 }, place, values );
			const bool loose = place.m_visible && place.m_layout.m_anchor == hud::anchor_t::top_left &&
			                   near_to( place.m_layout.m_x, 0.1f ) &&
			                   values == hud::default_values( { sample_options, 4 } );

			if( !( refused && loose ) )
				std::printf( "  refused=%d loose=%d\n", refused, loose );

			return refused && loose;
		}

		// hud_layouts.json holds only what differs from the defaults and reads back the same, keeping a mod's
		// element that isn't loaded; another version or a broken file doesn't read.
		bool test_layouts_file( ) {
			using hud::layout_id_t;
			TempFolder         folder{ "hud_layouts_file" };
			Ui                 ui;
			bool               written{ }, back{ }, kept{ };
			hud::hud_element_t element{ "chip", "x.rml", "Chip", 0.1f, 0.1f, true };
			element.m_options      = sample_options;
			element.m_option_count = 4;
			{
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				registry.add( element );
				registry.add( { "timer", "screens/hud/timer.rml", "Timer", 0.025f, 0.044f, true } );
				registry.add( { "mod_chip", "/mods/m/chip.rml", "Mod chip", 0.2f, 0.2f, true } );
				registry.select( layout_id_t::fullgame, 0.0, false );
				registry.set_placement( 0, layout_id_t::fullgame,
				                        { { hud::anchor_t::bottom_right, -0.025f, 0.1f }, true } );
				registry.set_value( 0, registry.options( 0 ).find( "count" ), 8 );
				registry.set_value( 0, hud::option_opacity, 60 );
				registry.set_visible( 2, false );
				registry.set_name( layout_id_t::fullgame, "Mine" );

				std::string text;

				written = registry.save_file( ) && read_file( folder.file( hud::layouts_file_name ), text ) &&
				          text == "{\n  \"version\": 1,\n  \"layouts\": {\n    \"fullgame\": {\n      \"name\": "
				                  "\"Mine\",\n      \"elements\": {\n        \"chip\": {\n"
				                  "          \"anchor\": \"bottom_right\",\n          \"x\": -0.025,\n          "
				                  "\"options\": {\n            \"opacity\": 60,\n            \"count\": 8\n"
				                  "          }\n        },\n        \"mod_chip\": {\n          \"shown\": false\n      "
				                  "  }\n      }\n    }\n  }\n}\n";
				if( !written )
					std::printf( "  written:\n%s\n", text.c_str( ) );
			}

			{
				// read back; the mod's element is not loaded this time.
				hud::HudRegistry registry;
				registry.install( ui, nullptr, folder.path( ) );
				registry.add( element );
				back = stored_text( registry, "fullgame", "chip" ) == "1 bottom_right -0.025 0.1 opacity=60 count=8" &&
				       stored_text( registry, "cm", "chip" ) == "1 top_left 0.1 0.1" &&
				       registry.name( layout_id_t::fullgame ) == "Mine" &&
				       registry.name( layout_id_t::practice ).empty( );
				registry.set_name( layout_id_t::practice, "Practice one" );
				std::string text;
				kept = registry.save_file( ) && read_file( folder.file( hud::layouts_file_name ), text ) &&
				       text.find( "\"mod_chip\": {\n          \"shown\": false" ) != std::string::npos &&
				       text.find( "\"Practice one\"" ) != std::string::npos;
			}

			const bool strict = layouts_file_refusals( );

			if( !( written && back && kept && strict ) )
				std::printf( "  written=%d back=%d kept=%d strict=%d\n", written, back, kept, strict );

			return written && back && kept && strict;
		}

		// one start on the old config: the layouts read as they were, from the file.
		bool layouts_moved( const TempFolder& folder, bool first, std::string& first_text ) {
			using hud::layout_id_t;
			Config             config;
			Events             events;
			Ui                 ui;
			hud::Hud           hud;
			hud::SpeedElement  speed;
			hud::hud_sources_t sources{ };
			sources.m_ui        = &ui;
			sources.m_config    = &config;
			sources.m_events    = &events;
			sources.m_user_data = folder.path( );

			if( !config.load( folder.path( ) ) || !hud.install( sources ) || !speed.join( ui, hud ) )
				return false;

			const hud::HudRegistry& registry = hud.registry( );
			bool                    passed   = stored_text( registry, "cm", "timer" ) ==
			                  "1 bottom 0 -0.10416669 splits=0 sum_of_best=1 gold_flash=0" &&
			              stored_text( registry, "fullgame", "timer" ) == "0 top_left 0.025 0.044" &&
			              stored_text( registry, "cm", "status" ) == "1 top_right -0.025 0.044" &&
			              stored_text( registry, "practice", "speed" ) == "1 bottom 0 -0.044" &&
			              stored_text( registry, "cm", "inputs" ).find( "hold=250" ) != std::string::npos &&
			              registry.name( layout_id_t::challenge_mode ) == "Bottom timer";

			if( first ) {
				passed = passed && std::strcmp( config.text( config.find( "hud.cm.timer" ) ), "" ) == 0 &&
				         std::strcmp( config.text( config.find( "hud_name.cm" ) ), "" ) == 0 &&
				         config.integer( config.find( "hud_inputs_hold" ) ) == hud::default_input_hold_ms &&
				         config.info( config.find( "hud.cm.timer" ) )->m_store == setting_store_t::state;
				passed = passed && config.save( );
			}
			else
				passed = passed && config.find( "hud.cm.timer" ) == invalid_setting &&
				         config.find( "hud_name.cm" ) == invalid_setting &&
				         config.find( "hud_inputs_hold" ) == invalid_setting &&
				         config.find( "hud_timer_x" ) == invalid_setting;
			hud.remove( );

			// the file, and the second start leaves it as it was.
			std::string text;
			passed = passed && read_file( folder.file( hud::layouts_file_name ), text ) &&
			         text.find( "\"name\": \"Bottom timer\"" ) != std::string::npos &&
			         text.find( "\"status\"" ) == std::string::npos && ( first || text == first_text );
			first_text = text;

			return passed;
		}

		// the per-mode config values from before hud_layouts.json move into the file at the first start and
		// leave the config; a second start changes nothing.
		bool test_layouts_migration( ) {
			using hud::layout_id_t;
			TempFolder folder{ "hud_layouts_migration" };
			write_file(
			    folder.file( config_file_name ),
			    "version = 2\nhud.cm.timer = \"1 bottom 0 -0.10416669 splits=0 sum_of_best=1 "
			    "gold_flash=0\"\nhud.cm.status = \"1 top_right -0.025 0.044\"\n"
			    "hud.practice.speed = \"1 bottom 0 -0.044\"\nhud_name.cm = \"Bottom timer\"\nhud_inputs_hold = 250\n" );
			std::string first_text;

			return layouts_moved( folder, true, first_text ) && layouts_moved( folder, false, first_text );
		}

		constexpr test_t tests[]{
		    { "layout_anchors", test_layout_anchors },
		    { "anchor_resize", test_anchor_resize },
		    { "default_anchors", test_default_anchors },
		    { "layout_choice", test_layout_choice },
		    { "layout_defaults", test_layout_defaults },
		    { "practice out of challenge mode shows no chamber timer", test_practice_out_of_challenge },
		    { "a coop session shows its mode's layout only", test_coop_modes },
		    { "single_layout_migration", test_single_layout_migration },
		    { "layouts_file", test_layouts_file },
		    { "layouts_migration", test_layouts_migration },
		    { "snap", test_snap },
		    { "registry_layout", test_registry_layout },
		};
	}

	const add_tests_t add{ tests };
}
