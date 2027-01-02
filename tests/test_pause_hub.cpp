#include "events.h"
#include "fake_game/test_client.h"
#include "menus/pause_screen.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <string>

// what the pause menu offers by session: where Select chamber picks, and Go to hub, when it can act, and its question.
namespace p2sr::tests {
	namespace {
		using coop_lobby::coop_progress_t;

		game_state_t coop_state( const char* map, coop_role_t role ) {
			game_state_t state{ };
			copy_text( state.m_map, map );
			state.m_coop_role = role;

			return state;
		}

		// in Practice the next chamber is picked on the Practice screen, unless a partner is here.
		bool test_picker( ) {
			using pause::picker_for;
			using pause::picker_t;

			const game_state_t single   = coop_state( "sp_a2_bts6", coop_role_t::none );
			const game_state_t workshop = coop_state( "workshop/123456789/my_map", coop_role_t::none );
			const game_state_t host     = coop_state( "mp_coop_doors", coop_role_t::host );
			const game_state_t guest    = coop_state( "mp_coop_doors", coop_role_t::guest );

			game_state_t solo  = host;
			solo.m_splitscreen = true;

			const bool practice = picker_for( solo, true ) == picker_t::practice &&
			                      picker_for( single, true ) == picker_t::practice;
			const bool run = picker_for( solo, false ) == picker_t::list &&
			                 picker_for( single, false ) == picker_t::list;
			const bool online = picker_for( host, true ) == picker_t::list &&
			                    picker_for( guest, true ) == picker_t::list;
			const bool page = picker_for( workshop, false ) == picker_t::workshop &&
			                  picker_for( workshop, true ) == picker_t::workshop;

			return practice && run && online && page;
		}

		// both players have it in every coop map of the game's but the hubs, out of challenge mode.
		bool test_hub_offered( ) {
			struct place_t {
				const char* m_map;
				coop_role_t m_role;
				bool        m_shown;
			};

			constexpr place_t places[]{
			    { "mp_coop_doors", coop_role_t::host, true },
			    { "mp_coop_doors", coop_role_t::guest, true },
			    { "mp_coop_start", coop_role_t::host, true },
			    { "mp_coop_credits", coop_role_t::guest, true },
			    { "mp_coop_lobby_3", coop_role_t::host, false },
			    { "mp_coop_lobby_2", coop_role_t::guest, false },
			    { "workshop/1234567890/for_two", coop_role_t::host, false },
			    { "sp_a1_intro2", coop_role_t::none, false },
			    { "", coop_role_t::host, false },
			};

			checks_t all;

			for( const place_t& place : places ) {
				const bool right = pause::hub_offered( coop_state( place.m_map, place.m_role ) ) == place.m_shown;
				if( !right )
					std::printf( "  wrong in \"%s\"\n", place.m_map );

				all( right );
			}

			// not in challenge mode, nor in a demo of a coop level.
			game_state_t challenge     = coop_state( "mp_coop_doors", coop_role_t::host );
			challenge.m_challenge_mode = true;
			all( !pause::hub_offered( challenge ) );

			game_state_t demo    = coop_state( "mp_coop_doors", coop_role_t::host );
			demo.m_demo_playback = true;
			all( !pause::hub_offered( demo ) );

			return all.m_passed;
		}

		// only the Calibration Course asks for progress, and not in split screen.
		bool test_hub_open( ) {
			const game_state_t course = coop_state( "mp_coop_doors", coop_role_t::host );
			game_state_t       start  = coop_state( "mp_coop_start", coop_role_t::host );
			checks_t           all;

			all( pause::hub_open( course, coop_progress_t::cleared ) );
			all( pause::hub_open( start, coop_progress_t::kept ) );
			all( !pause::hub_open( start, coop_progress_t::cleared ) );
			all( !pause::hub_open( start, coop_progress_t::unknown ) );

			start.m_splitscreen = true;
			all( pause::hub_open( start, coop_progress_t::cleared ) );

			return all.m_passed;
		}

