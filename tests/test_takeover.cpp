#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "clock.h"
#include "config.h"
#include "events.h"
#include "fake_cvars.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "hud/hud.h"
#include "leaderboard.h"
#include "practice/practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "report_test_support.h"
#include "run/restart.h"
#include "run/timer.h"
#include "server/entities.h"
#include "shown.h"
#include "takeover/takeover.h"
#include "takeover/takeover_hud.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"

#include <algorithm>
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
		using recorded_partner::RecordedPartner;
		using takeover::Takeover;
		using takeover::takeover_view_t;

		// -- the run --

		constexpr const char* chamber{ "sp_a1_intro3" };
		constexpr const char* next_chamber{ "sp_a1_intro4" };
		constexpr const char* coop_chamber{ "mp_coop_doors" };

		// the run walks a unit a tick along x and passes the split zones of write_walk_set at 100 and 200.
		constexpr std::int32_t run_ticks{ 300 };

		// a broken one is nowhere at one of its ticks.
		std::string walked_run( const char* map, bool broken = false ) {
			std::vector< std::uint8_t > bytes = demo_bytes( map, run_ticks );

			for( std::int32_t tick = 0; tick <= run_ticks; ++tick ) {
				const bool  nowhere = broken && tick == 150;
				const float x       = nowhere ? ( std::numeric_limits< float >::quiet_NaN )( ) : static_cast< float >( tick );

				if( tick % 2 == 0 )
					add_server_packet( bytes, tick, static_cast< std::uint32_t >( 500 + tick ), { x, 0.0f, 0.0f } );

				add_tick_command( bytes, tick, 501 + tick );
			}

			add_frame( bytes, sdk::dem_stop, run_ticks );
			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// -- what nothing says from outside --

		bool takeover::TakeoverHud::* g_line{ };
		bool takeover::TakeoverHud::* g_covered{ };
		std::int32_t takeover::TakeoverHud::* g_ticks{ };
		std::int32_t takeover::TakeoverHud::* g_tries{ };
		std::int32_t takeover::TakeoverHud::* g_best_gap{ };
		bool timer::Timer::* g_record_only{ };
		bool practice::Savestates::* g_in_this_game{ };
		char ( RecordedPartner::*g_partner_map )[ max_map_name ]{ };
		robot_t RecordedPartner::* g_partner_robot{ };
	}

	template struct private_member_t< g_line, &takeover::TakeoverHud::m_line >;
	template struct private_member_t< g_covered, &takeover::TakeoverHud::m_covered >;
	template struct private_member_t< g_ticks, &takeover::TakeoverHud::m_ticks >;
	template struct private_member_t< g_tries, &takeover::TakeoverHud::m_tries >;
	template struct private_member_t< g_best_gap, &takeover::TakeoverHud::m_best_gap >;
	template struct private_member_t< g_record_only, &timer::Timer::m_record_only >;
	template struct private_member_t< g_in_this_game, &practice::Savestates::m_in_this_game >;
	template struct private_member_t< g_partner_map, &RecordedPartner::m_map >;
	template struct private_member_t< g_partner_robot, &RecordedPartner::m_robot >;

	namespace {
		// -- the boards --

		// the demos of the chamber's run, of a later one there, of the next chamber's, and of both halves of a coop run.
		constexpr std::int64_t own_demo{ 1 };
		constexpr std::int64_t later_demo{ 2 };
		constexpr std::int64_t next_demo{ 3 };
		constexpr std::int64_t blue_demo{ 4 };
		constexpr std::int64_t orange_demo{ 5 };

		// what isn't in their cache can't be had.
		os::http_response_t no_network( void*, const os::http_request_t& ) {
			return { };
		}

		// -- the game --

		struct game_t {
			TempFolder    m_folder{ "takeover" };
			TestClient    m_client;
			FakeDisplay   m_display{ m_client.client( ) };
			FakeGame&     m_game{ m_client.game( ) };
			game_state_t& m_state{ m_game.m_state };
			Events&       m_events{ m_client.events( ) };
			Rush&         m_rush{ m_client.client( ).game( ).rush( ) };
			Takeover&     m_takeover{ m_client.get< Takeover >( ) };

			// where it is played, and the player's own robot.
			const char*  m_chamber{ chamber };
			std::int32_t m_slot{ };

			// what it can do.
			bool         m_memory{ true };         // a savestate fits
			bool         m_loads{ true };          // and loads again
			std::int32_t m_savestate_frames{ 4 };  // how long one takes; the game has it by the next frame
			float        m_lead_in{ 1.0f };        // a second leaves enough of the short run to hurry through
			std::int32_t m_hurried_ticks{ 2 };     // the ticks of a frame at ten times the speed

			// the variables its speed is made of.
			sdk::ConVar m_cheats{ fake_variable( "sv_cheats", 1.0f, 0 ) };
			sdk::ConVar m_timescale{ fake_variable( "host_timescale", 1.0f, 0 ) };
			sdk::ConVar m_framerate{ fake_variable( "host_framerate", 0.0f, 0 ) };

			std::vector< std::string > m_toasts;

			// the savestate, and how many were made and loaded.
			struct kept_t {
				std::int32_t m_tick{ };
				vector_t     m_player{ };
				vector_t     m_other{ };
				std::int64_t m_damage{ };
			};
			kept_t       m_kept{ };
			std::int32_t m_waited{ };  // the frames since the one asked for
			std::int32_t m_made{ };
			std::int32_t m_loaded{ };

			game_t( ) {
				m_client.ui( ).tell_toasts( &take_toast, this );

				enter( chamber );
				allow_cheats( true );
				m_rush.connect( { &m_timescale, &m_framerate, &m_cheats } );

				for( std::int32_t slot = 0; slot < 2; ++slot ) {
					m_game.m_players[ slot ].m_known = true;
					field( slot, "m_takedamage" )    = sdk::DAMAGE_YES;
				}

				live( sdk::LIFE_ALIVE );
			}

			static void take_toast( void* context, const char* text ) {
				static_cast< game_t* >( context )->m_toasts.emplace_back( text );
			}

			// its demos are in the boards' cache, and every part of the client that it needs is in.
			bool install( ) {
				m_client.set_user_data( m_folder.path( ) );
				m_client.get< practice::Savestates >( ).*g_in_this_game = m_game.m_has_savestates;
				m_client.get< Leaderboard >( ).set_transport( &no_network, nullptr );

				for( const std::int64_t demo : { own_demo, later_demo } )
					put_demo( demo, walked_run( chamber ) );

				for( const std::int64_t demo : { blue_demo, orange_demo } )
					put_demo( demo, walked_run( coop_chamber ) );

				put_demo( next_demo, walked_run( next_chamber ) );
				write_walk_set( m_folder.path( ), chamber );
				write_walk_set( m_folder.path( ), coop_chamber );

				if( !m_client.start< Leaderboard, boards::Boards, timer::Timer, practice::Practice, restart::Restart,
				                     hud::Hud, takeover::TakeoverHud, Takeover >( ) )
					return false;

				m_client.client( ).apply_mode( run_mode_t::practice );
				put_board( chamber, own_demo );
				put_board( next_chamber, next_demo );
				put_board( coop_chamber, blue_demo, orange_demo );

				Config& config = m_client.config( );
				return config.set_decimal( config.find( takeover::lead_in_setting ), m_lead_in ) && wait_for_demos( );
			}

			// -- the run --

			void put_demo( std::int64_t demo, const std::string& bytes ) {
				put_file( m_folder.file( "cache/demos/board_" ) + std::to_string( demo ) + ".dem", bytes );
			}

			// the chamber's world record has these demos: one, or blue's and orange's. 0 is none.
			void put_board( const char* map, std::int64_t demo, std::int64_t orange = 0 ) {
				leaderboard::board_entry_t run{ };
				run.m_score                  = run_ticks * 100 / 60;
				run.m_rank                   = 1;
				run.m_runner_count           = orange ? 2 : 1;
				run.m_roles                  = orange != 0;
				run.m_runners[ 0 ].m_demo_id = demo;
				run.m_runners[ 1 ].m_demo_id = orange;

				m_client.get< boards::Boards >( ).set_board( map, { run }, board_status_t::ok,
				                                             leaderboard::source_t::new_boards, unix_time( ) );
			}

			bool demo_there( robot_t robot ) {
				char path[ max_store_path ]{ };

				return m_client.get< boards::Boards >( ).partner_demo( m_chamber, timer::comparison_t::world_record, robot, path,
				                                                       sizeof( path ), nullptr ) ==
				       boards::run_status_t::ready;
			}

			// until the boards have the chamber's from their cache.
			bool wait_for_demos( ) {
				const bool coop = m_chamber == coop_chamber;
				bool       there{ };

				for( int tries = 0; tries < 2000 && !there; ++tries ) {
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
					m_client.get< boards::Boards >( ).poll( );

					// both are asked for, so they are read side by side.
					const bool blue   = demo_there( coop ? robot_t::blue : robot_t::none );
					const bool orange = !coop || demo_there( robot_t::orange );
					there             = blue && orange;
				}

				return there;
			}

			// -- what the takeover finds --

			void enter( const char* map ) {
				m_chamber = map;
				m_game.enter( map );
				m_state.m_challenge_mode = true;
			}

			// without these variables the client leaves the cheats alone.
			void allow_cheats( bool allowed ) {
				m_game.m_variables.clear( );

				if( allowed )
					m_game.m_variables = { { "sv_cheats", "1" }, { "host_timescale", "1" } };
			}

			bool show_hud( bool shows ) {
				return m_client.client( ).set_feature( hud::Hud::which( ), shows ? 1 : 0 );
			}

			std::int64_t& field( std::int32_t slot, const char* name ) {
				return m_game.m_fields[ { slot + 1, name } ];
			}

			// how alive both players are.
			void live( std::int64_t life ) {
				field( 0, "m_lifeState" ) = life;
				field( 1, "m_lifeState" ) = life;
			}

			std::int64_t& damage( ) {
				return field( m_slot, "m_takedamage" );
			}

			vector_t& player( ) {
				return m_game.m_players[ m_slot ].m_position;
			}

			vector_t& other( ) {
				return m_game.m_players[ 1 - m_slot ].m_position;
			}

			// -- what it does --

			bool driven( ) const {
				return m_game.m_drivers[ m_slot ] != nullptr;
			}

			bool other_driven( ) const {
				return m_game.m_drivers[ 1 - m_slot ] != nullptr;
			}

			bool rushes( ) const {
				return m_rush.goes( rush_t::takeover );
			}

			// the splits compare with its run.
			bool compares( ) const {
				return m_client.get< timer::Timer >( ).*g_record_only;
			}

			std::int32_t run_start( ) {
				return m_client.client( ).game( ).run_start( );
			}

			// how often the console ran that line.
			std::int32_t ran( const char* command ) const {
				const auto& lines = m_game.m_commands;
				return static_cast< std::int32_t >( std::count( lines.begin( ), lines.end( ), command ) );
			}

			// how often it was to start the chamber again.
			std::int32_t restarts( ) const {
				return ran( "restart_level" ) + ran( "mp_restart_level" );
			}

			// a retry goes on from a savestate.
			bool keeps( ) const {
				return states_of( m_takeover )[ "takeover" ].find( "retry_kept=on" ) != std::string::npos;
			}

			takeover_view_t shown_now( ) const {
				const auto&     hud = m_client.get< takeover::TakeoverHud >( );
				takeover_view_t view{ };
				view.m_line     = hud.*g_line;
				view.m_covered  = hud.*g_covered;
				view.m_ticks    = hud.*g_ticks;
				view.m_tries    = hud.*g_tries;
				view.m_best_gap = hud.*g_best_gap;

				return view;
			}

			bool names( const char* point ) const {
				return shown( "takeover", "name" ) == point;
			}

			// -- what the game does --

			void make_savestate( savestate_done_t& done ) {
				m_kept        = { m_state.m_tick, player( ), other( ), damage( ) };
				done.m_worked = m_memory;
				done.m_error  = m_memory ? "" : "no memory";
				m_made += m_memory ? 1 : 0;
			}

			void load_savestate( savestate_done_t& done ) {
				done.m_worked = keeps( ) && m_loads;
				done.m_error  = done.m_worked ? "" : "it is gone";

				if( !done.m_worked )
					return;

				m_state.m_tick = m_kept.m_tick;
				player( )      = m_kept.m_player;
				other( )       = m_kept.m_other;
				damage( )      = m_kept.m_damage;
				++m_loaded;
			}

			// a savestate runs at the start of a frame.
			void run_savestate( ) {
				if( !m_game.m_savestate || ++m_waited < m_savestate_frames )
					return;

				const FakeGame::savestate_request_t asked = *m_game.m_savestate;
				m_game.m_savestate.reset( );
				m_waited = 0;

				savestate_done_t done{ };
				done.m_op   = asked.m_op;
				done.m_slot = asked.m_slot;

				if( asked.m_op == savestate_op_t::load )
					load_savestate( done );
				else
					make_savestate( done );

				asked.m_done( asked.m_context, done );
			}

			// two server ticks a frame, as in single player, or as many as a hurried one takes.
			void frame( ) {
				run_savestate( );

				m_state.m_tick += rushes( ) && !m_game.m_run_waits ? m_hurried_ticks : 2;
				m_events.dispatch( frame_event_t{ 0, 2.0f / ticks_per_second, &m_state } );
			}

			void start_level( const char* map ) {
				copy_text( m_state.m_map, map );
				m_state.m_tick = 1000;
				player( )      = { };
				m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
			}

			void start_level( ) {
				start_level( m_chamber );
			}

			void end_level( ) {
				m_events.dispatch( level_end_event_t{ m_chamber, m_state.m_tick } );
			}

			void restart_level( ) {
				end_level( );
				start_level( );
			}

			// -- a takeover --

			// the demo is read on a thread of its own: frames until the chamber is to start, or something is said.
			bool wait_for_restart( ) {
				const std::int32_t before = restarts( );

				for( int tries = 0; tries < 2000 && restarts( ) == before && m_toasts.empty( ); ++tries ) {
					frame( );
					std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
				}

				return restarts( ) != before;
			}

			// up to the Exit split and the handover, in a game with savestates.
			bool take_over_with_savestates( ) {
				m_game.m_has_savestates = true;

				if( !install( ) )
					return false;

				m_takeover.start( );

				if( !wait_for_restart( ) || !pick( "Exit" ) )
					return false;

				start_level( );
				return play_to_handover( );
			}

			// the Take over key again, and the frames until the lead-in is back.
			bool retry( ) {
				const std::int32_t before = m_loaded;
				m_takeover.press( );

				for( int frames = 0; frames < 6 && m_loaded == before; ++frames )
					frame( );

				return m_loaded == before + 1 && driven( );
			}

			// the run plays until the player has the controls; false when they never get them.
			bool play_to_handover( ) {
				for( int frames = 0; frames < run_ticks && driven( ); ++frames )
					frame( );

				return !driven( ) && m_takeover.running( );
			}

			// the point whose name this is.
			bool pick( const char* name ) {
				for( const takeover::run_point_t& point : m_takeover.timeline( ).m_points ) {
					if( std::strcmp( point.m_name, name ) != 0 )
						continue;

					m_takeover.set_point( point.m_ticks );
					return true;
				}

				return false;
			}

			// the Practice screen shows that chamber: frames until its run is read.
			bool look_ahead( const char* map ) {
				m_takeover.look_ahead( map, { } );

				for( int tries = 0; tries < 2000 && m_takeover.run_problem( ); ++tries ) {
					frame( );
					std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
				}

				return !m_takeover.run_problem( );
			}

			bool said( const char* text ) const {
				return m_toasts.size( ) == 1 && m_toasts[ 0 ].find( text ) != std::string::npos;
			}
		};

		// the player is on the run and as far along it as the split.
		bool close_to( const vector_t& place, float x ) {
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

			if( !game.wait_for_restart( ) || game.m_takeover.run_problem( ) )
				return false;

			// it hurries, covered.
			game.start_level( );

			if( !game.driven( ) || !game.shown_now( ).m_covered || game.shown_now( ).m_line || !game.rushes( ) ||
			    !game.m_takeover.plays( ) )
				return false;

			// then the lead-in, at the game's own speed.
			while( game.driven( ) && game.shown_now( ).m_covered )
				game.frame( );

			const std::int32_t left = game.shown_now( ).m_ticks;

			if( game.rushes( ) || !game.shown_now( ).m_line || left < 60 || left > 63 ||
			    !game.names( "Exit" ) )
				return false;

			game.frame( );

			if( game.shown_now( ).m_ticks != left - 2 )
				return false;

			// and the point.
			if( !game.play_to_handover( ) || !close_to( game.player( ), 200.0f ) || game.shown_now( ).m_line )
				return false;

			const vector_t handed_over = game.player( );

			// the game moves the player from here on.
			game.player( ) = { };
			game.frame( );

			if( game.player( ).m_x != 0.0f )
				return false;

			// once more.
			game.m_takeover.press( );
			game.start_level( );

			return game.restarts( ) == 2 && game.play_to_handover( ) && game.player( ).m_x == handed_over.m_x;
		}

		// at 0 the run plays in view until the key; a retry comes back to that moment by itself, and so does the next
		// takeover here.
		bool test_own_point( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.press( );

			if( !game.wait_for_restart( ) )
				return false;

			game.m_takeover.set_point( 0 );
			game.start_level( );

			for( int frames = 0; frames < 90; ++frames )
				game.frame( );

			// no countdown, and nothing in a hurry.
			if( !game.driven( ) || !game.shown_now( ).m_line || game.shown_now( ).m_ticks != no_time || game.rushes( ) )
				return false;

			game.m_takeover.press( );
			game.frame( );
			const vector_t taken = game.player( );

			if( game.driven( ) || taken.m_x < 150.0f )
				return false;

			// the retry.
			game.m_takeover.press( );
			game.start_level( );

			if( !game.play_to_handover( ) || game.player( ).m_x != taken.m_x )
				return false;

			// the timeline has it now. back at 0 nobody presses the key, and the run ends.
			if( std::abs( static_cast< float >( game.m_takeover.point( ) ) - taken.m_x ) > 2.0f )
				return false;

			game.m_takeover.set_point( 0 );
			game.restart_level( );

			for( int frames = 0; frames < run_ticks; ++frames )
				game.frame( );

			return !game.m_takeover.running( ) && !game.driven( ) && game.said( "The run is over" );
		}

		// a takeover starts at any tick: in the run's middle until one is picked, and never later than half a second
		// before its end. one picked here is kept while another map is looked at, and isn't that map's.
		bool test_any_tick( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) )
				return false;

			takeover::Takeover& takeover = game.m_takeover;
			const std::int32_t  latest   = run_ticks - takeover::end_ticks;
			const bool          middle   = takeover.point( ) == latest / 2;

			// every tick is kept as it is.
			bool kept = true;

			for( std::int32_t ticks = 0; ticks <= latest; ++ticks ) {
				takeover.set_point( ticks );
				kept = kept && takeover.point( ) == ticks;
			}

			takeover.set_point( run_ticks );
			const bool last = takeover.point( ) == latest;

			// at one where nothing happens.
			takeover.set_point( 137 );
			game.start_level( );
			const bool named  = game.names( "Your point" );
			const bool played = game.play_to_handover( ) && close_to( game.player( ), 137.0f );

			// another map has its own, here none at all.
			game.m_client.config( ).set_text( game.m_client.config( ).find( takeover::point_map_setting ), "sp_a1_intro2" );
			const bool elsewhere = takeover.point( ) == latest / 2;

			if( !middle || !kept || !last || !named || !played || !elsewhere )
				std::printf( "    any tick: middle %d kept %d last %d named %d played %d elsewhere %d\n", middle, kept, last,
				             named, played, elsewhere );

			return middle && kept && last && named && played && elsewhere;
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

			game.start_level( );
			game.frame( );

			if( !game.driven( ) || !game.shown_now( ).m_covered || !game.compares( ) )
				return false;

			end( game );

			if( why ? !game.said( why ) : !game.m_toasts.empty( ) )
				return false;

			return !game.m_takeover.running( ) && !game.driven( ) && !game.shown_now( ).m_covered && !game.compares( ) &&
			       !game.rushes( );
		}

		bool test_ends( ) {
			return ends( []( game_t& game ) { game.m_takeover.stop( ); } ) &&
			       ends( []( game_t& game ) { game.m_client.client( ).apply_mode( run_mode_t::run ); } ) &&
			       ends( []( game_t& game ) { game.start_level( next_chamber ); } );
		}

		void start_out_of_challenge_mode( game_t& game ) {
			game.m_state.m_challenge_mode = false;
			game.start_level( );

			for( int frames = 0; frames < 15; ++frames )
				game.frame( );
		}

		void watch_demo( game_t& game ) {
			game.m_state.m_demo_playback = true;
			game.start_level( );
		}

		void die( game_t& game ) {
			game.live( sdk::LIFE_DYING );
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
			game.start_level( );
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

			game.show_hud( false );
			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( );

			if( !game.driven( ) || !game.shown_now( ).m_line || game.rushes( ) )
				return false;

			game.show_hud( true );
			game.allow_cheats( false );
			game.start_level( );

			if( !game.shown_now( ).m_line || game.rushes( ) )
				return false;

			game.allow_cheats( true );
			game.start_level( );

			if( !game.shown_now( ).m_covered )
				return false;

			game.show_hud( false );
			game.frame( );

			return game.shown_now( ).m_line && !game.shown_now( ).m_covered && !game.rushes( ) && game.play_to_handover( );
		}

		// a chamber that can't restart ends it, and says so.
		bool test_no_restart( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_game.m_takes_commands = false;
			game.m_takeover.start( );

			return !game.wait_for_restart( ) && !game.m_takeover.running( ) && game.said( "couldn't restart" );
		}

		// a retry goes on from the lead-in, which is kept once, covered, and lands on the same tick and place.
		bool test_retries( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) || game.m_made != 1 || !game.keeps( ) )
				return false;

			const vector_t     place = game.player( );
			const std::int32_t tick  = game.m_state.m_tick;

			for( std::int32_t tries = 1; tries <= 50; ++tries ) {
				// the player goes somewhere else.
				game.player( ) = { };
				game.frame( );

				// nothing hurts them while the run plays.
				if( !game.retry( ) || game.shown_now( ).m_covered || game.shown_now( ).m_tries != tries || game.damage( ) != sdk::DAMAGE_NO )
					return false;

				if( !game.play_to_handover( ) || game.m_state.m_tick != tick || game.player( ).m_x != place.m_x )
					return false;

				if( game.damage( ) != sdk::DAMAGE_YES )
					return false;
			}

			// the chamber never loaded for one.
			return game.restarts( ) == 1 && game.m_made == 1;
		}

		// a retry plays the lead-in as chosen: a second of it, or none, when the controls come within two frames.
		bool test_retry_length( ) {
			game_t second;
			second.m_savestate_frames = 1;
			if( !second.take_over_with_savestates( ) || !second.retry( ) )
				return false;

			const std::int32_t shown = second.shown_now( ).m_ticks;

			// without a lead-in the load hands over at once.
			game_t none;
			none.m_lead_in          = 0.0f;
			none.m_savestate_frames = 1;
			if( !none.take_over_with_savestates( ) || none.m_made != 1 )
				return false;

			none.player( ) = { };
			none.retry( );
			none.frame( );

			return shown > 56 && shown < 64 && none.m_loaded == 1 && !none.driven( ) && close_to( none.player( ), 200.0f );
		}

		// the savestate is made behind the cover.
		bool test_kept_covered( ) {
			game_t game;
			game.m_game.m_has_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( );

			while( game.driven( ) && game.m_made == 0 ) {
				if( !game.shown_now( ).m_covered )
					return false;

				game.frame( );
			}

			return game.shown_now( ).m_line && !game.rushes( );
		}

		// on a slow computer, whose hurried frame would run past the point, the player still gets the lead-in.
		bool test_slow_computer( ) {
			game_t game;
			game.m_hurried_ticks = 70;

			if( !game.take_over_with_savestates( ) || !close_to( game.player( ), 200.0f ) )
				return false;

			return game.m_made == 1 && game.retry( ) && game.shown_now( ).m_ticks > 60;
		}

		// another point or lead-in, the level's end and Stop each let go of it: the next one is made anew.
		bool test_new_savestates( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) )
				return false;

			// another lead-in: the chamber loads, and that one is kept.
			game.m_client.config( ).set_decimal( game.m_client.config( ).find( takeover::lead_in_setting ), 0.5 );
			game.m_takeover.press( );
			game.restart_level( );

			if( game.restarts( ) != 2 || !game.play_to_handover( ) || game.m_made != 2 || !game.retry( ) )
				return false;

			// another point, while the lead-in plays.
			if( !game.pick( "Door" ) || game.m_takeover.retry( ) )
				return false;

			game.restart_level( );

			if( !game.play_to_handover( ) || game.m_made != 3 )
				return false;

			// the level's end, and Stop.
			game.end_level( );

			if( game.keeps( ) )
				return false;

			game.start_level( );

			if( !game.play_to_handover( ) || !game.keeps( ) )
				return false;

			game.m_takeover.stop( );
			return !game.keeps( ) && !game.m_takeover.retry( );
		}

		// without memory it says so once, and a retry loads the chamber; so does one whose savestate doesn't load.
		bool test_no_savestate( ) {
			game_t game;
			game.m_memory = false;

			if( !game.take_over_with_savestates( ) || !game.said( "no memory" ) )
				return false;

			game.m_takeover.press( );
			game.restart_level( );

			if( game.restarts( ) != 2 || !game.play_to_handover( ) || game.m_toasts.size( ) != 1 )
				return false;

			game_t broken;
			broken.m_loads = false;

			if( !broken.take_over_with_savestates( ) )
				return false;

			broken.m_takeover.press( );

			for( int frames = 0; frames < 6; ++frames )
				broken.frame( );

			broken.restart_level( );
			return broken.restarts( ) == 2 && broken.play_to_handover( );
		}

		// stopped while its lead-in loads: nothing plays the player any more.
		bool test_stopped_loading( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) )
				return false;

			game.m_takeover.press( );
			game.m_takeover.stop( );

			for( int frames = 0; frames < 6; ++frames )
				game.frame( );

			return game.m_loaded == 0 && !game.driven( ) && !game.m_takeover.running( );
		}

		// the best finish from the point, against the run's time.
		bool test_best_gap( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) )
				return false;

			for( const std::int32_t ticks : { run_ticks + 20, run_ticks - 5, run_ticks + 3 } ) {
				timer_finish_event_t finish{ };
				finish.m_timer = timer_kind_t::challenge_mode;
				finish.m_ticks = ticks;
				game.m_events.dispatch( finish );

				if( !game.retry( ) || !game.play_to_handover( ) )
					return false;
			}

			return game.retry( ) && game.shown_now( ).m_tries == 4 && game.shown_now( ).m_best_gap == -5;
		}

		// a run that can't be played says why, and nothing restarts.
		bool refuses( const char* why, void ( *change )( game_t& game ) ) {
			game_t game;

			if( !game.install( ) )
				return false;

			change( game );
			game.m_takeover.press( );

			const bool refused = !game.wait_for_restart( ) && !game.m_takeover.running( ) && game.said( why ) &&
			                     game.m_takeover.run_problem( );

			if( !refused )
				std::printf( "    not refused with \"%s\"\n", why );

			return refused;
		}

		bool test_problems( ) {
			return refuses( "challenge mode chambers",
			                []( game_t& game ) { game.m_state.m_challenge_mode = false; } ) &&
			       refuses( "has no demo", []( game_t& game ) { game.put_board( chamber, 0 ); } ) &&
			       refuses( "downloading", []( game_t& game ) { game.put_board( chamber, later_demo ); } ) &&
			       refuses( "challenge mode chambers", []( game_t& game ) { game.m_state.m_demo_playback = true; } ) &&
			       refuses( "is broken",
			                []( game_t& game ) { game.put_demo( own_demo, walked_run( chamber, true ) ); } ) &&
			       refuses( "can't be read", []( game_t& game ) { game.put_demo( own_demo, "not a demo" ); } ) &&
			       refuses( "another map",
			                []( game_t& game ) { game.put_demo( own_demo, walked_run( next_chamber ) ); } );
		}

		// -- Solo Co-op --

		// a split screen game whose player has that robot. its two demos are the same walk.
		void play_coop( game_t& game, std::int32_t slot, bool both ) {
			game.enter( coop_chamber );
			game.m_state.m_splitscreen = true;
			game.m_state.m_coop_role   = coop_role_t::host;
			game.m_slot                = slot;
			game.m_game.m_controlled   = slot;

			if( both )
				return;

			auto& partner            = game.m_client.get< RecordedPartner >( );
			partner.*g_partner_robot = slot == 0 ? robot_t::orange : robot_t::blue;
			copy_text( partner.*g_partner_map, coop_chamber );
		}

		// both robots are on the run at the handover, and again after a retry; then both are the player's.
		bool both_robots( std::int32_t slot ) {
			game_t game;
			play_coop( game, slot, true );
			game.m_game.m_has_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) || game.run_start( ) < 0 )
				return false;

			game.start_level( );

			if( game.ran( "p2sr_switch_robot" ) != slot || !game.other_driven( ) || !game.m_takeover.in_run( ) ||
			    game.m_takeover.own_slot( ) != slot )
				return false;

			if( !game.play_to_handover( ) || game.other_driven( ) || !close_to( game.other( ), 200.0f ) )
				return false;

			const vector_t other = game.other( );
			game.other( )        = { };

			if( game.m_takeover.in_run( ) || !game.retry( ) || !game.other_driven( ) || !game.play_to_handover( ) )
				return false;

			game.m_takeover.stop( );
			return game.other( ).m_x == other.m_x && !game.other_driven( ) && game.run_start( ) == -1;
		}

		// a recorded partner plays the other robot, and says itself when the run starts.
		bool beside_a_partner( std::int32_t slot ) {
			game_t game;
			play_coop( game, slot, false );

			if( !game.take_over_with_savestates( ) || !close_to( game.player( ), 200.0f ) )
				return false;

			const bool left_alone = !game.other_driven( ) && game.other( ).m_x == 0.0f && game.run_start( ) < 0 &&
			                        game.m_takeover.own_slot( ) < 0;

			// it goes: the next start has another run to play.
			( game.m_client.get< RecordedPartner >( ).*g_partner_map )[ 0 ] = '\0';
			game.restart_level( );

			return left_alone && !game.m_takeover.running( ) && game.said( "Your partner changed" );
		}

		bool test_coop( ) {
			return both_robots( 0 ) && both_robots( 1 ) && beside_a_partner( 0 ) && beside_a_partner( 1 );
		}

		// the wait for a coop run's start has its own hurry: ours comes after it.
		bool test_coop_wait( ) {
			game_t game;
			play_coop( game, 0, true );
			game.m_game.m_has_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			// the players come in and go again before it.
			game.m_game.m_run_waits = true;
			game.start_level( );
			game.frame( );
			game.live( sdk::LIFE_DEAD );
			game.frame( );

			if( !game.shown_now( ).m_covered || !game.rushes( ) )
				return false;

			// the run starts, and our timer with it.
			game.m_game.m_run_waits = false;
			game.m_events.dispatch( cm_timer_start_event_t{ game.m_state.m_tick } );
			game.frame( );

			// and are dropped in.
			game.live( sdk::LIFE_ALIVE );
			game.frame( );

			if( !game.rushes( ) || !game.play_to_handover( ) || !close_to( game.player( ), 200.0f ) )
				return false;

			// a retry back to before the drop doesn't take them for dead either.
			game.live( sdk::LIFE_DEAD );

			if( !game.retry( ) )
				return false;

			game.frame( );
			game.live( sdk::LIFE_ALIVE );

			return game.play_to_handover( );
		}

		void miss_a_half( game_t& game ) {
			play_coop( game, 0, true );
			game.put_board( coop_chamber, 0, orange_demo );
		}

		bool test_coop_problems( ) {
			return refuses( "challenge mode chambers",
			                []( game_t& game ) { game.m_state.m_coop_role = coop_role_t::host; } ) &&
			       refuses( "both robots' demos", &miss_a_half );
		}

		// a downloaded demo is found once the boards say something changed.
		bool test_download( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.put_board( chamber, later_demo );
			game.m_takeover.press( );

			if( game.wait_for_restart( ) )
				return false;

			game.m_toasts.clear( );
			const bool there = game.wait_for_demos( );
			game.m_takeover.press( );

			return there && game.wait_for_restart( );
		}

		// set up in the menu, in Run mode too: the picked chamber's points come, never another one's, and its first
		// start plays up to the point without loading again.
		bool test_from_menu( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_client.client( ).apply_mode( run_mode_t::run );
			game.m_state.m_map[ 0 ] = '\0';
			game.m_takeover.look_ahead( chamber, { } );

			for( int tries = 0; tries < 2000 && !game.pick( "Exit" ); ++tries ) {
				game.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
			}

			// another chamber, and back while its demo is still being read.
			const bool read = !game.m_takeover.run_problem( ) && !game.m_takeover.start_ahead( );
			game.m_takeover.look_ahead( next_chamber, { } );
			const bool gone = game.m_takeover.run_problem( ) && !game.pick( "Exit" );
			game.m_takeover.look_ahead( chamber, { } );

			if( !read || !gone || game.pick( "Exit" ) )
				return false;

			for( int tries = 0; tries < 2000 && game.m_takeover.run_problem( ); ++tries ) {
				game.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
			}

			// set up for the map the screen shows, before it is on: the splits don't follow it yet.
			if( game.compares( ) )
				return false;

			// Start switches to Practice, the level loads and the screen closes.
			game.m_client.client( ).apply_mode( run_mode_t::practice );

			if( !game.m_takeover.start_ahead( ) || !game.compares( ) )
				return false;

			game.frame( );
			game.m_takeover.look_away( );
			game.start_level( );

			return game.play_to_handover( ) && close_to( game.player( ), 200.0f ) && game.restarts( ) == 0;
		}

		// over a paused map: another chamber's run and point leave the takeover in play as it is, until that one starts.
		bool test_over_map( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( );

			if( !game.play_to_handover( ) )
				return false;

			// the next chamber, and a point of it.
			game.m_state.m_paused = true;

			if( !game.look_ahead( next_chamber ) )
				return false;

			game.m_takeover.set_point( 100 );
			const bool picked = game.m_takeover.point( ) == 100 && game.m_takeover.running( );

			// back in the game its own run plays again, up to its own point.
			game.m_takeover.look_away( );
			game.m_state.m_paused = false;
			game.restart_level( );

			if( !picked || !game.play_to_handover( ) || !close_to( game.player( ), 200.0f ) )
				return false;

			// the next chamber starts.
			game.m_state.m_paused = true;

			if( !game.look_ahead( next_chamber ) )
				return false;

			game.m_takeover.set_point( 100 );
			const bool started = game.m_takeover.start_ahead( );

			game.m_takeover.look_away( );
			game.m_state.m_paused = false;
			game.end_level( );
			game.start_level( next_chamber );

			return started && game.play_to_handover( ) && close_to( game.player( ), 100.0f );
		}

		constexpr test_t tests[]{
		    { "takeover at a point", test_point },
		    { "takeover at your point", test_own_point },
		    { "takeover at any tick", test_any_tick },
		    { "takeover ends", test_ends },
		    { "takeover ends by itself", test_ends_by_itself },
		    { "takeover late challenge mode", test_late_challenge_mode },
		    { "takeover uncovered", test_uncovered },
		    { "takeover without a restart", test_no_restart },
		    { "takeover retries", test_retries },
		    { "takeover kept covered", test_kept_covered },
		    { "takeover retry length", test_retry_length },
		    { "takeover on a slow computer", test_slow_computer },
		    { "takeover new savestates", test_new_savestates },
		    { "takeover without a savestate", test_no_savestate },
		    { "takeover stopped loading", test_stopped_loading },
		    { "takeover best gap", test_best_gap },
		    { "takeover problems", test_problems },
		    { "takeover after a download", test_download },
		    { "takeover in Solo Co-op", test_coop },
		    { "takeover waits for a coop run", test_coop_wait },
		    { "takeover coop problems", test_coop_problems },
		    { "takeover from the menu", test_from_menu },
		    { "takeover over a paused map", test_over_map },
		};
	}

	const add_tests_t add{ tests };
}
