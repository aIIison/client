#include "partner_segments.h"
#include "partner_session/partner_session.h"
#include "practice_support.h"
#include "recorded_partner/test_drive.h"
#include "server/entities.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

// a session through the run with a fake game: the shipped list's levels, each with a small pair of demos.
namespace p2sr::tests {
	namespace {
		using namespace partner_session;
		using namespace recorded_partner;

		constexpr const char* calibration{ "mp_coop_start" };
		constexpr const char* credits{ "mp_coop_credits" };

		// the demos' commands start after this tick of the server.
		constexpr std::int32_t demo_start{ 200 };

		struct game_t : partner_rig_t {
			Events          m_events;
			Config          m_config;
			game_state_t    m_state{ };
			RecordedPartner m_recorded;

			partner_sets::PartnerSets m_sets;
			PartnerSession            m_session;

			// the run's start and its hold.
			std::int32_t m_wanted{ -1 };
			bool         m_run_started{ };

			// the robots.
			bool         m_held[ 2 ]{ };
			std::uint8_t m_damage[ 2 ]{ sdk::DAMAGE_YES, sdk::DAMAGE_YES };

			// what the session asked for.
			const char*                 m_lobby{ };
			bool                        m_may_practise{ true };
			std::vector< std::string >  m_levels;
			std::vector< std::int32_t > m_finished;
			std::vector< std::string >  m_cleared;
			std::vector< bool >         m_changes;
			std::vector< std::string >  m_driven;

			static game_t& of( void* context ) {
				return static_cast< game_t& >( *static_cast< partner_rig_t* >( context ) );
			}

			static void set_run_start( void* context, std::int32_t tick ) {
				of( context ).m_wanted = tick;
			}

			static bool run_start_waits( void* context ) {
				return of( context ).m_wanted >= 0 && !of( context ).m_run_started;
			}

			static bool held( void* context, std::int32_t player ) {
				return of( context ).m_held[ player ];
			}

			static bool field( void* context, std::int32_t index, const char* name, std::int64_t& value ) {
				if( std::strcmp( name, "m_takedamage" ) != 0 )
					return false;

				value = of( context ).m_damage[ index - 1 ];
				return true;
			}

			static bool set_damage( void* context, std::int32_t player, std::uint8_t mode ) {
				of( context ).m_damage[ player ] = mode;
				return true;
			}

			static const char* leave_lobby( void* context ) {
				return of( context ).m_lobby;
			}

			static bool practise( void* context ) {
				return of( context ).m_may_practise;
			}

			static bool start_map( void* context, const char* map ) {
				of( context ).m_levels.emplace_back( map );
				return true;
			}

			static bool set_finished( void* context, std::int32_t count ) {
				of( context ).m_finished.push_back( count );
				return true;
			}

			static bool set_global( void* context, const char* name, std::int32_t counter ) {
				if( counter == 0 )
					of( context ).m_cleared.emplace_back( name );

				return true;
			}

			static void changed( void* context, bool active ) {
				of( context ).m_changes.push_back( active );
			}

			static bool drive( void* context, std::int32_t player, replay_demo_t& demo, std::int32_t ) {
				of( context ).m_driven.push_back( std::to_string( player ) + " " + demo.m_map );
				return true;
			}

			partner_session::sources_t session_sources( ) {
				partner_session::sources_t sources{ };
				sources.m_events       = &m_events;
				sources.m_sets         = &m_sets;
				sources.m_partner      = &m_recorded;
				sources.m_context      = static_cast< partner_rig_t* >( this );
				sources.m_leave_lobby  = leave_lobby;
				sources.m_practise     = practise;
				sources.m_start_map    = start_map;
				sources.m_set_finished = set_finished;
				sources.m_set_global   = set_global;
				sources.m_changed      = changed;
				sources.m_drive        = drive;

				return sources;
			}

			bool install( const TempFolder& folder ) {
				recorded_partner::sources_t partner = sources( m_events, m_config );
				partner.m_set_run_start             = set_run_start;
				partner.m_run_start_waits           = run_start_waits;
				partner.m_held                      = held;
				partner.m_field                     = field;
				partner.m_set_damage                = set_damage;

				partner_sets::sources_t sets = partner_sets::amc_sources( );
				sets.m_user_data             = folder.path( );

				if( !m_recorded.install( partner ) || !m_sets.install( sets ) || !m_session.install( session_sources( ) ) )
					return false;

				m_recorded.set_enabled( true );

				for( int wait = 0; wait < 5000 && m_sets.state( ).m_phase != partner_sets::phase_t::idle; ++wait )
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );

