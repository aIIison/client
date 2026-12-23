#include "config.h"
#include "events.h"
#include "files.h"
#include "takeover/takeover.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

// a takeover in a made-up game: which run it plays, how it gets to the point, when the player has the controls, and
// what ends it.
namespace p2sr::tests {
	namespace {
		using ghost::demo_state_t;
		using takeover::Takeover;
		using takeover::takeover_view_t;

		// -- the run --

		constexpr const char* chamber{ "sp_a1_intro3" };

		// the run walks a unit a tick along x and passes the split zones of write_walk_set at 100 and 200.
		constexpr std::int32_t run_ticks{ 300 };

		// a broken one is nowhere at one of its ticks.
		std::string walked_run( const char* map, bool broken = false ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, run_ticks );

			for( std::int32_t tick = 0; tick <= run_ticks; ++tick ) {
				const bool  nowhere = broken && tick == 150;
				const float x = nowhere ? std::numeric_limits< float >::quiet_NaN( ) : static_cast< float >( tick );

				if( tick % 2 == 0 )
					add_server_packet( bytes, tick, static_cast< std::uint32_t >( 500 + tick ), { x, 0.0f, 0.0f } );

				add_tick_command( bytes, tick, 501 + tick );
			}

			add_frame( bytes, 7, run_ticks );
			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// -- the game --

		struct game_t {
			TempFolder   m_folder{ "takeover" };
			Events       m_events;
			Config       m_config;
			game_state_t m_state{ };

			// what the compared run's demo is.
			demo_state_t  m_demo_state{ demo_state_t::ready };
			std::string   m_demo{ m_folder.file( "run.dem" ) };
			std::uint32_t m_revision{ 1 };

			// what it can do.
			bool         m_cheats{ true };
			bool         m_hud{ true };
			bool         m_can_restart{ true };
			std::int64_t m_life{ };  // the player's m_lifeState: 0 is alive

			// what it was asked for.
			std::vector< std::string > m_commands;
			std::vector< std::string > m_toasts;
			std::int32_t               m_restarts{ };
			bool                       m_driven{ };
			vector_t                   m_player{ };
			vector_t                   m_view{ };
			takeover_view_t            m_shown{ };

			Takeover m_takeover;

			game_t( ) {
				copy_text( m_state.m_map, chamber );
				m_state.m_challenge_mode = true;
				write_file( m_demo, walked_run( chamber ) );
				write_walk_set( m_folder.path( ), chamber );
			}

			static game_t& of( void* context ) {
				return *static_cast< game_t* >( context );
			}

			// -- what the takeover asks --

			static bool set_source( void* context, std::int32_t, command_source_fn_t source, void* ) {
				of( context ).m_driven = source != nullptr;
				return true;
			}

			static bool teleport( void* context, std::int32_t, const vector_t* position, const vector_t*,
			                      const vector_t* ) {
				if( position )
					of( context ).m_player = *position;

				return true;
			}

			static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& ) {
				of( context ).m_player = position;
				return true;
			}

			static bool set_view( void* context, std::int32_t, const vector_t& angles ) {
				of( context ).m_view = angles;
				return true;
			}

			static bool run( void* context, const char* command ) {
				of( context ).m_commands.emplace_back( command );
				return true;
			}

			static player_state_t player( void* context, std::int32_t ) {
				player_state_t state{ };
				state.m_position = of( context ).m_player;
				state.m_known    = true;

				return state;
			}

			static bool cvar( void*, const char*, float& value ) {
				value = 0.5f;
				return true;
			}

			static demo_state_t run_demo( void* context, const char*, std::string& path, std::int32_t& ticks ) {
				path  = of( context ).m_demo;
				ticks = run_ticks;

				return of( context ).m_demo_state;
			}

			static bool field( void* context, std::int32_t, const char* name, std::int64_t& value ) {
				value = of( context ).m_life;
				return std::strcmp( name, "m_lifeState" ) == 0;
			}

			static bool cheats_on( void* context ) {
				return of( context ).m_cheats;
			}

