#include "config.h"
#include "config_file.h"
#include "events.h"
#include "practice/practice.h"
#include "practice/practice_logic.h"
#include "practice_support.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "recorded_partner/view_check.h"
#include "settings/settings_layout.h"
#include "settings/settings_model.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		using namespace practice;
		using namespace recorded_partner;

		// a frame for every tick from first to last.
		void play_ticks( Events& events, game_state_t& state, std::int32_t first, std::int32_t last ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			for( std::int32_t tick = first; tick <= last; ++tick ) {
				state.m_tick = tick;
				events.dispatch( frame );
			}
		}

		// the forward move the partner's source gives at a tick, -1 when it gives none.
		float forward_at( partner_rig_t& rig, std::int32_t tick ) {
			player_command_t command{ };

			return rig.m_source && rig.m_source( rig.m_source_context, tick, command ) ? command.m_forward : -1.0f;
		}

		// the demo is read on its own thread; frames take it. the other robot's demo is asked for too,
		// for the run's timer.
		bool takes_demo( Events& events, partner_rig_t& rig, game_state_t& state ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			for( int wait = 0; wait < 200 && rig.m_player < 0; ++wait ) {
				events.dispatch( frame );
				events.dispatch( level_start_event_t{ "mp_coop_doors", 1000 } );
				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			for( int wait = 0; wait < 200; ++wait ) {
				events.dispatch( frame );
				player_command_t probe{ };
				if( rig.m_source && rig.m_source( rig.m_source_context, 1005, probe ) )
					break;

				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			// the other robot's demo is asked for too, for the run's timer; this one has none.
			if( !( rig.m_player == 1 && rig.m_commands.empty( ) && rig.m_robots.size( ) >= 2 &&
			       rig.m_robots[ 0 ] == robot_t::orange && rig.m_robots[ 1 ] == robot_t::blue ) )
				return false;

			return true;
		}

		// the run starts at the server's 540: our 1005 is the run's 545, the command made for it.
		bool drives_run( partner_rig_t& rig ) {
			player_command_t command{ };
			if( !( rig.m_source( rig.m_source_context, 1005, command ) && command.m_angles.m_y == 545.0f &&
			       command.m_forward == 175.0f && !rig.m_source( rig.m_source_context, 999, command ) &&
			       rig.m_source( rig.m_source_context, 1061, command ) &&
			       !rig.m_source( rig.m_source_context, 1062, command ) ) )
				return false;

			return true;
		}

		// near its run it is placed; far off it is teleported, once per tick.
		bool follows_run( Events& events, partner_rig_t& rig, game_state_t& state ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 46.0f, 0.0f, 0.0f };
			state.m_tick               = 1010;
			events.dispatch( frame );
			if( !( rig.m_teleports.empty( ) && rig.m_placed.size( ) == 1 &&
			       std::fabs( rig.m_placed[ 0 ].m_x - 50.0f ) < 0.001f &&
			       std::fabs( rig.m_placed_velocity[ 0 ].m_x - 60.0f ) < 0.001f ) )
				return false;

			state.m_partner.m_position = { 500.0f, 0.0f, 0.0f };
			state.m_tick               = 1011;
			events.dispatch( frame );
			events.dispatch( frame );
			if( !( rig.m_teleports.size( ) == 1 && std::fabs( rig.m_teleports[ 0 ].m_x - 51.0f ) < 0.001f &&
			       rig.m_placed.size( ) == 1 && rig.m_toasts.empty( ) ) )
				return false;

			return true;
		}

		// the command made for 561 presses attack with the run's view.
		bool shoots( partner_rig_t& rig ) {
			player_command_t shot{ };
			rig.m_source( rig.m_source_context, 1021, shot );
			if( !( ( shot.m_buttons & sdk::IN_ATTACK ) != 0 && shot.m_angles.m_y == 561.0f &&
			       rig.m_teleports.size( ) == 1 ) )
				return false;

			return true;
		}

		// past its last command (made for 601), the run's end is said once.
		bool says_end_once( Events& events, partner_rig_t& rig, game_state_t& state ) {
			const frame_event_t frame{ 1, 0.016f, &state };

			state.m_tick = 1062;
			events.dispatch( frame );
			state.m_tick = 1063;
			events.dispatch( frame );
			if( !( rig.m_toasts.size( ) == 1 && rig.m_toasts[ 0 ].find( "ended" ) != std::string::npos &&
			       rig.m_teleports.size( ) == 1 ) )
				return false;

			return true;
		}

		// run mode gives the controls back; playing blue, the player takes orange; a single-player map
		// ends the session.
		bool hands_back( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                 Config& config ) {
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !partner.armed( ) && rig.m_source == nullptr ) )
				return false;

			// blue: the player takes orange at the level's start.
			config.set_text( config.find( recorded_partner::robot_setting ), "blue" );
			partner.arm( "mp_coop_doors" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			if( !( rig.m_player == 0 && rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" ) )
				return false;

			// a single-player map: the session ends.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			if( !( !partner.armed( ) && !partner.session( ) && rig.m_source == nullptr ) )
				return false;

			return true;
		}

		// armed for a map: the partner's demo is read, placed on its run every tick and shoots as recorded;
		// the run's end is said and leaving practice hands the controls back.
		bool test_recorded_partner( ) {
			// // both robots' demos and an installed partner.
			TempFolder    folder{ "recorded_partner" };
			partner_rig_t rig;
			rig.m_path      = folder.file( "partner.dem" );
			rig.m_blue_path = folder.file( "blue.dem" );
			write_file( rig.m_path, partner_demo( ) );
			write_file( rig.m_blue_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			// // armed only when on, and only for a coop map.
			if( !( !partner.arm( "mp_coop_doors" ) ) )
				return false;

			partner.set_enabled( true );
			if( !( !partner.arm( "sp_a1_intro1" ) && partner.arm( "mp_coop_doors" ) ) )
				return false;

			// // in the map, then the whole run.
			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_tick = 990;

			if( !( takes_demo( events, rig, state ) && drives_run( rig ) && follows_run( events, rig, state ) &&
			       shoots( rig ) && says_end_once( events, rig, state ) &&
			       hands_back( events, rig, partner, config ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// takes the partner's demo for a map: frames until the source drives
		// the partner at the level's tick 5.
		bool partner_drives( Events& events, partner_rig_t& rig, const char* map, std::int32_t start ) {
			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), map );
			state.m_tick = start;
			const frame_event_t frame{ 1, 0.016f, &state };
			events.dispatch( level_start_event_t{ map, start } );

			for( int wait = 0; wait < 200; ++wait ) {
				events.dispatch( frame );
				player_command_t probe{ };
				if( rig.m_source && rig.m_source( rig.m_source_context, start + 5, probe ) )
					return true;

				std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
			}

			return false;
		}

		// a savestate from while the partner stood puts the standing clock back, one from after it the
		// clock that goes on.
		bool keeps_standing_clock( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                           game_state_t& state ) {
			// // standing where the recording stood.
			play_ticks( events, state, 1001, 1150 );
			if( !( forward_at( rig, 1150 ) == 0.0f && partner.waited( ) > 0 ) )
				return false;

			// // a save while standing, one after, and a load of each.
			partner.savestate_done( false, 1, true );
			play_ticks( events, state, 1151, 1200 );
			if( !( forward_at( rig, 1201 ) == 175.0f ) )
				return false;

			partner.savestate_done( false, 2, true );

			partner.savestate_done( true, 1, true );
			play_ticks( events, state, 1151, 1160 );
			if( !( forward_at( rig, 1160 ) == 0.0f ) )
				return false;

			partner.savestate_done( true, 2, true );
			play_ticks( events, state, 1201, 1202 );
			if( !( forward_at( rig, 1202 ) == 175.0f ) )
				return false;

			return true;
		}

		// Exact from the next level start.
		bool turns_exact( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                  Config& config, setting_id_t timing ) {
			char body[ 32 ]{ };
			partner.body_status( body, sizeof( body ) );
			if( !( std::strcmp( body, "exact" ) != 0 ) )
				return false;

			config.set_text( timing, "strict" );
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			partner.body_status( body, sizeof( body ) );
			if( !( std::strcmp( body, "exact" ) == 0 && rig.m_toasts.empty( ) ) )
				return false;

			return true;
		}

		// Adaptive is the default timing: a savestate puts the clock of its moment back, and Exact applies
		// from the next level start.
		bool test_recorded_partner_waits( ) {
			TempFolder    folder{ "recorded_partner_waits" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events events;
			Config config;
			write_file( folder.file( settings_file_name ), "version = 3\nrecorded_partner_timing = no_longer\n" );
			if( !( config.load( folder.path( ) ) ) )
				return false;

			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );
			const setting_id_t timing = config.find( recorded_partner::timing_setting );
			if( !( timing != invalid_setting && std::strcmp( config.text( timing ), "adaptive" ) == 0 &&
			       recorded_partner::timing_setting_info( ).m_default_text == std::string( "adaptive" ) ) )
				return false;

			// the run starts at the server's 540: it stands at 586, our 1046, for 150 ticks.
			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 1000 ) &&
			       partner.test_hold( 46, 150 ) ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 42.0f, 0.0f, 0.0f };
			if( !( keeps_standing_clock( events, rig, partner, state ) &&
			       turns_exact( events, rig, partner, config, timing ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// allowed to, the partner in play goes back in its run and plays on from there; else it stays on it.
		bool test_recorded_partner_back( ) {
			TempFolder    folder{ "recorded_partner_back" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) || !partner.install( rig.sources( events, config ) ) )
				return false;

			// without a run to go back in.
			partner.set_enabled( true );
			partner.set_recovers( true );

			if( partner.test_back( 50 ) )
				return false;

			if( !partner.arm( "mp_coop_doors" ) || !partner_drives( events, rig, "mp_coop_doors", 1000 ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 42.0f, 0.0f, 0.0f };
			play_ticks( events, state, 1001, 1060 );

			// not when it may not, nor ahead of where it is.
			partner.set_recovers( false );
			const bool refused = !partner.test_back( 50 );
			partner.set_recovers( true );

			if( !refused || partner.test_back( 200 ) || !partner.test_back( 50 ) )
				return false;

			// still on the tick it goes back on, then the run's 51st.
			play_ticks( events, state, 1061, 1061 );
			const bool plays = forward_at( rig, 1061 ) == 0.0f && forward_at( rig, 1062 ) == 175.0f;
			partner.remove( );

			return plays;
		}

		// a game that can put a light bridge into the partner's way, and keeps what it says in the chat.
		struct talking_rig_t : partner_rig_t {
			bool                       m_blocks{ };
			std::vector< std::string > m_said;
			std::uint32_t              m_waits{ };  // for a bridge, as the log gets them

			static talking_rig_t& of( void* context ) {
				return *static_cast< talking_rig_t* >( static_cast< partner_rig_t* >( context ) );
			}

			static bool entity( void*, std::int32_t index, server_entity_t& out ) {
				out         = { };
				out.m_class = index == 12 ? "projected_wall_entity" : nullptr;

				return index == 12;
			}

			static bool sweep_bridge( void*               context, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
			                          const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
				out          = { };
				out.m_hit    = only && of( context ).m_blocks;
				out.m_entity = 12;

				return true;
			}

			static void say( void* context, std::int32_t, const char* text ) {
				of( context ).m_said.emplace_back( text );
			}

			static void log( void* context, const partner_sync::event_t& event ) {
				if( event.m_kind == partner_sync::kind_t::waited && event.m_wait == partner_sync::wait_t::blocked )
					++of( context ).m_waits;
			}
		};

		bool status_is( const recorded_partner::RecordedPartner& partner, const char* wanted ) {
			char body[ 48 ]{ };
			partner.body_status( body, sizeof( body ) );

			if( std::strcmp( body, wanted ) == 0 )
				return true;

			std::printf( "    recorded partner recovers: its status is \"%s\", not \"%s\"\n", body, wanted );
			return false;
		}

		// it falls, says why, says once that it tries again, and is on its track again. the coop demo has a robot, whose
		// every step is in the air.
		bool test_recorded_partner_recovers( ) {
			TempFolder    folder{ "recorded_partner_recovers" };
			talking_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( true ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) )
				return false;

			recorded_partner::sources_t sources = rig.sources( events, config );
			sources.m_entity                    = talking_rig_t::entity;
			sources.m_sweep                     = talking_rig_t::sweep_bridge;
			sources.m_chat                      = talking_rig_t::say;
			sources.m_sync                      = talking_rig_t::log;

			if( !partner.install( sources ) )
				return false;

			partner.set_enabled( true );
			partner.set_recovers( true );

			if( !partner.arm( "mp_coop_doors" ) || !partner_drives( events, rig, "mp_coop_doors", 1000 ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known    = true;
			state.m_partner.m_position = { 42.0f, 0.0f, -900.0f };
			play_ticks( events, state, 1001, 1020 );
			rig.m_blocks = true;
			play_ticks( events, state, 1021, 1031 );
			state.m_partner.m_grounded = true;
			const bool fell            = status_is( partner, "released (bridge)" ) && rig.m_said.size( ) == 1;

			// long enough to lie still, and to come back.
			play_ticks( events, state, 1032, 1065 );
			rig.m_blocks     = false;
			const bool comes = status_is( partner, "comes back (fades)" ) && rig.m_said.size( ) == 2 &&
			                   rig.m_said.back( ).find( ": Trying that again" ) != std::string::npos;
			play_ticks( events, state, 1066, 1115 );
			const bool plays = status_is( partner, "on track" ) && rig.m_said.size( ) == 2 && rig.m_waits == 1;
			partner.remove( );

			if( !fell || !comes || !plays )
				std::printf( "    recorded partner recovers: fell %d comes %d plays %d, %zu lines, %u waits\n", fell, comes,
				             plays, rig.m_said.size( ), rig.m_waits );

			return fell && comes && plays;
		}

		// the guest's taunt, ping and countdown play as the second player's commands at the run's ticks, each
		// once; a restart plays them again and a jump ahead skips them.
		bool test_recorded_partner_signals( ) {
			TempFolder    folder{ "recorded_partner_signals" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( true ) );
			write_file( folder.file( "settings.ini" ), "version = 3\nrecorded_partner_pings = 0\n" );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) || !partner.install( rig.sources( events, config ) ) ||
			    config.find( "recorded_partner_pings" ) != invalid_setting )
				return false;

			partner.set_enabled( true );
			partner.arm( "mp_coop_doors" );

			if( !partner_drives( events, rig, "mp_coop_doors", 1000 ) )
				return false;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_partner.m_known = true;
			// the run starts at the server's 540: its 560 is our 1020.
			play_ticks( events, state, 1001, 1019 );
			if( !( rig.m_commands.empty( ) ) )
				return false;

			play_ticks( events, state, 1020, 1045 );
			if( !( rig.m_commands.size( ) == 3 && rig.m_commands[ 0 ] == "cmd2 taunt laugh" &&
			       rig.m_commands[ 1 ].rfind( "cmd1 script ", 0 ) == 0 &&
			       rig.m_commands[ 1 ].find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			       rig.m_commands[ 2 ] == "cmd2 signify countdown -1 3.00 -300.00 400.00 20.00 0.000 0.000 1.000" ) )
				return false;

			// a restart: again.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 2000 } );
			play_ticks( events, state, 2001, 2045 );
			if( !( rig.m_commands.size( ) == 6 && rig.m_commands[ 3 ] == rig.m_commands[ 0 ] ) )
				return false;

			// a jump past the taunt and the point skips them.
			events.dispatch( level_start_event_t{ "mp_coop_doors", 4000 } );
			play_ticks( events, state, 4001, 4001 );
			play_ticks( events, state, 4035, 4045 );
			if( !( rig.m_commands.size( ) == 7 && rig.m_commands[ 6 ] == rig.m_commands[ 2 ] ) )
				return false;

			partner.remove( );

			return true;
		}

		// a taunt and a whole ping as cmd<n>.
		bool writes_taunt_and_ping( ) {
			using recorded_partner::signal_command;

			demos::demo_signal_t signal{ };
			signal.m_kind = demos::signal_kind_t::taunt;
			copy_text( signal.m_name, sizeof( signal.m_name ), "robotDance" );
			std::string command;
			if( !( signal_command( signal, 0, { }, command ) && command == "cmd1 taunt robotDance" ) )
				return false;

			signal.m_kind     = demos::signal_kind_t::ping;
			signal.m_delay    = 0.5f;
			signal.m_position = { 1.0f, -2.5f, 64.0f };
			signal.m_normal   = { 1.0f, 0.0f, 0.0f };
			copy_text( signal.m_name, sizeof( signal.m_name ), "box_pickup" );
			if( !( signal_command( signal, 1, { }, command ) &&
			       command == "cmd2 signify box_pickup -1 0.50 1.00 -2.50 64.00 1.000 0.000 0.000" ) )
				return false;

			return true;
		}

		// a ping without a place as three script lines that trace from the partner's eye.
		bool writes_point( ) {
			using recorded_partner::signal_command;
			demos::demo_signal_t signal{ };
			std::string          command;

			signal.m_kind = demos::signal_kind_t::point;
			copy_text( signal.m_name, sizeof( signal.m_name ), "look" );
			if( !( signal_command( signal, 0, { 90.0f, 0.0f, 0.0f }, command ) ) )
				return false;

			std::size_t lines{ }, longest{ }, start{ };
			while( start <= command.size( ) ) {
				const std::size_t end = std::min( command.find( '\n', start ), command.size( ) );
				longest               = std::max( longest, end - start );
				++lines;
				start = end + 1;
			}

			// straight down: the view ray reaches 8192 below the eye.
			if( !( lines == 3 && longest < 512 &&
			       command.find( R"({::p2sr_e<-Entities.FindByClassname(null,"player")})" ) != std::string::npos &&
			       command.find( "{::p2sr_a<-Vector(0.00,0.00,-8192.00)}" ) != std::string::npos &&
			       command.find( R"("Command","signify look -1 0 ")" ) != std::string::npos &&
			       command.find( ';' ) == std::string::npos ) )
				return false;

			return true;
		}

		// names the game wouldn't take and other slots are refused.
		bool refuses_bad_signals( ) {
			using recorded_partner::signal_command;
			demos::demo_signal_t signal{ };
			std::string          command;
			signal.m_kind = demos::signal_kind_t::point;

			copy_text( signal.m_name, sizeof( signal.m_name ), "look;quit" );
			if( !( !signal_command( signal, 0, { }, command ) && command.empty( ) &&
			       ( copy_text( signal.m_name, sizeof( signal.m_name ), "look" ), true ) &&
			       !signal_command( signal, 2, { }, command ) ) )
				return false;

			return true;
		}

		// the next signal from a tick on.
		bool finds_next_signal( ) {
			const std::vector< recorded_partner::partner_signal_t > signals{
			    { 10, "a" }, { 20, "b" }, { 20, "c" }, { 30, "d" } };

			if( !( recorded_partner::first_signal( signals, 5 ) == 0 &&
			       recorded_partner::first_signal( signals, 20 ) == 1 &&
			       recorded_partner::first_signal( signals, 21 ) == 3 &&
			       recorded_partner::first_signal( signals, 31 ) == 4 ) )
				return false;

			return true;
		}

		// the console lines of a taunt and a ping; names the game wouldn't take and other slots are refused.
		bool test_partner_signal_commands( ) {
			using recorded_partner::signal_command;
			return writes_taunt_and_ping( ) && writes_point( ) && refuses_bad_signals( ) && finds_next_signal( );
		}

		// Doors, then Buttons: each map's demo, and the partner plays it.
		bool follows_maps( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			if( !( partner.arm( "mp_coop_doors" ) && partner.session( ) &&
			       partner_drives( events, rig, "mp_coop_doors", 1000 ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			if( !( partner.armed( ) && rig.m_maps.back( ) == "mp_coop_doors" && rig.m_source != nullptr ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( partner.armed( ) && partner.session( ) && rig.m_maps.back( ) == "mp_coop_race_2" &&
			       rig.m_source == nullptr && partner_drives( events, rig, "mp_coop_race_2", 3000 ) ) )
				return false;

			return true;
		}

		// a map without a demo of the partner: none, and it says so; the next map has one again.
		bool goes_on_without_demo( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			rig.m_no_demo = "mp_coop_laser_2";
			events.dispatch( map_loaded_event_t{ "mp_coop_laser_2" } );
			events.dispatch( level_start_event_t{ "mp_coop_laser_2", 4000 } );
			player_command_t probe{ };
			if( !( partner.session( ) && !rig.m_toasts.empty( ) &&
			       rig.m_toasts.back( ).find( "no demo" ) != std::string::npos &&
			       !( rig.m_source && rig.m_source( rig.m_source_context, 4005, probe ) ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			if( !( partner_drives( events, rig, "mp_coop_rat_maze", 5000 ) ) )
				return false;

			return true;
		}

		// the menu ends the session, and Next chamber may carry it on until a map loads.
		bool ends_at_menu_until_map( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner ) {
			game_state_t menu{ };
			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			if( !( !partner.session( ) && !partner.armed( ) && rig.m_source == nullptr && partner.left_to_menu( ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_rat_maze" } );
			if( !( !partner.left_to_menu( ) && !partner.armed( ) ) )
				return false;

			return true;
		}

		// started from a map, the menu before its load doesn't end it.
		bool survives_menu_before_load( Events& events, recorded_partner::RecordedPartner& partner ) {
			game_state_t menu{ };

			if( !( partner.arm( "mp_coop_doors" ) ) )
				return false;

			events.dispatch( frame_event_t{ 1, 0.016f, &menu } );
			if( !( partner.session( ) && partner.armed( ) && !partner.left_to_menu( ) ) )
				return false;

			return true;
		}

		// a single-player map, run mode and the feature off end it too, without carrying it on.
		bool ends_without_carrying( Events& events, recorded_partner::RecordedPartner& partner ) {
			events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			if( !( !partner.session( ) && !partner.armed( ) && !partner.left_to_menu( ) ) )
				return false;

			partner.arm( "mp_coop_doors" );
			events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			if( !( !partner.session( ) && !partner.left_to_menu( ) ) )
				return false;

			partner.arm( "mp_coop_doors" );
			partner.set_enabled( false );
			if( !( !partner.session( ) && !partner.armed( ) ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( !partner.armed( ) ) )
				return false;

			return true;
		}

		// the partner belongs to the session: each coop map arms it; a single-player map, the menu, run mode
		// or the feature off ends it, and only the menu leaves it for Next chamber.
		bool test_recorded_partner_session( ) {
			TempFolder    folder{ "recorded_partner_session" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			if( !( follows_maps( events, rig, partner ) && goes_on_without_demo( events, rig, partner ) &&
			       ends_at_menu_until_map( events, rig, partner ) && survives_menu_before_load( events, partner ) &&
			       ends_without_carrying( events, partner ) ) )
				return false;

			partner.remove( );

			return true;
		}

		// the chamber loads again: a takeover's run replaces the one the partner read, once; without a takeover the
		// partner keeps its own, whatever is compared with meanwhile.
		bool test_recorded_partner_takeover( ) {
			TempFolder    folder{ "recorded_partner_takeover" };
			partner_rig_t rig;
			rig.m_path = folder.file( "own.dem" );
			write_file( rig.m_path, partner_demo( ) );
			write_file( folder.file( "record.dem" ), partner_demo( ) );

			constexpr const char*             map{ "mp_coop_doors" };
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			if( !partner.arm( map ) || !partner_drives( events, rig, map, 1000 ) || partner.runs_read( ) != 1 )
				return false;

			// another run is compared with now.
			rig.m_path = folder.file( "record.dem" );
			events.dispatch( map_loaded_event_t{ map } );

			if( !partner_drives( events, rig, map, 2000 ) || partner.runs_read( ) != 1 )
				return false;

			// the takeover's start, and a restart in it.
			rig.m_taken_over = true;
			events.dispatch( map_loaded_event_t{ map } );

			if( !partner_drives( events, rig, map, 3000 ) || partner.runs_read( ) != 2 )
				return false;

			events.dispatch( map_loaded_event_t{ map } );
			const bool again = partner_drives( events, rig, map, 4000 ) && partner.runs_read( ) == 2;
			partner.remove( );

			return again;
		}

		// the row reads as You play while it stores the partner's robot, so a saved config keeps the partner;
		// an orange partner takes its runner's name on the scoreboard, a blue one doesn't.
		bool test_recorded_partner_you_play( ) {
			TempFolder    folder{ "recorded_partner_you_play" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			write_file( folder.file( "config.ini" ), "version = 2\nrecorded_partner_robot = \"blue\"\n" );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !config.load( folder.path( ) ) || !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );

			const setting_id_t    setting = config.find( recorded_partner::robot_setting );
			const setting_info_t* info    = config.info( setting );
			if( !( info && std::strcmp( info->m_label, "You play" ) == 0 && info->m_choice_count == 2 &&
			       std::strcmp( info->m_choices[ 0 ].m_id, "orange" ) == 0 &&
			       std::strcmp( info->m_choices[ 0 ].m_label, "Blue (Atlas)" ) == 0 &&
			       std::strcmp( info->m_choices[ 1 ].m_id, "blue" ) == 0 &&
			       std::strcmp( info->m_choices[ 1 ].m_label, "Orange (P-body)" ) == 0 ) )
				return false;

			// the saved "blue": the partner plays blue, the player takes orange, no name.
			if( !( std::strcmp( config.text( setting ), "blue" ) == 0 && partner.arm( "mp_coop_doors" ) &&
			       partner_drives( events, rig, "mp_coop_doors", 1000 ) && rig.m_player == 0 &&
			       rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" && rig.m_names.empty( ) ) )
				return false;

			// You play Blue: an orange partner, named after its runner until the session ends.
			config.set_text( setting, "orange" );
			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 2000 ) &&
			       rig.m_player == 1 && rig.m_commands.size( ) == 1 && !rig.m_names.empty( ) &&
			       rig.m_names.back( ) == "player" ) )
				return false;

			events.dispatch( level_start_event_t{ "mp_coop_doors", 3000 } );
			if( !( rig.m_names.back( ) == "player" ) )
				return false;

			partner.stop( );
			if( !( rig.m_names.back( ).empty( ) ) )
				return false;

			const std::size_t names = rig.m_names.size( );
			partner.stop( );
			if( !( rig.m_names.size( ) == names ) )
				return false;

			partner.remove( );

			return true;
		}

		// a change starts the chamber again on the next frame, once; not without a session, when changed
		// back or while loading.
		bool switches_on_next_frame( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                             game_state_t& state ) {
			// // without a session nothing starts.
			partner.set_player_robot( robot_t::orange );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) ) )
				return false;

			// // changed and changed back.
			partner.set_player_robot( robot_t::blue );

			if( !( partner.arm( "mp_coop_doors" ) && partner_drives( events, rig, "mp_coop_doors", 1000 ) &&
			       partner.slot( ) == 1 && rig.m_commands.empty( ) ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			partner.set_player_robot( robot_t::blue );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) && partner.slot( ) == 1 ) )
				return false;

			partner.set_player_robot( robot_t::orange );
			state.m_loading = true;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.empty( ) ) )
				return false;

			state.m_loading = false;
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 1 && rig.m_starts[ 0 ] == "mp_coop_doors" && partner.session( ) &&
			       partner.slot( ) == 0 ) )
				return false;

			if( !( partner_drives( events, rig, "mp_coop_doors", 2000 ) && rig.m_player == 0 &&
			       rig.m_commands.size( ) == 1 && rig.m_commands[ 0 ] == "p2sr_switch_robot" ) )
				return false;

			return true;
		}

		// the next chamber keeps the new role without another start.
		bool keeps_new_role( Events& events, partner_rig_t& rig ) {
			events.dispatch( map_loaded_event_t{ "mp_coop_race_2" } );
			if( !( partner_drives( events, rig, "mp_coop_race_2", 3000 ) && rig.m_player == 0 &&
			       rig.m_starts.size( ) == 1 ) )
				return false;

			return true;
		}

		// a run without the other robot's demo says so and starts no second time; the way back starts it
		// again.
		bool starts_again_on_way_back( Events& events, partner_rig_t& rig, recorded_partner::RecordedPartner& partner,
		                               game_state_t& state ) {
			rig.m_no_demo = "mp_coop_race_2";
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_race_2" );
			partner.set_player_robot( robot_t::blue );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 2 && !rig.m_toasts.empty( ) &&
			       rig.m_toasts.back( ).find( "no demo" ) != std::string::npos && partner.session( ) ) )
				return false;

			rig.m_no_demo.clear( );
			partner.set_player_robot( robot_t::orange );
			events.dispatch( frame_event_t{ 1, 0.016f, &state } );
			if( !( rig.m_starts.size( ) == 3 && partner_drives( events, rig, "mp_coop_race_2", 4000 ) &&
			       rig.m_player == 0 ) )
				return false;

			return true;
		}

		// You play changed while a session's chamber runs starts it again, once,
		// with the partner on the other robot; not when it is changed back
		// before a frame, while loading, on another map or without a session.
		bool test_recorded_partner_role_switch( ) {
			// // an installed partner, in a coop map.
			TempFolder    folder{ "recorded_partner_role_switch" };
			partner_rig_t rig;
			rig.m_path = folder.file( "partner.dem" );
			write_file( rig.m_path, partner_demo( ) );
			Events                            events;
			Config                            config;
			recorded_partner::RecordedPartner partner;

			if( !partner.install( rig.sources( events, config ) ) )
				return false;

			partner.set_enabled( true );
			rig.m_partner = &partner;

			game_state_t state{ };
			copy_text( state.m_map, sizeof( state.m_map ), "mp_coop_doors" );
			state.m_tick = 1010;

			// // switched, kept, and switched back.
			if( !( switches_on_next_frame( events, rig, partner, state ) && keeps_new_role( events, rig ) &&
			       starts_again_on_way_back( events, rig, partner, state ) ) )
				return false;

			partner.remove( );

			return true;
		}

		constexpr test_t tests[]{
		    { "practice recorded partner", test_recorded_partner },
		    { "practice recorded partner signals", test_recorded_partner_signals },
		    { "practice recorded partner waits", test_recorded_partner_waits },
		    { "practice recorded partner back", test_recorded_partner_back },
		    { "practice recorded partner recovers", test_recorded_partner_recovers },
		    { "practice recorded partner signal commands", test_partner_signal_commands },
		    { "practice recorded partner session", test_recorded_partner_session },
		    { "practice recorded partner takeover", test_recorded_partner_takeover },
		    { "practice recorded partner you play", test_recorded_partner_you_play },
		    { "practice recorded partner role switch", test_recorded_partner_role_switch },
		};
	}

	// recorded partner tests go here, in this file only.
	test_table_t recorded_partner_tests( ) noexcept {
		return make_table( tests );
	}
}
