#include "config.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "coop_test_support.h"
#include "events.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		// what the switch reads and what it ran.
		struct robot_rig_t {
			Events                     m_events;
			coop::RobotSwitch          m_switch;
			std::vector< std::string > m_log;  // commands, and "release"
			bool                       m_splitscreen{ true };
			bool                       m_loading{ };
			bool                       m_solo{ true };
			run_mode_t                 m_mode{ run_mode_t::run };
			bool                       m_cheats{ };
			std::int32_t               m_controlled{ };
			std::int32_t               m_own{ };
			bool                       m_run_plays{ };
		};

		// the command is logged, and sv_cheats and the robot follow it.
		bool run_robot_command( void* context, const char* command ) {
			auto& self = *static_cast< robot_rig_t* >( context );
			self.m_log.emplace_back( command );

			if( std::strcmp( command, "sv_cheats 1" ) == 0 )
				self.m_cheats = true;

			if( std::strcmp( command, "sv_cheats 0" ) == 0 )
				self.m_cheats = false;

			if( std::strncmp( command, "in_forceuser ", 13 ) == 0 )
				self.m_controlled = command[ 13 ] - '0';

			return true;
		}

		bool install_robot_switch( robot_rig_t& rig ) {
			// what the switch reads.
			coop::robot_switch_sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_context = &rig;
			sources.m_run     = run_robot_command;

			// the rest comes straight from the rig.
			sources.m_splitscreen = []( void* context ) {
				return static_cast< robot_rig_t* >( context )->m_splitscreen;
			};

			sources.m_loading       = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_loading; };
			sources.m_solo_category = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_solo; };
			sources.m_mode          = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_mode; };
			sources.m_controlled    = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_controlled; };
			sources.m_own           = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_own; };
			sources.m_run_plays     = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_run_plays; };
			sources.m_cheats        = []( void* context ) { return static_cast< robot_rig_t* >( context )->m_cheats; };
			sources.m_release       = []( void* context ) {
                static_cast< robot_rig_t* >( context )->m_log.emplace_back( "release" );
			};

			return rig.m_switch.install( sources );
		}

		// a Solo Co-op run: cheats on once, a release before each switch.
		bool robot_switches_in_solo_run( robot_rig_t& rig ) {
			const bool first    = rig.m_switch.request( ) && rig.m_controlled == 1 && rig.m_switch.cheats_on( );
			const bool second   = rig.m_switch.request( ) && rig.m_controlled == 0;
			const bool switched = rig.m_log == std::vector< std::string >{ "sv_cheats 1", "release", "in_forceuser 1",
			                                                               "release", "in_forceuser 0" };

			return first && second && switched;
		}

		// refused elsewhere, and a new map starts with the first robot.
		bool robot_switch_stays_off( robot_rig_t& rig ) {
			// another category in run mode, or no splitscreen: nothing.
			rig.m_log.clear( );
			rig.m_solo          = false;
			const bool not_solo = !rig.m_switch.request( );
			rig.m_mode          = run_mode_t::practice;
			const bool practice = rig.m_switch.request( ) && rig.m_controlled == 1;
			rig.m_loading       = true;
			const bool loading  = !rig.m_switch.request( ) && rig.m_controlled == 1;
			rig.m_splitscreen   = false;
			const bool alone    = !rig.m_switch.request( ) && rig.m_controlled == 1 &&
			                   rig.m_log == std::vector< std::string >{ "release", "in_forceuser 1" };

			// a coop map: the other robot lets go, the first one again, cheats stay; a single player map: cheats off.
			rig.m_log.clear( );
			rig.m_events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			const bool coop_load = rig.m_controlled == 0 && rig.m_cheats &&
			                       rig.m_log == std::vector< std::string >{ "release", "in_forceuser 0" };
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			const bool sp_load = !rig.m_cheats && !rig.m_switch.cheats_on( ) && rig.m_log.back( ) == "sv_cheats 0";

			return not_solo && practice && loading && alone && coop_load && sp_load;
		}

		// a level that starts again: the robot that isn't the player's own lets go of what it holds. beside a partner
		// that is the first, the player's second one goes on walking.
		bool other_robot_lets_go( ) {
			robot_rig_t rig;
			if( !install_robot_switch( rig ) )
				return false;

			rig.m_controlled = 1;
			rig.m_switch.level_restarts( );
			if( rig.m_log != std::vector< std::string >{ "release" } )
				return false;

			rig.m_log.clear( );
			rig.m_own = 1;
			rig.m_switch.level_restarts( );

			return rig.m_log.empty( );
		}

		// while a takeover's run plays: only over to the player's own robot, at the level's start.
		bool run_keeps_robots( ) {
			robot_rig_t rig;
			if( !install_robot_switch( rig ) )
				return false;

			rig.m_run_plays = true;
			if( rig.m_switch.request( ) || !rig.m_log.empty( ) )
				return false;

			rig.m_own = 1;
			return rig.m_switch.request( ) && rig.m_controlled == 1 && !rig.m_switch.request( );
		}

		// the Switch robot key: nothing out of splitscreen, and in run mode only with a Solo Co-op category.
		// it turns sv_cheats on once, releases held buttons before each switch and alternates in_forceuser; a
		// map that isn't coop puts sv_cheats back off.
		bool test_robot_switch( ) {
			robot_rig_t rig;

			// install it.
			if( !install_robot_switch( rig ) )
				return false;

			// when switching is refused.
			const bool refusals = coop::switch_refusal( false, false, run_mode_t::practice, true ) &&
			                      coop::switch_refusal( true, false, run_mode_t::run, false ) &&
			                      coop::switch_refusal( true, true, run_mode_t::practice, true ) &&
			                      !coop::switch_refusal( true, false, run_mode_t::practice, false ) &&
			                      !coop::switch_refusal( true, false, run_mode_t::run, true );

			return refusals && robot_switches_in_solo_run( rig ) && robot_switch_stays_off( rig ) &&
			       other_robot_lets_go( ) && run_keeps_robots( );
		}

		// what the view reads and what it ran.
		struct view_rig_t {
			Events                     m_events;
			Config                     m_config;
			coop::RemoteView           m_view;
			std::vector< std::string > m_log;
			bool                       m_demo{ };
		};

		// every command is logged.
		bool run_view_command( void* context, const char* command ) {
			static_cast< view_rig_t* >( context )->m_log.emplace_back( command );
			return true;
		}

		bool install_remote_view( view_rig_t& rig ) {
			// what the view reads.
			coop::remote_view_sources_t sources{ };
			sources.m_events  = &rig.m_events;
			sources.m_config  = &rig.m_config;
			sources.m_context = &rig;
			sources.m_run     = run_view_command;

			// demo playback from the rig.
			sources.m_demo = []( void* context ) { return static_cast< view_rig_t* >( context )->m_demo; };

			return rig.m_view.install( sources );
		}

		// held only while the row is on, again after anything that let go.
		bool view_held_when_on( view_rig_t& rig ) {
			const std::string  hold{ coop::RemoteView::hold_command };
			const setting_id_t setting = rig.m_config.find( coop::RemoteView::setting );

			// off: a coop map loads as stock.
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			rig.m_events.dispatch( level_start_event_t{ coop_map, 10 } );
			const bool stock = rig.m_log.empty( ) && !rig.m_view.held( );

			// on: held at once, and again at a restart and a respawn.
			const bool on = rig.m_config.set_toggle( setting, true ) && rig.m_view.held( ) &&
			                rig.m_log == std::vector< std::string >{ hold };
			rig.m_events.dispatch( restart_event_t{ coop_map, 20 } );
			rig.m_events.dispatch( player_spawn_event_t{ 1, 30 } );
			const bool again = rig.m_log == std::vector< std::string >{ hold, hold, hold } && rig.m_view.held( );

			// the Switch robot key let go of every button: held again.
			rig.m_view.reapply( );
			const bool reheld = rig.m_view.held( ) && rig.m_log.back( ) == hold && rig.m_log.size( ) == 4;

			// a savestate: a save or a failed load changes nothing; a load
			// that worked let go of every button, so it is held again.
			rig.m_log.clear( );
			rig.m_view.savestate_done( false, true );
			rig.m_view.savestate_done( true, false );
			const bool kept = rig.m_log.empty( ) && rig.m_view.held( );
			rig.m_view.savestate_done( true, true );
			const bool loaded = rig.m_view.held( ) && rig.m_log == std::vector< std::string >{ hold };

			return stock && on && again && reheld && kept && loaded;
		}

		// let go of outside coop, during a demo and with the row off.
		bool view_let_go( view_rig_t& rig ) {
			const std::string  hold{ coop::RemoteView::hold_command };
			const std::string  release{ coop::RemoteView::release_command };
			const setting_id_t setting = rig.m_config.find( coop::RemoteView::setting );

			// the level ends: let go; a single player map: nothing; a coop map: held.
			rig.m_log.clear( );
			rig.m_events.dispatch( level_end_event_t{ coop_map, 40 } );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro1" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro1", 1 } );
			const bool single = rig.m_log == std::vector< std::string >{ release } && !rig.m_view.held( );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro1", 2 } );
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			const bool level = rig.m_view.held( ) && rig.m_log.back( ) == hold;

			// a coop demo plays: not held.
			rig.m_log.clear( );
			rig.m_events.dispatch( level_end_event_t{ coop_map, 50 } );
			rig.m_demo = true;
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );
			rig.m_events.dispatch( level_start_event_t{ coop_map, 1 } );
			const bool demo = rig.m_log == std::vector< std::string >{ release } && !rig.m_view.held( );
			rig.m_demo      = false;
			rig.m_events.dispatch( map_loaded_event_t{ coop_map } );

			// off again: only the client's place is let go of, once.
			rig.m_log.clear( );
			const bool off = rig.m_config.set_toggle( setting, false ) && !rig.m_view.held( ) &&
			                 rig.m_log == std::vector< std::string >{ release };
			rig.m_events.dispatch( restart_event_t{ coop_map, 60 } );
			const bool stays_off = rig.m_log.size( ) == 1;

			// the status line.
			char line[ 120 ];
			rig.m_view.status( sdk::IN_REMOTE_VIEW, 0, line, sizeof( line ) );
			const bool status = text_is( line, "off, not held; remote view in the players' commands: 1 0" );

			return single && level && demo && off && stays_off && status;
		}

		// Always show partner's view, off by default: on, +remote_view is held with the client's own key place
		// in coop maps, again after anything that lets go (a restart, a spawn, the Switch robot key, a
		// savestate load), never in single player or a demo.
		bool test_remote_view( ) {
			view_rig_t rig;

			// install it.
			if( !install_remote_view( rig ) )
				return false;

			// a toggle in the Coop section, off by default.
			const setting_id_t    setting = rig.m_config.find( coop::RemoteView::setting );
			const setting_info_t* info    = rig.m_config.info( setting );
			const bool            row     = info && info->m_type == setting_type_t::toggle &&
			                 std::strcmp( info->m_section, "Coop" ) == 0 && !rig.m_config.toggle( setting );

			return row && view_held_when_on( rig ) && view_let_go( rig );
		}

		// ---- the host swap ---------------------------------------------------

		// the messages: both separators round trip; anything else is refused.
		bool test_swap_messages( ) {
			// a line's form, with spaces.
			char                 text[ 64 ];
			coop::swap_message_t message{ 7, coop::swap_asker_t::guest, coop::swap_step_t::accept,
			                              76561198000000001ull };
			const bool           line_holds = coop::format_swap_message( message, ' ', text, sizeof( text ) ) &&
			                        text_is( text, "7 g accept 76561198000000001" );

			// and reads back from its words.
			const char*          words[]{ "7", "g", "accept", "76561198000000001" };
			coop::swap_message_t parsed{ };
			const bool           parsed_line = coop::parse_swap_line( 4, words, parsed ) && parsed.m_request == 7 &&
			                         parsed.m_asker == coop::swap_asker_t::guest &&
			                         parsed.m_step == coop::swap_step_t::accept &&
			                         parsed.m_steam_id == 76561198000000001ull;

			// the setting's form, with dots, both ways.
			message                  = { 12, coop::swap_asker_t::host, coop::swap_step_t::go, 5 };
			const bool setting_holds = coop::format_swap_message( message, '.', text, sizeof( text ) ) &&
			                           text_is( text, "12.h.go.5" ) && coop::parse_swap_setting( text, parsed ) &&
			                           parsed.m_request == 12 && parsed.m_asker == coop::swap_asker_t::host &&
			                           parsed.m_step == coop::swap_step_t::go && parsed.m_steam_id == 5;

			// no request or no Steam account: nothing to send.
			const bool unsent = !coop::format_swap_message( { 0, coop::swap_asker_t::host, coop::swap_step_t::ask, 5 },
			                                                ' ', text, sizeof( text ) ) &&
			                    !coop::format_swap_message( { 1, coop::swap_asker_t::host, coop::swap_step_t::ask, 0 },
			                                                ' ', text, sizeof( text ) ) &&
			                    !coop::format_swap_message( message, ' ', text, 4 ) && text[ 0 ] == '\0';

			// bad words and bad settings don't parse.
			const char* wrong_step[]{ "7", "g", "maybe", "5" };
			const char* wrong_side[]{ "7", "x", "ask", "5" };
			const char* zero[]{ "0", "g", "ask", "5" };
			const char* sign[]{ "7", "g", "ask", "-5" };
			const char* huge[]{ "4294967296", "g", "ask", "5" };
			const bool  strict =
			    !coop::parse_swap_line( 4, wrong_step, parsed ) && !coop::parse_swap_line( 4, wrong_side, parsed ) &&
			    !coop::parse_swap_line( 4, zero, parsed ) && !coop::parse_swap_line( 4, sign, parsed ) &&
			    !coop::parse_swap_line( 4, huge, parsed ) && !coop::parse_swap_line( 3, words, parsed ) &&
			    !coop::parse_swap_line( 4, nullptr, parsed );
			const bool settings = !coop::parse_swap_setting( "0", parsed ) && !coop::parse_swap_setting( "", parsed ) &&
			                      !coop::parse_swap_setting( nullptr, parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask", parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask.5.1", parsed ) &&
			                      !coop::parse_swap_setting( "7.g.ask.5.", parsed ) &&
			                      !coop::parse_swap_setting( "7 g ask 5", parsed );

			return line_holds && parsed_line && setting_holds && unsent && strict && settings;
		}

		// two coop players and the stock session flow between them: the host's lines and the guest's
		// setting are the link, the match session and Steam's invites are the lobby. leaving disconnects a
		// player, and a host's server shutting down takes its guest out too.
		struct swap_world_t;

		struct swap_side_t {
			swap_world_t*                 m_world{ };
			swap_side_t*                  m_other{ };
			coop::HostSwap                m_swap;
			std::uint64_t                 m_id{ };
			coop_role_t                   m_role{ coop_role_t::none };
			coop_partner_t                m_partner{ coop_partner_t::p2sr };
			std::int32_t                  m_protocol{ coop_protocol };  // what this side tells its partner
			bool                          m_linked{ true };
			lobby_state_t                 m_lobby{ };
			char                          m_map[ 64 ]{ };
			std::string                   m_setting;  // its p2sr_coop_swap
			std::vector< std::string >    m_inbox;    // host lines not delivered yet
			std::vector< lobby_invite_t > m_invites;
			std::vector< std::string >    m_log;  // the session calls it made
			std::vector< std::string >    m_notices;
			bool                          m_host_fails{ };
			bool                          m_frozen{ };  // its game stopped: no frames, no answers
			bool                          m_freeze_on_leave{ };
			bool                          m_lingers{ };  // its player stays on the host's server after it left
			bool                          m_slow{ };     // its game never gets ready for a map
			bool                          m_bare{ };     // its loading screen can't show
			bool                          m_covered{ };  // its loading screen is up
			std::vector< std::int32_t >   m_steps;       // the steps the loading screen's bar went through

			// join a game in a role.
			void connect( coop_role_t role, std::uint64_t lobby, const char* map, const char* mode ) {
				m_role            = role;
				m_lobby           = { };
				m_lobby.m_role    = role == coop_role_t::host ? lobby_role_t::host : lobby_role_t::guest;
				m_lobby.m_phase   = lobby_phase_t::game;
				m_lobby.m_lobby   = lobby;
				m_lobby.m_partner = true;
				copy_text( m_lobby.m_partner_name, role == coop_role_t::host ? "Guest" : "Host" );
				copy_text( m_lobby.m_map, map );
				copy_text( m_lobby.m_mode, mode );
				copy_text( m_map, map );
			}

			// out of the session and at the menu.
			void drop( ) {
				m_role     = coop_role_t::none;
				m_lobby    = { };
				m_map[ 0 ] = '\0';
				m_inbox.clear( );
			}

			// whether it is in one.
			bool in_game( ) const {
				return m_role != coop_role_t::none;
			}

			// the partner this side sees.
			coop_partner_t seen_partner( bool together ) const {
				if( !in_game( ) )
					return coop_partner_t::none;

				return together ? m_partner : coop_partner_t::unknown;
			}

			// one frame, unless frozen.
			void frame( float seconds ) {
				if( m_frozen )
					return;

				// the host's lines arrive in order, a frame after they went out.
				const std::vector< std::string > lines = std::move( m_inbox );
				m_inbox.clear( );

				for( const std::string& line : lines ) {
					const std::vector< std::string > words     = split_words( line );
					std::vector< const char* >       arguments = as_arguments( words );

					m_swap.receive( static_cast< std::int32_t >( arguments.size( ) ), arguments.data( ) );
				}

				// what this side sees of the session.
				const bool         together = in_game( ) && m_other->in_game( ) && m_other->m_role != m_role;
				coop::swap_frame_t frame{ };
				frame.m_role            = m_role;
				frame.m_partner         = seen_partner( together );
				frame.m_protocol        = together && m_partner == coop_partner_t::p2sr ? m_other->m_protocol : 0;
				frame.m_linked          = m_linked;
				frame.m_partner_present = m_role == coop_role_t::host && ( together || m_other->m_lingers );
				frame.m_at_menu         = !in_game( );
				frame.m_map             = m_map;
				frame.m_lobby           = &m_lobby;
				frame.m_frame_time      = seconds;
				m_swap.frame( frame );
			}

			// connected as host.
			bool linked_host( ) const {
				return m_linked && m_role == coop_role_t::host && m_other->m_role == coop_role_t::guest &&
				       m_partner == coop_partner_t::p2sr;
			}

			// wired up after the world is.
			void install( );
		};

		struct swap_world_t {
			swap_side_t   m_host;  // hosts when the test starts
			swap_side_t   m_guest;
			std::uint64_t m_next_lobby{ 9000 };
			bool          m_drop_lines{ };  // host lines are lost

			// both already playing.
			swap_world_t( const char* mode = "coop_challenge", const char* map = coop_map ) {
				m_host.m_world = m_guest.m_world = this;
				m_host.m_other                   = &m_guest;
				m_guest.m_other                  = &m_host;
				m_host.m_id                      = 76561198000000001ull;
				m_guest.m_id                     = 76561198000000002ull;
				m_host.install( );
				m_guest.install( );
				const std::uint64_t lobby = m_next_lobby++;
				m_host.connect( coop_role_t::host, lobby, map, mode );
				m_guest.connect( coop_role_t::guest, lobby, map, mode );
				run( 1.0f );
			}

			// frames for both.
			void run( float seconds ) {
				for( float elapsed = 0.0f; elapsed < seconds; elapsed += 0.1f ) {
					m_host.frame( 0.1f );
					m_guest.frame( 0.1f );
				}
			}

			// who hosts the session the other one is a guest in.
			bool hosted_by( const swap_side_t& host ) const {
				const swap_side_t& guest = *host.m_other;
				return host.m_lobby.m_role == lobby_role_t::host && guest.m_lobby.m_role == lobby_role_t::guest &&
				       host.m_lobby.m_lobby && guest.m_lobby.m_lobby == host.m_lobby.m_lobby && host.m_lobby.m_partner;
			}

			// no swap going.
			bool idle( ) const {
				return m_host.m_swap.phase( ) == coop::swap_phase_t::idle &&
				       m_guest.m_swap.phase( ) == coop::swap_phase_t::idle;
			}
		};

		bool logged( const swap_side_t& side, const char* entry ) {
			for( const std::string& line : side.m_log ) {
				if( line == entry )
					return true;
			}

			return false;
		}

		// a host's line reaches its guest's inbox, unless lines are lost.
		bool send_swap_line( void* context, const char* message ) {
			auto& side = *static_cast< swap_side_t* >( context );
			if( !side.linked_host( ) )
				return false;

			if( !side.m_world->m_drop_lines )
				side.m_other->m_inbox.emplace_back( message );

			return true;
		}

		// the setting this side posts: only a linked player in a game can.
		bool post_swap_setting( void* context, const char* value ) {
			auto& side = *static_cast< swap_side_t* >( context );
			if( !side.in_game( ) || !side.m_linked )
				return false;

			side.m_setting = value;
			return true;
		}

		// the engine reads the guest's value only for a name the host has.
		const char* read_swap_setting( void* context ) {
			const auto& side = *static_cast< const swap_side_t* >( context );
			return side.linked_host( ) && !side.m_setting.empty( ) && !side.m_other->m_frozen
			           ? side.m_other->m_setting.c_str( )
			           : "";
		}

		// leaving the session.
		bool leave_session( void* context ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "leave" );

			if( side.m_lobby.m_role == lobby_role_t::none )
				return false;

			// a host's server shuts down: its guest is out too.
			swap_side_t& other = *side.m_other;
			if( side.m_lobby.m_role == lobby_role_t::host && other.m_lobby.m_lobby == side.m_lobby.m_lobby )
				other.drop( );
			else if( side.m_lobby.m_role == lobby_role_t::guest && other.m_lobby.m_lobby == side.m_lobby.m_lobby )
				other.m_lobby.m_partner = false;

			side.drop( );
			side.m_frozen = side.m_frozen || side.m_freeze_on_leave;

			return true;
		}

		// off the server, the session stays: a host's server shuts down
		// and takes its guest out of the map too.
		bool disconnect_side( void* context ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "disconnect" );

			if( side.m_role == coop_role_t::host && side.m_other->m_role == coop_role_t::guest )
				side.m_other->m_role = coop_role_t::none;

			side.m_role = coop_role_t::none;
			return true;
		}

		// hosting a new session.
		bool host_session( void* context, const char* map, lobby_mode_t mode ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.push_back( std::string( "host " ) + map +
			                      ( mode == lobby_mode_t::campaign ? " campaign" : " challenge" ) );

			if( side.m_host_fails || side.m_frozen || side.m_lobby.m_role != lobby_role_t::none )
				return false;

			side.m_lobby         = { };
			side.m_lobby.m_role  = lobby_role_t::host;
			side.m_lobby.m_phase = lobby_phase_t::lobby;
			side.m_lobby.m_lobby = side.m_world->m_next_lobby++;
			copy_text( side.m_lobby.m_map, map );
			copy_text( side.m_lobby.m_mode, mode == lobby_mode_t::campaign ? "coop" : "coop_challenge" );

			return true;
		}

		// inviting the partner.
		bool invite_partner( void* context, std::uint64_t friend_id ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.emplace_back( "invite" );

			if( side.m_lobby.m_role != lobby_role_t::host || friend_id != side.m_other->m_id )
				return false;

			side.m_other->m_invites.push_back( { side.m_id, side.m_lobby.m_lobby, "Partner" } );
			return true;
		}

		// joining the partner's session.
		bool join_session( void* context, std::uint64_t lobby ) {
			auto&        side  = *static_cast< swap_side_t* >( context );
			swap_side_t& other = *side.m_other;
			side.m_log.emplace_back( "join" );

			if( other.m_frozen || other.m_lobby.m_role != lobby_role_t::host || other.m_lobby.m_lobby != lobby )
				return false;

			side.m_lobby                  = other.m_lobby;
			side.m_lobby.m_role           = lobby_role_t::guest;
			side.m_lobby.m_partner        = true;
			other.m_lobby.m_partner       = true;
			other.m_lobby.m_partner_ready = !side.m_slow;

			return true;
		}

		// the hosted session's map: both are in it, as the game does it.
		bool start_session( void* context ) {
			auto& side = *static_cast< swap_side_t* >( context );
			side.m_log.push_back( std::string( "start " ) + side.m_lobby.m_map );

			if( side.m_lobby.m_role != lobby_role_t::host || !side.m_lobby.m_partner_ready )
				return false;

			const lobby_state_t lobby = side.m_lobby;
			side.connect( coop_role_t::host, lobby.m_lobby, lobby.m_map, lobby.m_mode );
			side.m_other->connect( coop_role_t::guest, lobby.m_lobby, lobby.m_map, lobby.m_mode );

			return true;
		}

		// the loading screen comes up, and its bar follows the steps.
		bool cover_side( void* context, const char* map, std::int32_t step ) {
			auto& side = *static_cast< swap_side_t* >( context );
			if( side.m_bare )
				return false;

			if( !side.m_covered )
				side.m_log.push_back( std::string( "cover " ) + map );

			if( side.m_steps.empty( ) || side.m_steps.back( ) != step )
				side.m_steps.push_back( step );

			side.m_covered = true;
			return true;
		}

		void uncover_side( void* context ) {
			auto& side     = *static_cast< swap_side_t* >( context );
			side.m_covered = false;
			side.m_log.emplace_back( side.in_game( ) ? "uncover in the map" : "uncover" );
		}

		// the invites waiting.
		std::size_t waiting_invites( void* context, lobby_invite_t* out, std::size_t capacity ) {
			const auto& side  = *static_cast< const swap_side_t* >( context );
			std::size_t count = 0;
			for( ; count < capacity && count < side.m_invites.size( ); ++count )
				out[ count ] = side.m_invites[ count ];

			return count;
		}

		void swap_side_t::install( ) {
			coop::swap_actions_t actions{ };
			actions.m_context = this;
			actions.m_send    = send_swap_line;

			actions.m_post = post_swap_setting;

			actions.m_read = read_swap_setting;

			// its Steam id, and a note that its run ended.
			actions.m_steam_id = []( void* context ) { return static_cast< const swap_side_t* >( context )->m_id; };
			actions.m_end_run  = []( void* context ) {
                static_cast< swap_side_t* >( context )->m_log.emplace_back( "end run" );
			};

			actions.m_leave = leave_session;

			actions.m_disconnect = disconnect_side;

			actions.m_host = host_session;

			actions.m_invite = invite_partner;

			actions.m_join = join_session;

			actions.m_invites = waiting_invites;

			actions.m_start = start_session;

			actions.m_cover = cover_side;

			actions.m_uncover = uncover_side;

			// notices are kept.
			actions.m_notice = []( void* context, const char* text ) {
				static_cast< swap_side_t* >( context )->m_notices.emplace_back( text );
			};

			// opening the lobby screen is only logged.
			actions.m_hosting = []( void* context ) {
				static_cast< swap_side_t* >( context )->m_log.emplace_back( "lobby" );
			};

			m_swap.set_actions( actions );
		}

		// whether a side left its server and then its session: the disconnect first, while the session still
		// carries it.
		bool left_server( const std::vector< std::string >& log ) {
			const auto off = std::find( log.begin( ), log.end( ), "disconnect" );
			return off != log.end( ) && std::find( off, log.end( ), "leave" ) != log.end( );
		}

		// the host presses Swap host, then the guest does: the guest hosts a new session on the same chamber
		// and the former host joins it, through the session's own calls only, and the host's run ends.
		bool test_swap_host_asks( ) {
			swap_world_t world;
			// the entry is offered to the host.
			coop::swap_view_t view{ };
			world.m_host.m_swap.view( view );
			const bool offered = view.m_shown && view.m_can_act && text_is( view.m_title, "Swap host" ) &&
			                     !world.m_host.m_swap.unavailable( )[ 0 ];

			// the host asks.
			const bool asked = world.m_host.m_swap.act( ) && world.m_host.m_swap.phase( ) == coop::swap_phase_t::asking;
			// the guest is told to press it too, and does.
			world.run( 0.5f );
			world.m_guest.m_swap.view( view );
			const bool prompt = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked && view.m_can_act &&
			                    text_is( view.m_title, "Swap host" ) &&
			                    std::string( view.m_note ).find( "pressed it" ) != std::string::npos &&
			                    !world.m_guest.m_notices.empty( ) &&
			                    world.m_guest.m_notices.back( ).find( "press Swap host" ) != std::string::npos;
			world.m_host.m_swap.view( view );
			const bool waiting = text_is( view.m_title, "Cancel host swap" ) &&
			                     std::string( view.m_note ).find( "press Swap host too" ) != std::string::npos;
			const bool accepted = world.m_guest.m_swap.act( ) &&
			                      world.m_guest.m_swap.phase( ) == coop::swap_phase_t::agreed;
			world.run( 5.0f );

			// the guest hosts now.
			const bool swapped = world.idle( ) && world.hosted_by( world.m_guest ) &&
			                     std::string( world.m_guest.m_lobby.m_map ) == coop_map &&
			                     std::string( world.m_guest.m_lobby.m_mode ) == "coop_challenge";
			const bool stock = logged( world.m_host, "end run" ) && logged( world.m_host, "leave" ) &&
			                   logged( world.m_host, "join" ) && logged( world.m_guest, "leave" ) &&
			                   logged( world.m_guest, "host mp_coop_doors challenge" ) &&
			                   logged( world.m_guest, "invite" ) && logged( world.m_guest, "start mp_coop_doors" ) &&
			                   !logged( world.m_host, "host mp_coop_doors challenge" );
			const bool ids = world.m_host.m_swap.partner_id( ) == world.m_guest.m_id &&
			                 world.m_guest.m_swap.partner_id( ) == world.m_host.m_id;

			// both left the old server.
			const bool disconnect = left_server( world.m_guest.m_log ) && left_server( world.m_host.m_log );
			return offered && asked && prompt && waiting && accepted && swapped && stock && ids && disconnect;
		}

		// a host line reaches the guest as a command the host's server ran, and while it runs the engine
		// refuses a queued disconnect: the guest only takes the line in and acts on it at its next frame.
		bool test_swap_line_heard_next_frame( ) {
			swap_world_t world;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );

			// the host reads the guest's yes and says go.
			for( std::int32_t frame = 0; frame < 10 && world.m_guest.m_inbox.empty( ); ++frame )
				world.m_host.frame( 0.1f );

			// one message waits.
			if( world.m_guest.m_inbox.size( ) != 1 )
				return false;

			// hand it over by hand.
			const std::vector< std::string > words     = split_words( world.m_guest.m_inbox.front( ) );
			std::vector< const char* >       arguments = as_arguments( words );
			world.m_guest.m_inbox.clear( );

			// the guest takes the line in but does nothing yet.
			const bool taken   = world.m_guest.m_swap.receive( static_cast< std::int32_t >( arguments.size( ) ),
			                                                   arguments.data( ) );
			const bool waiting = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::agreed &&
			                     !logged( world.m_guest, "leave" ) && !logged( world.m_guest, "disconnect" );

			// the next frame it disconnects; once it is off the server it
			// closes its session.
			world.m_guest.frame( 0.1f );
			const bool off = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::hosting &&
			                 logged( world.m_guest, "disconnect" ) && !logged( world.m_guest, "leave" );
			world.m_guest.frame( 0.1f );
			const bool closed = logged( world.m_guest, "leave" );

			return taken && waiting && off && closed;
		}

		// whether the loading screen was up from before this side left until the map, with its lobby closed and its bar
		// only going up.
		bool saw_only_loading( const swap_side_t& side ) {
			const auto& log    = side.m_log;
			const auto  cover  = std::find( log.begin( ), log.end( ), "cover mp_coop_doors" );
			const auto  off    = std::find( log.begin( ), log.end( ), "disconnect" );
			const bool  before = cover < off && off != log.end( );

			const auto& steps = side.m_steps;
			const bool  rose  = !steps.empty( ) && steps.front( ) == 0 && steps.back( ) >= 3 &&
			                  std::is_sorted( steps.begin( ), steps.end( ) );

			return before && log.back( ) == "uncover in the map" && !side.m_covered && !logged( side, "lobby" ) && rose;
		}

		// once both pressed, each sees one loading screen until the map runs again: no lobby and no word in between.
		bool test_swap_is_one_load( ) {
			checks_t     all;
			swap_world_t world;
			world.m_host.m_swap.act( );
			world.run( 0.5f );

			world.m_host.m_notices.clear( );
			world.m_guest.m_notices.clear( );
			world.m_guest.m_swap.act( );
			world.run( 5.0f );

			all( world.idle( ) && world.hosted_by( world.m_guest ) );
			all( world.m_host.in_game( ) && world.m_guest.in_game( ) );
			all( saw_only_loading( world.m_host ) && saw_only_loading( world.m_guest ) );
			all( world.m_host.m_notices.empty( ) && world.m_guest.m_notices.empty( ) );
			all( text_is( world.m_guest.m_swap.result( ), "You host now and Host joined you" ) );

			return all.m_passed;
		}

		// without the client's loading screen both hear what goes on, and the map still starts by itself.
		bool test_swap_without_cover( ) {
			swap_world_t world;
			world.m_host.m_bare = world.m_guest.m_bare = true;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );
			world.run( 5.0f );

			const bool told = world.m_guest.m_notices.back( ) == "You host now and Host joined you" &&
			                  world.m_host.m_notices.back( ) == "Guest hosts now and you joined them";

			return told && world.idle( ) && world.hosted_by( world.m_guest ) && world.m_guest.in_game( ) &&
			       logged( world.m_guest, "lobby" );
		}

		// the partner's game never gets ready: the loading screen goes, the lobby is there, and the player reads why.
		bool test_swap_never_starts( ) {
			checks_t     all;
			swap_world_t world;
			world.m_host.m_slow = true;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );

			world.run( coop::HostSwap::hidden_seconds - 1.0f );
			all( world.m_host.m_covered && world.m_guest.m_covered && !logged( world.m_guest, "lobby" ) );

			world.run( 3.0f );
			all( !world.m_host.m_covered && !world.m_guest.m_covered && logged( world.m_guest, "lobby" ) );

			world.run( coop::HostSwap::start_seconds );
			all( world.idle( ) && world.hosted_by( world.m_guest ) && !world.m_guest.in_game( ) );
			all( world.m_guest.m_notices.back( ).find( "start it from the coop lobby" ) != std::string::npos );
			all( world.m_host.m_notices.back( ) == "Guest hosts now and you joined them" );

			return all.m_passed;
		}

		// the guest asks for a campaign session, the host accepts: the new
		// session plays the same map, in the campaign.
		bool test_swap_guest_asks( ) {
			swap_world_t world( "coop", "mp_coop_paint_conversion" );
			// the guest asks and the host is prompted.
			coop::swap_view_t view{ };
			world.m_guest.m_swap.view( view );
			const bool offered = view.m_shown && view.m_can_act && !world.m_guest.m_swap.unavailable( )[ 0 ];
			const bool asked   = world.m_guest.m_swap.ask( ) &&
			                   world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asking;
			world.run( 0.5f );
			const bool prompt = world.m_host.m_swap.phase( ) == coop::swap_phase_t::asked;

			// a second ask while one runs is refused.
			const bool once     = !world.m_guest.m_swap.ask( );
			const bool accepted = world.m_host.m_swap.accept( );
			world.run( 5.0f );

			// the guest hosts the new session.
			const bool swapped = world.idle( ) && world.hosted_by( world.m_guest ) &&
			                     std::string( world.m_guest.m_lobby.m_map ) == "mp_coop_paint_conversion" &&
			                     std::string( world.m_guest.m_lobby.m_mode ) == "coop";

			return offered && asked && prompt && once && accepted && swapped &&
			       logged( world.m_guest, "host mp_coop_paint_conversion campaign" ) &&
			       logged( world.m_host, "end run" );
		}

		// both ask at once: that is both agreeing, and one swap runs.
		bool test_swap_both_ask( ) {
			swap_world_t world;
			const bool   asked = world.m_host.m_swap.ask( ) && world.m_guest.m_swap.ask( );
			world.run( 5.0f );

			return asked && world.idle( ) && world.hosted_by( world.m_guest );
		}

		// a player who pressed Swap host presses it again: it's withdrawn on
		// both sides and nobody leaves. the same press then works again.
		bool test_swap_withdrawn( ) {
			swap_world_t world;
			// the host presses twice.
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			const bool host_withdrew = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked &&
			                           world.m_host.m_swap.act( );
			world.run( 1.0f );
			const bool first = host_withdrew && world.idle( ) && world.hosted_by( world.m_host ) &&
			                   !std::string( world.m_guest.m_swap.result( ) ).empty( );

			// the guest presses twice.
			world.m_guest.m_swap.act( );
			world.run( 0.5f );
			const bool guest_withdrew = world.m_host.m_swap.phase( ) == coop::swap_phase_t::asked &&
			                            world.m_guest.m_swap.act( );
			world.run( 1.0f );
			const bool second = guest_withdrew && world.idle( ) && world.hosted_by( world.m_host );
			const bool kept   = !logged( world.m_host, "leave" ) && !logged( world.m_guest, "leave" ) &&
			                  !logged( world.m_host, "end run" );

			// pressed by both after all: the swap runs.
			world.m_guest.m_swap.act( );
			world.run( 0.5f );
			world.m_host.m_swap.act( );
			world.run( 5.0f );

			return first && second && kept && world.idle( ) && world.hosted_by( world.m_guest );
		}

		// a savestate takes the host's copy of the guest's setting back: the old ask there is no new one, and
		// the guest's next is.
		bool test_swap_after_savestate( ) {
			swap_world_t world;

			// the guest asked, and withdrew it.
			world.m_guest.m_swap.act( );
			const std::string old_ask = world.m_guest.m_setting;
			world.run( 0.5f );
			world.m_guest.m_swap.act( );
			world.run( 1.0f );
			const bool withdrawn = world.idle( ) && world.m_guest.m_setting != old_ask;

			// the host loads a savestate from in between.
			world.m_guest.m_setting = old_ask;
			world.m_host.m_swap.savestate_loaded( );
			world.run( 1.0f );
			const bool quiet = world.idle( );

			world.m_guest.m_swap.act( );
			world.run( 0.5f );

			return withdrawn && quiet && world.m_host.m_swap.phase( ) == coop::swap_phase_t::asked;
		}

		// no entry, or a greyed one that says why.
		bool entry_refused( const coop::swap_view_t& view, bool shown ) {
			return shown ? view.m_shown && !view.m_can_act && !view.m_waiting && text_is( view.m_title, "Swap host" ) &&
			                   view.m_note[ 0 ]
			             : !view.m_shown;
		}

		// the swap is offered to neither side and an ask is refused.
		bool swap_refused( swap_world_t& world, bool shown ) {
			coop::swap_view_t host{ };
			coop::swap_view_t guest{ };
			world.m_host.m_swap.view( host );
			world.m_guest.m_swap.view( guest );

			return entry_refused( host, shown ) && entry_refused( guest, shown ) &&
			       world.m_host.m_swap.unavailable( )[ 0 ] && !world.m_host.m_swap.ask( ) &&
			       !world.m_guest.m_swap.ask( ) && world.m_host.m_inbox.empty( ) && world.m_guest.m_inbox.empty( );
		}

		// a partner, a client or a setting that can't swap.
		bool swap_refused_by_partner( ) {
			// no swap with a stock partner.
			swap_world_t stock;
			stock.m_host.m_partner = stock.m_guest.m_partner = coop_partner_t::stock;
			stock.run( 0.2f );
			const bool stock_holds = swap_refused( stock, false ) &&
			                         stock.m_host.m_swap.blocker( ) == coop::swap_blocker_t::stock_partner;

			// nor in splitscreen.
			swap_world_t splitscreen;
			splitscreen.m_host.m_partner = splitscreen.m_guest.m_partner = coop_partner_t::splitscreen;
			splitscreen.run( 0.2f );
			const bool splitscreen_holds = swap_refused( splitscreen, false );

			// nor with an older client.
			swap_world_t older;
			older.m_host.m_protocol = older.m_guest.m_protocol = 1;
			older.run( 0.2f );
			coop::swap_view_t older_view{ };
			older.m_host.m_swap.view( older_view );
			const bool older_holds =
			    swap_refused( older, true ) &&
			    text_is( older.m_host.m_swap.unavailable( ), "the partner's client is older and can't swap hosts" ) &&
			    text_is( older_view.m_note, "Your partner's client is too old to swap hosts: they need to update it" );

			// this player's Coop link row off: the entry says to turn it on.
			swap_world_t off;
			off.m_host.m_linked = off.m_guest.m_linked = false;
			off.run( 0.2f );
			coop::swap_view_t off_view{ };
			off.m_guest.m_swap.view( off_view );
			const bool off_holds = swap_refused( off, true ) &&
			                       text_is( off_view.m_note, "Needs Share timer and splits (Settings > Coop)" );

			return stock_holds && splitscreen_holds && older_holds && off_holds;
		}

		// a client that can't swap itself, because its rows are off or because its lobby or link couldn't start, which
		// leaves the swap without actions: greyed with what it needs in online coop, no entry where a swap never can be.
		bool swap_refused_by_client( bool rows_on ) {
			const auto why = rows_on ? coop::swap_blocker_t::incomplete : coop::swap_blocker_t::off;
			checks_t   all;

			const struct {
				coop_role_t    m_role;
				coop_partner_t m_partner;
				bool           m_shown;
			} places[]{
			    { coop_role_t::none, coop_partner_t::none, false },
			    { coop_role_t::host, coop_partner_t::splitscreen, false },
			    { coop_role_t::host, coop_partner_t::stock, false },
			    { coop_role_t::guest, coop_partner_t::stock, false },
			    { coop_role_t::host, coop_partner_t::unknown, true },
			    { coop_role_t::host, coop_partner_t::p2sr, true },
			    { coop_role_t::guest, coop_partner_t::p2sr, true },
			};

			for( const auto& place : places ) {
				coop::HostSwap swap;
				swap.set_enabled( rows_on );

				coop::swap_frame_t frame{ };
				frame.m_role    = place.m_role;
				frame.m_partner = place.m_partner;
				frame.m_map     = coop_map;
				swap.frame( frame );

				coop::swap_view_t view{ };
				swap.view( view );
				all( entry_refused( view, place.m_shown ) && !swap.ask( ) );

				if( place.m_shown )
					all( swap.blocker( ) == why &&
					     text_is( view.m_note,
					              "Needs the client's coop lobby and Share timer and splits (Settings > Coop)" ) );
			}

			return all.m_passed;
		}

		// no session to swap through, or a partner not yet known.
		bool swap_refused_by_session( ) {
			// a session the lobby doesn't know (the game's own console map):
			// nothing to swap through.
			swap_world_t unknown;
			unknown.m_host.m_lobby.m_role = unknown.m_guest.m_lobby.m_role = lobby_role_t::none;
			unknown.run( 0.2f );
			const bool unknown_holds = swap_refused( unknown, true ) &&
			                           unknown.m_host.m_swap.blocker( ) == coop::swap_blocker_t::no_session;

			// a partner whose client isn't known yet: greyed while the
			// client finds out, offered once it knows.
			swap_world_t checking;
			checking.m_host.m_partner = checking.m_guest.m_partner = coop_partner_t::unknown;
			checking.run( 0.2f );
			const bool checking_greyed = swap_refused( checking, true ) &&
			                             checking.m_guest.m_swap.blocker( ) == coop::swap_blocker_t::unknown;
			checking.m_host.m_partner = checking.m_guest.m_partner = coop_partner_t::p2sr;
			checking.run( 0.2f );
			coop::swap_view_t checked{ };
			checking.m_guest.m_swap.view( checked );
			const bool checking_holds = checking_greyed && checked.m_shown && checked.m_can_act;

			return unknown_holds && checking_holds;
		}

		// a stock partner, an older client, splitscreen or the link off: no swap, and an ask is refused. with
		// a stock partner or in splitscreen there is no entry; elsewhere in online coop it is greyed with why.
		bool test_swap_stock_partner( ) {
			return swap_refused_by_partner( ) && swap_refused_by_session( );
		}

		// the coop lobby or the link switched off, or unable to start.
		bool test_swap_client_off( ) {
			return swap_refused_by_client( false ) && swap_refused_by_client( true );
		}

		// a side's entry and what it says with it.
		std::string entry_note( const swap_side_t& side ) {
			coop::swap_view_t view{ };
			side.m_swap.view( view );

			return view.m_note;
		}

		// the partner's name isn't known: every message says "your partner", with a capital letter only where a sentence
		// starts with it.
		bool test_swap_nameless_partner( ) {
			checks_t     all;
			swap_world_t world;
			world.m_host.m_lobby.m_partner_name[ 0 ] = world.m_guest.m_lobby.m_partner_name[ 0 ] = '\0';
			world.run( 0.2f );
			all( entry_note( world.m_host ) == "Your partner hosts instead once you both press it" );
			all( entry_note( world.m_guest ) == "You host instead once you and your partner press it" );

			// the host asks, and the guest agrees.
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			all( entry_note( world.m_host ) == "Waiting for your partner to press Swap host too" );
			all( entry_note( world.m_guest ) == "Your partner pressed it: press it too and you host. The run ends" );

			world.m_guest.m_swap.act( );
			world.run( 5.0f );
			all( world.hosted_by( world.m_guest ) );

			// what both were told on the way.
			for( const swap_side_t* side : { &world.m_host, &world.m_guest } ) {
				all( !side->m_notices.empty( ) );

				for( const std::string& notice : side->m_notices )
					all( notice.find( "Your partner", 1 ) == std::string::npos && notice.rfind( "your partner", 0 ) != 0 );
			}

			return all.m_passed;
		}

		// the partner never presses Swap host: the press lapses, the asker gives up a little later and nobody
		// leaves. a guest that agreed and never got go gives up too.
		bool test_swap_timeout( ) {
			swap_world_t world;
			// an ask nobody answers lapses.
			world.m_host.m_swap.ask( );
			world.run( coop::HostSwap::answer_seconds - 1.0f );
			const bool still = world.m_guest.m_swap.phase( ) == coop::swap_phase_t::asked;
			world.run( 2.0f );
			const bool answered = still && world.idle( ) && world.hosted_by( world.m_host );

			// the guest's answer never reaches the host (its game froze after
			// agreeing): the host gives up, the guest gave up first.
			world.m_host.m_swap.ask( );
			world.run( 0.5f );
			world.m_guest.m_swap.accept( );
			world.m_guest.m_frozen = true;
			world.run( coop::HostSwap::ask_seconds + 1.0f );
			const bool host_gave_up = world.m_host.m_swap.phase( ) == coop::swap_phase_t::idle;
			world.m_guest.m_frozen  = false;
			world.run( coop::HostSwap::go_seconds + 1.0f );

			return answered && host_gave_up && world.idle( ) && world.hosted_by( world.m_host ) &&
			       !logged( world.m_host, "leave" ) && !logged( world.m_guest, "leave" );
		}

		// the guest left, but its disconnect never reached the host's server,
		// which still shows its player: the host leaves by itself after
		// handover_seconds and the swap finishes.
		bool test_swap_host_leaves_without_drop( ) {
			swap_world_t world;
			world.m_guest.m_lingers = true;
			world.m_host.m_swap.act( );
			world.run( 0.5f );
			world.m_guest.m_swap.act( );
			world.run( coop::HostSwap::handover_seconds + 1.0f );
			const bool left = logged( world.m_host, "disconnect" ) && logged( world.m_host, "leave" );
			world.run( 5.0f );

			return left && world.idle( ) && world.hosted_by( world.m_guest ) && logged( world.m_host, "join" );
		}

		// the link failing half way never leaves anyone without a host.
		bool test_swap_link_drop( ) {
			// before go: the link going off calls the swap off on both sides.
			swap_world_t before;
			before.m_host.m_swap.ask( );
			before.run( 0.5f );
			before.m_host.m_linked = before.m_guest.m_linked = false;
			before.run( 0.5f );
			const bool before_holds = before.idle( ) && before.hosted_by( before.m_host ) &&
			                          !logged( before.m_guest, "leave" );

			// go is lost: the host leaves anyway and its server takes the guest
			// out; nobody's session comes, so the former host hosts again and
			// the guest takes its invite.
			swap_world_t lost;
			lost.m_host.m_swap.ask( );
			lost.run( 0.5f );
			lost.m_guest.m_swap.accept( );
			lost.m_drop_lines = true;
			lost.run( coop::HostSwap::handover_seconds + coop::HostSwap::invite_seconds + 10.0f );
			const bool lost_holds = lost.idle( ) && lost.hosted_by( lost.m_host ) && logged( lost.m_host, "leave" ) &&
			                        logged( lost.m_guest, "join" ) &&
			                        !logged( lost.m_guest, "host mp_coop_doors challenge" );

			// the guest left but can't create the session: the former host
			// hosts again and invites it back.
			swap_world_t failed;
			failed.m_guest.m_host_fails = true;
			failed.m_host.m_swap.ask( );
			failed.run( 0.5f );
			failed.m_guest.m_swap.accept( );
			failed.run( coop::HostSwap::invite_seconds + 10.0f );
			const bool failed_holds = failed.idle( ) && failed.hosted_by( failed.m_host ) &&
			                          logged( failed.m_host, "host mp_coop_doors challenge" ) &&
			                          logged( failed.m_host, "invite" ) && logged( failed.m_guest, "join" );

			// the guest's game stops as it leaves: the former host hosts again,
			// invites it, and keeps hosting.
			swap_world_t gone;
			gone.m_host.m_swap.ask( );
			gone.run( 0.5f );
			gone.m_guest.m_freeze_on_leave = true;
			gone.m_guest.m_swap.accept( );
			gone.run( 1.0f );
			const bool left = !gone.m_guest.in_game( ) && gone.m_guest.m_frozen;
			gone.run( coop::HostSwap::invite_seconds + coop::HostSwap::join_seconds + 5.0f );
			const bool gone_holds = left && gone.m_host.m_swap.phase( ) == coop::swap_phase_t::idle &&
			                        gone.m_host.m_lobby.m_role == lobby_role_t::host && logged( gone.m_host, "invite" );

			return before_holds && lost_holds && failed_holds && gone_holds;
		}

		constexpr test_t tests[]{
		    { "coop robot switch", test_robot_switch },
		    { "coop remote view", test_remote_view },
		    { "coop swap messages", test_swap_messages },
		    { "coop swap host asks", test_swap_host_asks },
		    { "coop swap is one load", test_swap_is_one_load },
		    { "coop swap without cover", test_swap_without_cover },
		    { "coop swap never starts", test_swap_never_starts },
		    { "coop swap line heard next frame", test_swap_line_heard_next_frame },
		    { "coop swap host leaves without drop", test_swap_host_leaves_without_drop },
		    { "coop swap guest asks", test_swap_guest_asks },
		    { "coop swap both ask", test_swap_both_ask },
		    { "coop swap withdrawn", test_swap_withdrawn },
		    { "coop swap after savestate", test_swap_after_savestate },
		    { "coop swap stock partner", test_swap_stock_partner },
		    { "coop swap client off", test_swap_client_off },
		    { "coop swap nameless partner", test_swap_nameless_partner },
		    { "coop swap timeout", test_swap_timeout },
		    { "coop swap link drop", test_swap_link_drop },
		};
	}

	test_table_t coop_swap_tests( ) noexcept {
		return make_table( tests );
	}
}