			static bool can_cover( void* context ) {
				return of( context ).m_hud;
			}

			static bool restart( void* context ) {
				++of( context ).m_restarts;
				return of( context ).m_can_restart;
			}

			bool install( ) {
				takeover::takeover_sources_t sources{ };
				sources.m_events = &m_events;
				sources.m_config = &m_config;
				sources.m_state  = &m_state;

				sources.m_replay.m_context    = this;
				sources.m_replay.m_set_source = &set_source;
				sources.m_replay.m_teleport   = &teleport;
				sources.m_replay.m_place      = &place;
				sources.m_replay.m_set_view   = &set_view;
				sources.m_replay.m_run        = &run;
				sources.m_replay.m_field      = &field;

				sources.m_player          = &player;
				sources.m_timer_ticks     = []( void* ) { return -1; };
				sources.m_run_start_waits = []( void* ) { return false; };
				sources.m_cvar            = &cvar;
				sources.m_cheats_on       = &cheats_on;
				sources.m_can_cover       = &can_cover;

				sources.m_run_demo     = &run_demo;
				sources.m_run_revision = []( void* context ) { return of( context ).m_revision; };
				sources.m_user_data    = m_folder.path( );
				sources.m_game_root    = [] { return std::string{ }; };

				sources.m_restart = &restart;
				sources.m_show    = []( void* context, const takeover_view_t& view ) { of( context ).m_shown = view; };
				sources.m_changed = []( void* ) {};
				sources.m_toast   = []( void* context, const char* text ) {
                    of( context ).m_toasts.emplace_back( text );
				};

				if( !m_takeover.install( sources ) )
					return false;

				m_takeover.set_enabled( true );

				// a second of lead-in leaves enough of the short run to hurry through.
				return m_config.set_decimal( m_config.find( takeover::lead_in_setting ), 1.0 );
			}

			// -- what the game does --

			// two server ticks a frame, as in single player.
			void frame( ) {
				m_state.m_tick += 2;
				m_events.dispatch( frame_event_t{ 0, 2.0f / ticks_per_second, &m_state } );
			}

			void start_level( const char* map ) {
				copy_text( m_state.m_map, map );
				m_state.m_tick = 1000;
				m_player       = { };
				m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
			}

			// the demo is read on a thread of its own: frames until the chamber is to start, or something is said.
			bool wait_for_restart( ) {
				const std::int32_t before = m_restarts;

				for( int tries = 0; tries < 2000 && m_restarts == before && m_toasts.empty( ); ++tries ) {
					frame( );
					std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
				}

				return m_restarts != before;
			}

			// the run plays until the player has the controls; false when they never get them.
			bool play_to_handover( ) {
				for( int frames = 0; frames < run_ticks && m_driven; ++frames )
					frame( );

				return !m_driven && m_takeover.on( );
			}

			// the point's place in the list whose name ends so.
			bool pick( const char* name ) {
				const setting_choice_t* choices = m_takeover.points( ).choices( );

				for( std::size_t index = 0; choices[ index ].m_id; ++index ) {
					if( std::strstr( choices[ index ].m_label, name ) )
						return m_config.set_text( m_config.find( takeover::point_setting ), choices[ index ].m_id );
				}

				return false;
			}

			bool said( const char* text ) const {
				return m_toasts.size( ) == 1 && m_toasts[ 0 ].find( text ) != std::string::npos;
			}

			bool ran( const char* command ) const {
				return !m_commands.empty( ) && m_commands.back( ) == command;
			}
		};

		// the player is on the run and as far along it as the split.
		bool near( const vector_t& place, float x ) {
			return std::fabs( place.m_x - x ) <= 12.0f && place.m_y == 0.0f;
		}

		// -- the tests --