		struct hub_rig_t {
			TestClient          m_client;
			Ui&                 m_ui{ m_client.ui( ) };
			Events&             m_events{ m_client.events( ) };
			game_state_t&       m_state{ m_client.game( ).m_state };
			std::int32_t        m_trips{ };  // how often both were sent to the hub
			pause::PauseScreen& m_screen{ m_client.get< pause::PauseScreen >( ) };

			~hub_rig_t( ) {
				m_screen.remove( );
			}

			bool open( const char* map ) {
				m_state = coop_state( map, coop_role_t::guest );

				pause::pause_actions_t actions{ };
				actions.m_context   = this;
				actions.m_go_to_hub = &go_to_hub;
				actions.m_progress  = &no_progress;

				pause::PauseScreen::sources_t sources{ };
				sources.m_ui      = &m_ui;
				sources.m_events  = &m_events;
				sources.m_state   = &m_state;
				sources.m_actions = actions;

				m_screen.switch_to( true );
				return m_screen.install( sources ) && m_screen.open( );
			}

			static bool go_to_hub( void* context ) {
				++static_cast< hub_rig_t* >( context )->m_trips;
				return true;
			}

			static coop_progress_t no_progress( void* ) {
				return coop_progress_t::cleared;
			}
		};

		// it always asks, with or without a run: Escape or another entry drops the question, a second press goes.
		bool test_hub_asks( ) {
			hub_rig_t rig;
			if( !rig.open( "mp_coop_doors" ) )
				return false;

			pause::PauseScreen& screen = rig.m_screen;
			checks_t            all;

			// it is right below Select chamber.
			for( int step = 0; step < 3; ++step )
				screen.key( ui_key::down );

			all( screen.focus( ) == pause::entry_t::go_to_hub );
			all( text_is( screen.bottom_line( ), "You both leave for the hub" ) );

			// the first press asks, and Escape takes it back.
			screen.key( ui_key::enter );
			all( screen.confirming( ) == pause::entry_t::go_to_hub );
			all( text_is( screen.bottom_line( ), "Both go to the hub? What you did here is lost. Press it again to confirm" ) );

			screen.key( ui_key::escape );
			all( screen.showing( ) && screen.confirming( ) == pause::entry_t::count );

			// so does another entry.
			screen.key( ui_key::enter );
			screen.key( ui_key::up );
			all( screen.confirming( ) == pause::entry_t::count && rig.m_trips == 0 );

			// two presses go.
			screen.activate( pause::entry_t::go_to_hub );
			screen.activate( pause::entry_t::go_to_hub );
			all( !screen.showing( ) && rig.m_trips == 1 );

			screen.remove( );
			return all.m_passed;
		}

		// greyed in the Calibration Course of a player without progress; in the hub it is passed over.
		bool test_hub_cant_act( ) {
			checks_t all;

			hub_rig_t start;
			all( start.open( "mp_coop_start" ) );
			start.m_screen.activate( pause::entry_t::go_to_hub );
			start.m_screen.activate( pause::entry_t::go_to_hub );
			all( start.m_screen.showing( ) && start.m_screen.confirming( ) == pause::entry_t::count );
			all( text_is( start.m_screen.bottom_line( ), "Finish the Calibration Course first" ) && start.m_trips == 0 );
			start.m_screen.remove( );

			hub_rig_t hub;
			all( hub.open( "mp_coop_lobby_3" ) );

			for( int step = 0; step < 3; ++step )
				hub.m_screen.key( ui_key::down );

			all( hub.m_screen.focus( ) == pause::entry_t::settings );
			hub.m_screen.activate( pause::entry_t::go_to_hub );
			hub.m_screen.activate( pause::entry_t::go_to_hub );
			all( hub.m_screen.focus( ) == pause::entry_t::settings && hub.m_trips == 0 );
			hub.m_screen.remove( );

			return all.m_passed;
		}

		constexpr test_t tests[]{
		    { "pause select chamber by session", test_picker },
		    { "pause hub offered", test_hub_offered },
		    { "pause hub open", test_hub_open },
		    { "pause hub asks first", test_hub_asks },
		    { "pause hub can't act", test_hub_cant_act },
		};
	}

	const add_tests_t add{ tests };
}