				return m_sets.state( ).m_phase == partner_sets::phase_t::idle;
			}

			void tick( std::int32_t tick ) {
				m_state.m_tick = tick;

				if( tick >= m_wanted )
					m_run_started = true;

				// it stands where it was put last.
				m_state.m_partner.m_known = true;
				if( !m_placed.empty( ) )
					m_state.m_partner.m_position = m_placed.back( );

				m_events.dispatch( frame_event_t{ 1, 0.016f, &m_state } );
			}

			void load( const char* map ) {
				copy_text( m_state.m_map, sizeof( m_state.m_map ), map );
				m_run_started  = false;
				m_state.m_tick = 1;
				m_events.dispatch( map_loaded_event_t{ map } );
			}

			// frames until the loader has the level's pair, or the session goes on without it.
			bool partner_reads( ) {
				for( int wait = 0; wait < 5000 && !m_recorded.run_ready( ) && m_toasts.empty( ); ++wait ) {
					tick( 1 );
					std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				}

				return m_recorded.run_ready( );
			}

			void start_level( std::int32_t level_tick = 2 ) {
				m_events.dispatch( level_start_event_t{ m_state.m_map, level_tick } );
			}

			// loads it, and the partner is on its run a few ticks after its start.
			bool plays( const char* map ) {
				load( map );
				if( !partner_reads( ) )
					return false;

				start_level( );
				return follows( );
			}

			bool follows( ) {
				const std::int32_t from = m_recorded.replay_demo( ).m_run_start;
				const std::size_t  put  = m_placed.size( ) + m_teleports.size( );

				for( std::int32_t at = from - 3; at < from + 5; ++at )
					tick( at );

				return m_placed.size( ) + m_teleports.size( ) > put && m_source != nullptr;
			}

			void input( const char* relay ) {
				m_events.dispatch( entity_input_event_t{ relay, "logic_relay", "Trigger", "", m_state.m_tick } );
			}
		};

		using maps_t = std::vector< std::string >;

		const maps_t first_course{ "mp_coop_doors", "mp_coop_race_2", "mp_coop_laser_2",
		                           "mp_coop_rat_maze", "mp_coop_laser_crusher", "mp_coop_teambts" };

		// both demos of the maps' segments; none for every segment.
		bool write_run( const TempFolder& folder, const maps_t& maps = { } ) {
			for( const partner_sets::segment_t& segment : partner_sets::amc_sources( ).m_segments ) {
				if( !maps.empty( ) && std::find( maps.begin( ), maps.end( ), segment.m_map ) == maps.end( ) )
					continue;

				const std::string base = "partner_sets/" + segment.m_run_id + "/";
				const char* const map  = segment.m_map.c_str( );

				if( !put_file( folder.file( ( base + segment.m_blue ).c_str( ) ), robot_demo( 0, demo_start, map ) ) ||
				    !put_file( folder.file( ( base + segment.m_orange ).c_str( ) ), robot_demo( 1, demo_start, map ) ) )
					return false;
			}

			return true;
		}

		start_point_t from( const char* map ) {
			start_point_t point{ };
			point.m_map = map;

			return point;
		}

		// it says why it can't start, and then nothing was started.
		bool test_refusals( ) {
			TempFolder folder{ "full_run_refusals" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) )
				return false;

			PartnerSession& session = game.m_session;

			// other levels' demos are missing.
			if( !session.start( robot_t::blue, from( calibration ) ) || !session.start( robot_t::blue, from( "mp_coop_fling_1" ) ) )
				return false;

			// the hub and other maps are no start.
			if( !session.start( robot_t::blue, from( hub_map ) ) || !session.start( robot_t::none, from( "mp_coop_doors" ) ) )
				return false;

			game.m_lobby = "a lobby";
			if( session.start( robot_t::blue, from( "mp_coop_doors" ) ) != game.m_lobby )
				return false;

			game.m_lobby        = nullptr;
			game.m_may_practise = false;
			if( !session.start( robot_t::blue, from( "mp_coop_doors" ) ) )
				return false;