		// from the menu the run's points are read; the run hurries, covered, shows its lead-in and is the player's
		// at the point. the key then plays it again.
		bool test_point( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			// the menu is open: the points come.
			game.m_state.m_paused = true;

			for( int tries = 0; tries < 2000 && !game.pick( "Exit" ); ++tries ) {
				game.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
			}

			game.m_state.m_paused = false;
			game.m_takeover.press( );

			if( !game.wait_for_restart( ) || game.m_takeover.problem( ) )
				return false;

			// it hurries, covered.
			game.start_level( chamber );

			if( !game.m_driven || !game.m_shown.m_covered || game.m_shown.m_line || !game.ran( "host_timescale 10" ) ||
			    !game.m_takeover.plays( ) )
				return false;

			// then the lead-in, at the speed from before.
			while( game.m_driven && game.m_shown.m_covered )
				game.frame( );

			const std::int32_t left = game.m_shown.m_ticks;

			if( !game.ran( "host_timescale 0.5" ) || !game.m_shown.m_line || left < 60 || left > 80 ||
			    std::strcmp( game.m_shown.m_name, "Exit" ) != 0 )
				return false;

			game.frame( );

			if( game.m_shown.m_ticks != left - 2 )
				return false;

			// and the point.
			if( !game.play_to_handover( ) || !near( game.m_player, 200.0f ) || game.m_shown.m_line )
				return false;

			const vector_t handed_over = game.m_player;

			// the game moves the player from here on.
			game.m_player = { };
			game.frame( );

			if( game.m_player.m_x != 0.0f )
				return false;

			// once more.
			game.m_takeover.press( );
			game.start_level( chamber );

			return game.m_restarts == 2 && game.play_to_handover( ) && game.m_player.m_x == handed_over.m_x;
		}

		// with Your point the run plays in view until the key; a retry comes back to that moment by itself.
		bool test_own_point( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.press( );

			if( !game.wait_for_restart( ) )
				return false;

			game.start_level( chamber );

			for( int frames = 0; frames < 90; ++frames )
				game.frame( );

			// no countdown, and nothing in a hurry.
			if( !game.m_driven || !game.m_shown.m_line || game.m_shown.m_ticks != no_time || !game.m_commands.empty( ) )
				return false;

			game.m_takeover.press( );
			game.frame( );
			const vector_t taken = game.m_player;

			if( game.m_driven || taken.m_x < 150.0f )
				return false;

			// the retry.
			game.m_takeover.press( );
			game.start_level( chamber );

			if( !game.play_to_handover( ) || game.m_player.m_x != taken.m_x )
				return false;

			// the next one picks a new moment; without it, the run ends.
			game.m_takeover.stop( );
			game.m_takeover.start( );

			if( !game.wait_for_restart( ) )
				return false;

			game.start_level( chamber );

			for( int frames = 0; frames < run_ticks; ++frames )
				game.frame( );

			return !game.m_takeover.on( ) && !game.m_driven && game.said( "The run is over" );
		}

		// the button, another map and leaving Practice each give the controls and the game's speed back.
		// it says why where the player didn't end it themselves.
		bool ends( void ( *end )( game_t& game ), const char* why = nullptr ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( chamber );
			game.frame( );

			if( !game.m_driven || !game.m_shown.m_covered )
				return false;

			end( game );

			if( why ? !game.said( why ) : !game.m_toasts.empty( ) )
				return false;

			return !game.m_takeover.on( ) && !game.m_driven && !game.m_shown.m_covered &&
			       game.ran( "host_timescale 0.5" );
		}

		bool test_ends( ) {
			return ends( []( game_t& game ) { game.m_takeover.stop( ); } ) &&
			       ends( []( game_t& game ) { game.m_takeover.set_enabled( false ); } ) &&
			       ends( []( game_t& game ) { game.start_level( "sp_a1_intro4" ); } );
		}

		void start_out_of_challenge_mode( game_t& game ) {
			game.m_state.m_challenge_mode = false;
			game.start_level( chamber );

			for( int frames = 0; frames < 15; ++frames )
				game.frame( );
		}

		void watch_demo( game_t& game ) {
			game.m_state.m_demo_playback = true;
			game.start_level( chamber );
		}

