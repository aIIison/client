#include "config.h"
#include "events.h"
#include "files.h"
#include "takeover/takeover.h"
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
				const float x       = nowhere ? ( std::numeric_limits< float >::quiet_NaN )( ) : static_cast< float >( tick );

				if( tick % 2 == 0 )
					add_server_packet( bytes, tick, static_cast< std::uint32_t >( 500 + tick ), { x, 0.0f, 0.0f } );

				add_tick_command( bytes, tick, 501 + tick );
			}

			add_frame( bytes, sdk::dem_stop, run_ticks );
			return std::string( bytes.begin( ), bytes.end( ) );
		}

		// -- the game --

		struct game_t {
			TempFolder   m_folder{ "takeover" };
			Events       m_events;
			Config       m_config;
			game_state_t m_state{ };

			// what the run's demo is.
			demo_state_t  m_demo_state{ demo_state_t::ready };
			std::string   m_demo{ m_folder.file( "run.dem" ) };
			std::uint32_t m_revision{ 1 };

			// what it can do.
			bool         m_cheats{ true };
			bool         m_hud{ true };
			bool         m_can_restart{ true };
			bool         m_savestates{ };          // it has them
			bool         m_memory{ true };         // one fits
			bool         m_loads{ true };          // and loads again
			std::int32_t m_savestate_frames{ 4 };  // how long one takes; the game has it by the next frame
			float        m_lead_in{ 1.0f };        // a second leaves enough of the short run to hurry through
			std::int64_t m_life{ sdk::LIFE_ALIVE };
			std::int64_t m_damage{ sdk::DAMAGE_YES };

			// the robots it plays, the other one's demo, and whether the level's run is still to start.
			takeover::robots_t m_robots{ };
			std::string        m_other_demo;
			bool               m_waits{ };
			bool               m_rushes{ };

			std::int32_t m_hurried_ticks{ 2 };  // the ticks of a frame at ten times the speed

			// what it was asked for.
			std::vector< std::string > m_commands;
			std::vector< std::string > m_toasts;
			std::int32_t               m_restarts{ };
			bool                       m_driven{ };
			bool                       m_other_driven{ };
			vector_t                   m_player{ };
			vector_t                   m_other{ };
			std::int32_t               m_run_start{ -1 };
			vector_t                   m_view{ };
			takeover_view_t            m_shown{ };
			bool                       m_compares{ };  // the splits were told to compare with its run

			// the savestate, and the frames until the one asked for is made or loaded.
			struct kept_t {
				bool         m_there{ };
				std::int32_t m_tick{ };
				vector_t     m_player{ };
				vector_t     m_other{ };
				std::int64_t m_damage{ };
			};
			kept_t       m_kept{ };
			std::int32_t m_wait{ };
			bool         m_loading{ };
			std::int32_t m_made{ };
			std::int32_t m_loaded{ };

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

			// where one of the two players is.
			vector_t& place_of( std::int32_t slot ) {
				return slot == m_robots.m_slot ? m_player : m_other;
			}

			static bool set_source( void* context, std::int32_t slot, command_source_fn_t source, void* ) {
				game_t& game   = of( context );
				bool&   driven = slot == game.m_robots.m_slot ? game.m_driven : game.m_other_driven;
				driven         = source != nullptr;

				return true;
			}

			static bool teleport( void* context, std::int32_t slot, const vector_t* position, const vector_t*,
			                      const vector_t* ) {
				if( position )
					of( context ).place_of( slot ) = *position;

				return true;
			}

			static bool place( void* context, std::int32_t slot, const vector_t& position, const vector_t& ) {
				of( context ).place_of( slot ) = position;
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

			static player_state_t player( void* context, std::int32_t slot ) {
				player_state_t state{ };
				state.m_position = of( context ).place_of( slot );
				state.m_known    = true;

				return state;
			}

			static demo_state_t run_demo( void* context, const char*, const takeover::robots_t&, recorded_partner::run_files_t& files ) {
				files.m_path  = of( context ).m_demo;
				files.m_other = of( context ).m_other_demo;
				files.m_ticks = run_ticks;

				return of( context ).m_demo_state;
			}

			static bool field( void* context, std::int32_t, const char* name, std::int64_t& value ) {
				const bool damage = std::strcmp( name, "m_takedamage" ) == 0;
				value             = damage ? of( context ).m_damage : of( context ).m_life;

				return damage || std::strcmp( name, "m_lifeState" ) == 0;
			}

			static bool set_damage( void* context, std::int32_t, std::uint8_t damage ) {
				of( context ).m_damage = damage;
				return true;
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

			bool ask_for_savestate( bool load ) {
				if( m_wait > 0 )
					return false;

				m_wait    = m_savestate_frames;
				m_loading = load;
				return true;
			}

			void make_savestate( ) {
				m_kept = { m_memory, m_state.m_tick, m_player, m_other, m_damage };
				m_made += m_memory ? 1 : 0;
				m_takeover.kept( m_memory, "no memory" );
			}

			void load_savestate( ) {
				const bool worked = m_kept.m_there && m_loads;

				if( worked ) {
					m_state.m_tick = m_kept.m_tick;
					m_player       = m_kept.m_player;
					m_other        = m_kept.m_other;
					m_damage       = m_kept.m_damage;
					++m_loaded;
				}

				m_takeover.loaded( worked, "it is gone" );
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
				sources.m_replay.m_set_damage = &set_damage;

				sources.m_player          = &player;
				sources.m_timer_ticks     = []( void* ) { return -1; };
				sources.m_run_start_waits = []( void* context ) { return of( context ).m_waits; };
				sources.m_set_run_start   = []( void* context, std::int32_t tick ) { of( context ).m_run_start = tick; };
				sources.m_rush            = []( void* context, bool rushes ) { of( context ).m_rushes = rushes; };
				sources.m_cheats_on       = &cheats_on;
				sources.m_can_cover       = &can_cover;

				sources.m_robots       = []( void* context ) { return of( context ).m_robots; };
				sources.m_run_demo     = &run_demo;
				sources.m_run_revision = []( void* context ) { return of( context ).m_revision; };
				sources.m_user_data    = m_folder.path( );
				sources.m_game_root    = [] { return std::string{ }; };

				sources.m_can_keep = []( void* context ) { return of( context ).m_savestates; };
				sources.m_keep     = []( void* context ) { return of( context ).ask_for_savestate( false ); };
				sources.m_load     = []( void* context ) { return of( context ).ask_for_savestate( true ); };
				sources.m_drop     = []( void* context ) { of( context ).m_kept.m_there = false; };
				sources.m_fade_in  = []( void* ) {};

				sources.m_restart = &restart;
				sources.m_show    = []( void* context, const takeover_view_t& view ) { of( context ).m_shown = view; };
				sources.m_changed = []( void* context ) {
					of( context ).m_compares = of( context ).m_takeover.started( );
				};
				sources.m_toast = []( void* context, const char* text ) {
					of( context ).m_toasts.emplace_back( text );
				};

				if( !m_takeover.install( sources ) )
					return false;

				m_takeover.set_enabled( true );

				return m_config.set_decimal( m_config.find( takeover::lead_in_setting ), m_lead_in );
			}

			// -- what the game does --

			// two server ticks a frame, as in single player, or as many as a hurried one takes.
			void frame( ) {
				// a savestate runs at the start of one.
				if( m_wait > 0 && --m_wait == 0 ) {
					if( m_loading )
						load_savestate( );
					else
						make_savestate( );
				}

				m_state.m_tick += m_rushes && !m_waits ? m_hurried_ticks : 2;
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

			void restart_level( ) {
				m_events.dispatch( level_end_event_t{ chamber, m_state.m_tick } );
				start_level( chamber );
			}

			// a takeover at the Exit split, played up to the handover, in a game with savestates.
			bool take_over_with_savestates( ) {
				m_savestates = true;

				if( !install( ) )
					return false;

				m_takeover.start( );

				if( !wait_for_restart( ) || !pick( "Exit" ) )
					return false;

				start_level( chamber );
				return play_to_handover( );
			}

			// the Take over key again, and the frames until the lead-in is back.
			bool retry( ) {
				const std::int32_t before = m_loaded;
				m_takeover.press( );

				for( int frames = 0; frames < 6 && m_loaded == before; ++frames )
					frame( );

				return m_loaded == before + 1 && m_driven;
			}

			// the run plays until the player has the controls; false when they never get them.
			bool play_to_handover( ) {
				for( int frames = 0; frames < run_ticks && m_driven; ++frames )
					frame( );

				return !m_driven && m_takeover.running( );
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

			if( !game.wait_for_restart( ) || game.m_takeover.run_problem( ) )
				return false;

			// it hurries, covered.
			game.start_level( chamber );

			if( !game.m_driven || !game.m_shown.m_covered || game.m_shown.m_line || !game.m_rushes ||
			    !game.m_takeover.plays( ) )
				return false;

			// then the lead-in, at the game's own speed.
			while( game.m_driven && game.m_shown.m_covered )
				game.frame( );

			const std::int32_t left = game.m_shown.m_ticks;

			if( game.m_rushes || !game.m_shown.m_line || left < 60 || left > 63 ||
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

			// the timeline has it now. back at 0 nobody presses the key, and the run ends.
			if( std::abs( static_cast< float >( game.m_takeover.point( ) ) - taken.m_x ) > 2.0f )
				return false;

			game.m_takeover.set_point( 0 );
			game.restart_level( );

			for( int frames = 0; frames < run_ticks; ++frames )
				game.frame( );

			return !game.m_takeover.running( ) && !game.m_driven && game.said( "The run is over" );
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
			game.start_level( chamber );
			const bool named  = std::strcmp( game.m_shown.m_name, "Your point" ) == 0;
			const bool played = game.play_to_handover( ) && near( game.m_player, 137.0f );

			// another map has its own, here none at all.
			game.m_config.set_text( game.m_config.find( takeover::point_map_setting ), "sp_a1_intro2" );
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

			game.start_level( chamber );
			game.frame( );

			if( !game.m_driven || !game.m_shown.m_covered || !game.m_compares )
				return false;

			end( game );

			if( why ? !game.said( why ) : !game.m_toasts.empty( ) )
				return false;

			return !game.m_takeover.running( ) && !game.m_driven && !game.m_shown.m_covered && !game.m_compares &&
			       !game.m_rushes;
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
			game.m_life = sdk::LIFE_DYING;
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

			if( !game.m_driven || !game.m_shown.m_line || game.m_rushes )
				return false;

			game.m_hud    = true;
			game.m_cheats = false;
			game.start_level( chamber );

			if( !game.m_shown.m_line || game.m_rushes )
				return false;

			game.m_cheats = true;
			game.start_level( chamber );

			if( !game.m_shown.m_covered )
				return false;

			game.m_hud = false;
			game.frame( );

			return game.m_shown.m_line && !game.m_shown.m_covered && !game.m_rushes && game.play_to_handover( );
		}

		// a chamber that can't restart ends it, and says so.
		bool test_no_restart( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_can_restart = false;
			game.m_takeover.start( );

			return game.wait_for_restart( ) && !game.m_takeover.running( ) && game.said( "couldn't restart" );
		}

		// a retry goes on from the lead-in, which is kept once, covered, and lands on the same tick and place.
		bool test_retries( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) || game.m_made != 1 || !game.m_kept.m_there )
				return false;

			const vector_t     place = game.m_player;
			const std::int32_t tick  = game.m_state.m_tick;

			for( std::int32_t tries = 1; tries <= 50; ++tries ) {
				// the player goes somewhere else.
				game.m_player = { };
				game.frame( );

				// nothing hurts them while the run plays.
				if( !game.retry( ) || game.m_shown.m_covered || game.m_shown.m_tries != tries || game.m_damage != sdk::DAMAGE_NO )
					return false;

				if( !game.play_to_handover( ) || game.m_state.m_tick != tick || game.m_player.m_x != place.m_x )
					return false;

				if( game.m_damage != sdk::DAMAGE_YES )
					return false;
			}

			// the chamber never loaded for one.
			return game.m_restarts == 1 && game.m_made == 1;
		}

		// a retry plays the lead-in as chosen: a second of it, or none, when the controls come within two frames.
		bool test_retry_length( ) {
			game_t second;
			second.m_savestate_frames = 1;
			if( !second.take_over_with_savestates( ) || !second.retry( ) )
				return false;

			const std::int32_t shown = second.m_shown.m_ticks;

			// without a lead-in the load hands over at once.
			game_t none;
			none.m_lead_in          = 0.0f;
			none.m_savestate_frames = 1;
			if( !none.take_over_with_savestates( ) || none.m_made != 1 )
				return false;

			none.m_player = { };
			none.retry( );
			none.frame( );

			return shown > 56 && shown < 64 && none.m_loaded == 1 && !none.m_driven && near( none.m_player, 200.0f );
		}

		// the savestate is made behind the cover.
		bool test_kept_covered( ) {
			game_t game;
			game.m_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( chamber );

			while( game.m_driven && game.m_made == 0 ) {
				if( !game.m_shown.m_covered )
					return false;

				game.frame( );
			}

			return game.m_shown.m_line && !game.m_rushes;
		}

		// on a slow computer, whose hurried frame would run past the point, the player still gets the lead-in.
		bool test_slow_computer( ) {
			game_t game;
			game.m_hurried_ticks = 70;

			if( !game.take_over_with_savestates( ) || !near( game.m_player, 200.0f ) )
				return false;

			return game.m_made == 1 && game.retry( ) && game.m_shown.m_ticks > 60;
		}

		// another point or lead-in, the level's end and Stop each let go of it: the next one is made anew.
		bool test_new_savestates( ) {
			game_t game;

			if( !game.take_over_with_savestates( ) )
				return false;

			// another lead-in: the chamber loads, and that one is kept.
			game.m_config.set_decimal( game.m_config.find( takeover::lead_in_setting ), 0.5 );
			game.m_takeover.press( );
			game.restart_level( );

			if( game.m_restarts != 2 || !game.play_to_handover( ) || game.m_made != 2 || !game.retry( ) )
				return false;

			// another point, while the lead-in plays.
			if( !game.pick( "Door" ) || game.m_takeover.retry( ) )
				return false;

			game.restart_level( );

			if( !game.play_to_handover( ) || game.m_made != 3 )
				return false;

			// the level's end, and Stop.
			game.m_events.dispatch( level_end_event_t{ chamber, game.m_state.m_tick } );

			if( game.m_kept.m_there )
				return false;

			game.start_level( chamber );

			if( !game.play_to_handover( ) || !game.m_kept.m_there )
				return false;

			game.m_takeover.stop( );
			return !game.m_kept.m_there && !game.m_takeover.retry( );
		}

		// without memory it says so once, and a retry loads the chamber; so does one whose savestate doesn't load.
		bool test_no_savestate( ) {
			game_t game;
			game.m_memory = false;

			if( !game.take_over_with_savestates( ) || !game.said( "no memory" ) )
				return false;

			game.m_takeover.press( );
			game.restart_level( );

			if( game.m_restarts != 2 || !game.play_to_handover( ) || game.m_toasts.size( ) != 1 )
				return false;

			game_t broken;
			broken.m_loads = false;

			if( !broken.take_over_with_savestates( ) )
				return false;

			broken.m_takeover.press( );

			for( int frames = 0; frames < 6; ++frames )
				broken.frame( );

			broken.restart_level( );
			return broken.m_restarts == 2 && broken.play_to_handover( );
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

			return game.m_loaded == 0 && !game.m_driven && !game.m_takeover.running( );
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

			return game.retry( ) && game.m_shown.m_tries == 4 && game.m_shown.m_best_gap == -5;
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
			       refuses( "has no demo", []( game_t& game ) { game.m_demo_state = demo_state_t::no_demo; } ) &&
			       refuses( "downloading", []( game_t& game ) { game.m_demo_state = demo_state_t::downloading; } ) &&
			       refuses( "challenge mode chambers", []( game_t& game ) { game.m_state.m_demo_playback = true; } ) &&
			       refuses( "is broken",
			                []( game_t& game ) { write_file( game.m_demo, walked_run( chamber, true ) ); } ) &&
			       refuses( "can't be read", []( game_t& game ) { write_file( game.m_demo, "not a demo" ); } ) &&
			       refuses( "another map",
			                []( game_t& game ) { write_file( game.m_demo, walked_run( "sp_a1_intro4" ) ); } );
		}

		// -- Solo Co-op --

		// a split screen game whose player has that robot. its two demos are the same walk.
		void play_coop( game_t& game, std::int32_t slot, bool both ) {
			game.m_state.m_splitscreen = true;
			game.m_state.m_coop_role   = coop_role_t::host;
			game.m_robots.m_slot       = slot;
			game.m_robots.m_both       = both;
			game.m_other_demo          = game.m_folder.file( "other.dem" );
			write_file( game.m_other_demo, walked_run( chamber ) );
		}

		// both robots are on the run at the handover, and again after a retry; then both are the player's.
		bool both_robots( std::int32_t slot ) {
			game_t game;
			play_coop( game, slot, true );
			game.m_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) || game.m_run_start < 0 )
				return false;

			game.start_level( chamber );

			const auto switches = std::count( game.m_commands.begin( ), game.m_commands.end( ), "p2sr_switch_robot" );

			if( switches != slot || !game.m_other_driven || !game.m_takeover.in_run( ) ||
			    game.m_takeover.own_slot( ) != slot )
				return false;

			if( !game.play_to_handover( ) || game.m_other_driven || !near( game.m_other, 200.0f ) )
				return false;

			const vector_t other = game.m_other;
			game.m_other         = { };

			if( game.m_takeover.in_run( ) || !game.retry( ) || !game.m_other_driven || !game.play_to_handover( ) )
				return false;

			game.m_takeover.stop( );
			return game.m_other.m_x == other.m_x && !game.m_other_driven && game.m_run_start == -1;
		}

		// a recorded partner plays the other robot, and says itself when the run starts.
		bool beside_a_partner( std::int32_t slot ) {
			game_t game;
			play_coop( game, slot, false );

			if( !game.take_over_with_savestates( ) || !near( game.m_player, 200.0f ) )
				return false;

			const bool left_alone = !game.m_other_driven && game.m_other.m_x == 0.0f && game.m_run_start < 0 &&
			                        game.m_takeover.own_slot( ) < 0;

			// it goes: the next start has another run to play.
			game.m_robots.m_both = true;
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
			game.m_savestates = true;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			// the players come in and go again before it.
			game.m_waits = true;
			game.start_level( chamber );
			game.frame( );
			game.m_life = sdk::LIFE_DEAD;
			game.frame( );

			if( !game.m_shown.m_covered || !game.m_rushes )
				return false;

			// the run starts, and our timer with it.
			game.m_waits = false;
			game.m_events.dispatch( cm_timer_start_event_t{ game.m_state.m_tick } );
			game.frame( );

			// and are dropped in.
			game.m_life = sdk::LIFE_ALIVE;
			game.frame( );

			if( !game.m_rushes || !game.play_to_handover( ) || !near( game.m_player, 200.0f ) )
				return false;

			// a retry back to before the drop doesn't take them for dead either.
			game.m_life = sdk::LIFE_DEAD;

			if( !game.retry( ) )
				return false;

			game.frame( );
			game.m_life = sdk::LIFE_ALIVE;

			return game.play_to_handover( );
		}

		void miss_a_half( game_t& game ) {
			play_coop( game, 0, true );
			game.m_demo_state = demo_state_t::no_demo;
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

		// set up in the menu, in Run mode too: the picked chamber's points come, never another one's, and its first
		// start plays up to the point without loading again.
		bool test_from_menu( ) {
			game_t game;

			if( !game.install( ) )
				return false;

			game.m_takeover.set_enabled( false );
			game.m_state.m_map[ 0 ] = '\0';
			game.m_takeover.look_ahead( chamber, { } );

			for( int tries = 0; tries < 2000 && !game.pick( "Exit" ); ++tries ) {
				game.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
			}

			// another chamber, and back while its demo is still being read.
			const bool read = !game.m_takeover.run_problem( ) && !game.m_takeover.start_ahead( );
			game.m_takeover.look_ahead( "sp_a1_intro4", { } );
			const bool gone = game.m_takeover.run_problem( ) && !game.pick( "Exit" );
			game.m_takeover.look_ahead( chamber, { } );

			if( !read || !gone || game.pick( "Exit" ) )
				return false;

			for( int tries = 0; tries < 2000 && game.m_takeover.run_problem( ); ++tries ) {
				game.frame( );
				std::this_thread::sleep_for( std::chrono::milliseconds( 2 ) );
			}

			// set up for the map the screen shows, before it is on: the splits don't follow it yet.
			if( game.m_compares )
				return false;

			// Start switches to Practice, the level loads and the screen closes.
			game.m_takeover.set_enabled( true );

			if( !game.m_takeover.start_ahead( ) || !game.m_compares )
				return false;

			game.frame( );
			game.m_takeover.look_away( );
			game.start_level( chamber );

			return game.play_to_handover( ) && near( game.m_player, 200.0f ) && game.m_restarts == 0;
		}

		// over a paused map: another chamber's run and point leave the takeover in play as it is, until that one starts.
		bool test_over_map( ) {
			constexpr const char* next{ "sp_a1_intro4" };
			game_t                game;

			if( !game.install( ) )
				return false;

			game.m_takeover.start( );

			if( !game.wait_for_restart( ) || !game.pick( "Exit" ) )
				return false;

			game.start_level( chamber );

			if( !game.play_to_handover( ) )
				return false;

			// the next chamber, and a point of it.
			write_file( game.m_demo, walked_run( next ) );
			game.m_state.m_paused = true;

			if( !game.look_ahead( next ) )
				return false;

			game.m_takeover.set_point( 100 );
			const bool picked = game.m_takeover.point( ) == 100 && game.m_takeover.running( );

			// back in the game its own run plays again, up to its own point.
			game.m_takeover.look_away( );
			game.m_state.m_paused = false;
			game.restart_level( );

			if( !picked || !game.play_to_handover( ) || !near( game.m_player, 200.0f ) )
				return false;

			// the next chamber starts.
			game.m_state.m_paused = true;

			if( !game.look_ahead( next ) )
				return false;

			game.m_takeover.set_point( 100 );
			const bool started = game.m_takeover.start_ahead( );

			game.m_takeover.look_away( );
			game.m_state.m_paused = false;
			game.m_events.dispatch( level_end_event_t{ chamber, game.m_state.m_tick } );
			game.start_level( next );

			return started && game.play_to_handover( ) && near( game.m_player, 100.0f );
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