			game.m_may_practise = true;
			game.m_recorded.set_enabled( false );
			if( !session.start( robot_t::blue, from( "mp_coop_doors" ) ) )
				return false;

			game.m_recorded.set_enabled( true );
			if( session.active( ) || !game.m_levels.empty( ) || !game.m_changes.empty( ) )
				return false;

			return !session.start( robot_t::blue, from( "mp_coop_doors" ) ) && session.active( );
		}

		// the Calibration Course to the credits, with the Hub 5 skip.
		bool test_whole_session( ) {
			TempFolder folder{ "full_run_whole" };
			game_t     game;

			if( !write_run( folder ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( calibration ) ) )
				return false;

			for( const partner_sets::segment_t& segment : partner_sets::amc_sources( ).m_segments ) {
				if( !game.plays( segment.m_map.c_str( ) ) ) {
					std::printf( "    full run: no partner in %s, visit %d\n", segment.m_map.c_str( ), segment.m_visit );
					return false;
				}

				game.input( "rl_start_exit" );
			}

			// only the hub is told of the courses, and nothing is left on after the run.
			game.load( credits );
			const std::vector< std::int32_t > finished{ 0, 1, 2, 3, 4, 4, -1 };

			return game.m_finished == finished && game.m_cleared.size( ) == 1 &&
			       game.m_cleared[ 0 ] == "glados_spoken_flags2" && !game.m_session.active( ) &&
			       !game.m_recorded.session( ) && !game.m_source && game.m_wanted == -1 &&
			       game.m_changes == std::vector< bool >{ true, false } && game.m_toasts.empty( );
		}

		// a course ends at its last exit: the hub that loads then has no partner.
		bool test_course_session( ) {
			TempFolder folder{ "full_run_course" };
			game_t     game;

			if( !write_run( folder, { "mp_coop_tbeam_maze", "mp_coop_tbeam_end" } ) || !game.install( folder ) ||
			    game.m_session.start( robot_t::orange, from( "mp_coop_tbeam_maze" ) ) )
				return false;

			// the partner is blue, so the player takes orange at each start.
			if( !game.plays( "mp_coop_tbeam_maze" ) || game.m_player != 0 || game.m_commands.size( ) != 1 )
				return false;

			if( !game.plays( "mp_coop_tbeam_end" ) || game.m_commands.size( ) != 2 )
				return false;

			game.load( hub_map );

			return !game.m_session.active( ) && !game.m_recorded.session( ) && !game.m_source;
		}

		// from an exit's relay on its robot is the game's, with its damage, until the next level has started.
		bool test_level_end( ) {
			TempFolder folder{ "full_run_end" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( "mp_coop_doors" ) ) ||
			    !game.plays( "mp_coop_doors" ) || game.m_damage[ 1 ] != sdk::DAMAGE_NO )
				return false;

			game.input( "rl_start_exit" );
			if( game.m_source || game.m_damage[ 1 ] != sdk::DAMAGE_YES || !game.m_recorded.level_over( ) )
				return false;

			const std::size_t placed = game.m_placed.size( ) + game.m_teleports.size( );
			game.tick( game.m_state.m_tick + 1 );
			game.load( "mp_coop_race_2" );

			if( !game.partner_reads( ) || game.m_placed.size( ) + game.m_teleports.size( ) != placed )
				return false;

			game.start_level( );

			return game.follows( ) && !game.m_recorded.level_over( );
		}

		// held alone it isn't placed, and goes on afterwards. both held is an exit.
		bool test_holds( ) {
			TempFolder folder{ "full_run_holds" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( "mp_coop_doors" ) ) ||
			    !game.plays( "mp_coop_doors" ) )
				return false;

			const std::int32_t at = game.m_state.m_tick;
			std::size_t        placed{ game.m_placed.size( ) + game.m_teleports.size( ) };

			game.m_held[ 1 ] = true;
			game.tick( at + 1 );
			if( game.m_placed.size( ) + game.m_teleports.size( ) != placed )
				return false;

			game.m_held[ 1 ] = false;
			game.tick( at + 2 );
			if( game.m_placed.size( ) + game.m_teleports.size( ) == placed )
				return false;

			// the hold ends before the level does.
			game.m_held[ 0 ] = game.m_held[ 1 ] = true;
			game.tick( at + 3 );
			game.m_held[ 0 ] = game.m_held[ 1 ] = false;
			placed                              = game.m_placed.size( ) + game.m_teleports.size( );
			game.tick( at + 4 );

			return game.m_placed.size( ) + game.m_teleports.size( ) == placed && game.m_recorded.level_over( );
		}

		// a restart, with and without a load, a savestate from before the level's end, and a pick.
		bool test_again( ) {
			TempFolder folder{ "full_run_again" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( "mp_coop_doors" ) ) ||
			    !game.plays( "mp_coop_doors" ) )
				return false;

			game.m_recorded.savestate_done( false, 1, true );
			const std::int32_t saved = game.m_state.m_tick;
			game.input( "rl_start_exit" );
			game.m_recorded.savestate_done( false, 2, true );
			game.m_recorded.savestate_done( true, 1, true );

			if( game.m_recorded.level_over( ) || !game.m_source )
				return false;

			game.tick( saved + 1 );
			game.m_recorded.savestate_done( true, 2, true );
			if( !game.m_recorded.level_over( ) || game.m_source )
				return false;

			// an instant restart comes back to after the run's start, whose tick is known.
			const std::int32_t started = game.m_recorded.replay_demo( ).m_run_start;
			game.start_level( started + 1 );
			game.tick( started + 2 );
			if( game.m_recorded.level_over( ) || !game.m_source )
				return false;

			if( !game.plays( "mp_coop_doors" ) )
				return false;

			return game.plays( "mp_coop_teambts" ) && game.m_session.active( );
		}

		// our run starts later than the recorded one: the partner's clock goes from there.
		bool test_late_start( ) {
			TempFolder folder{ "full_run_late" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( "mp_coop_doors" ) ) )
				return false;

			game.load( "mp_coop_doors" );
			if( !game.partner_reads( ) )
				return false;

			const std::int32_t from = game.m_recorded.replay_demo( ).m_run_start;
			game.start_level( );
			const std::int32_t wanted = game.m_wanted;

			// the game asks for the start 20 ticks after the run's.
			game.m_wanted = from + 20;
			for( std::int32_t at = from - 2; at < from + 22; ++at )
				game.tick( at );

			player_command_t command{ };

			return wanted == from && game.m_source && game.m_source( game.m_source_context, from + 21, command ) &&
			       !game.m_source( game.m_source_context, from + 19, command );
		}

		// demos that can't be read, and a session that another takes over.
		bool test_without( ) {
			TempFolder folder{ "full_run_without" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) || game.m_session.start( robot_t::blue, from( "mp_coop_doors" ) ) )
				return false;

			// both files went since the start.
			for( const partner_sets::segment_t& segment : partner_sets::amc_sources( ).m_segments ) {
				if( segment.m_map == "mp_coop_teambts" )
					remove_file( folder.file( ( "partner_sets/" + segment.m_run_id + "/" + segment.m_blue ).c_str( ) ) );
			}

			game.load( "mp_coop_teambts" );
			if( game.partner_reads( ) || game.m_toasts.size( ) != 1 || game.m_wanted != -1 || !game.m_session.active( ) )
				return false;

			// a chamber's own session ends this one, and stays.
			game.m_recorded.arm( "mp_coop_doors" );
			game.tick( 1 );

			return !game.m_session.active( ) && game.m_recorded.session( ) && !game.m_recorded.full_run( );
		}

		// with drive on, the player gets the other half of each level's run.
		bool test_driven( ) {
			TempFolder folder{ "full_run_driven" };
			game_t     game;

			if( !write_run( folder, first_course ) || !game.install( folder ) )
				return false;

			game.m_session.drive_player( true );
			if( game.m_session.start( robot_t::orange, from( "mp_coop_doors" ) ) || !game.plays( "mp_coop_doors" ) )
				return false;

			game.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			game.tick( 1 );

			return game.m_driven == std::vector< std::string >{ "1 mp_coop_doors" } && !game.m_session.active( );
		}

		constexpr test_t tests[]{
		    { "full run refusals", test_refusals },
		    { "full run whole session", test_whole_session },
		    { "full run one course", test_course_session },
		    { "full run level end", test_level_end },
		    { "full run holds", test_holds },
		    { "full run again", test_again },
		    { "full run late start", test_late_start },
		    { "full run without partner", test_without },
		    { "full run driven player", test_driven },
		};
	}

	test_table_t full_run_tests( ) noexcept {
		return make_table( tests );
	}
}