		void die( game_t& game ) {
			game.m_life = 1;
			game.frame( );
		}

		// the same map as something else than a live challenge mode level, and a death on the way.
		bool test_ends_by_itself( ) {
			return ends( &start_out_of_challenge_mode, "challenge mode" ) && ends( &watch_demo ) &&
			       ends( &die, "You died" );
		}

		// a map command may set challenge mode a moment after the level started.
		bool test_late_challenge_mode( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.m_state.m_challenge_mode = false;
			game.start_level( chamber );
			game.frame( );
			game.m_state.m_challenge_mode = true;

			return game.play_to_handover( );
		}

		// nobody sees the run hurry: without the cover or the cheats it plays in view, also when the HUD goes off
		// on the way.
		bool test_uncovered( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_hud = false;
			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( chamber );

			if( !game.m_driven || !game.m_shown.m_line || !game.m_commands.empty( ) )
				return false;

			game.m_hud    = true;
			game.m_cheats = false;
			game.start_level( chamber );

			if( !game.m_shown.m_line || !game.m_commands.empty( ) )
				return false;

			game.m_cheats = true;
			game.start_level( chamber );

			if( !game.m_shown.m_covered )
				return false;

			game.m_hud = false;
			game.frame( );

			return game.m_shown.m_line && !game.m_shown.m_covered && game.ran( "host_timescale 0.5" ) &&
			       game.play_to_handover( );
		}

		// a chamber that can't restart ends it, and says so.
		bool test_no_restart( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_can_restart = false;
			game.m_takeover.start( );

			return game.wait_for_restart( ) && !game.m_takeover.on( ) && game.said( "couldn't restart" );
		}

		// a run that can't be played says why, and nothing restarts.
		bool refuses( const char* why, void ( *change )( game_t& game ) ) {
			game_t game;

			if( !game.install( ) )
				return false;

			change( game );
			game.m_takeover.press( );

			const bool refused = !game.wait_for_restart( ) && !game.m_takeover.on( ) && game.said( why ) &&
			                     game.m_takeover.problem( );

			if( !refused )
				std::printf( "    not refused with \"%s\"\n", why );

			return refused;
		}

		bool test_problems( ) {
			return refuses( "single player chambers", []( game_t& game ) { game.m_state.m_challenge_mode = false; } ) &&
			       refuses( "has no demo", []( game_t& game ) { game.m_demo_state = demo_state_t::no_demo; } ) &&
			       refuses( "downloading", []( game_t& game ) { game.m_demo_state = demo_state_t::downloading; } ) &&
			       refuses( "single player chambers", []( game_t& game ) { game.m_state.m_demo_playback = true; } ) &&
			       refuses( "is broken",
			                []( game_t& game ) { write_file( game.m_demo, walked_run( chamber, true ) ); } ) &&
			       refuses( "can't be read", []( game_t& game ) { write_file( game.m_demo, "not a demo" ); } ) &&
			       refuses( "another map",
			                []( game_t& game ) { write_file( game.m_demo, walked_run( "sp_a1_intro4" ) ); } );
		}

		// a downloaded demo is found once the boards say something changed.
		bool test_download( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_demo_state = demo_state_t::downloading;
			game.m_takeover.press( );

			if( game.wait_for_restart( ) )
				return false;

			game.m_toasts.clear( );
			game.m_demo_state = demo_state_t::ready;
			++game.m_revision;
			game.m_takeover.press( );

			return game.wait_for_restart( );
		}

		constexpr test_t tests[]{
		    { "takeover at a point", test_point },
		    { "takeover at your point", test_own_point },
		    { "takeover ends", test_ends },
		    { "takeover ends by itself", test_ends_by_itself },
		    { "takeover late challenge mode", test_late_challenge_mode },
		    { "takeover uncovered", test_uncovered },
		    { "takeover without a restart", test_no_restart },
		    { "takeover problems", test_problems },
		    { "takeover after a download", test_download },
		};
	}

	test_table_t takeover_tests( ) noexcept {
		return make_table( tests );
	}
}
