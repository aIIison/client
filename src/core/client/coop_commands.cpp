#include "coop_part.h"

#include "command_arguments.h"
#include "console.h"
#include "feature_table.h"
#include "game_part.h"
#include "run/run_mode.h"
#include "screen_input.h"
#include "shell.h"
#include "text.h"
#include "ticks.h"
#include "visuals/splitscreen_fullscreen.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	namespace {
		// -- Solo Co-op and the host swap --

		// p2sr_switch_robot: what the Switch robot bind runs.
		void switch_robot_command( const sdk::CCommand& ) {
			if( !g_client.coop( ).m_robot_switch.request( ) )
				return;

			// the view follows the controls: this runs after the switch, which is queued before it.
			if( g_client.get< SplitscreenFullscreen >( ).on( ) )
				g_client.run_command( SplitscreenFullscreen::relayout_command );
		}

		// p2sr_coop_swap_host: the pause menu's Swap host as a command to bind. the swap
		// starts once both players pressed it; pressed again while waiting, it withdraws.
		void coop_swap_host_command( const sdk::CCommand& ) {
			coop::HostSwap& swap = g_client.coop( ).m_host_swap;
			const char*     why  = swap.unavailable( );
			const bool      idle = swap.phase( ) == coop::swap_phase_t::idle;

			// can it start at all?
			if( idle && why[ 0 ] ) {
				console_print( "[p2sr] swap host isn't offered: %s\n", why );
				return;
			}

			// press it.
			if( !swap.act( ) ) {
				console_print( "[p2sr] swap host: a swap is already under way\n" );
				return;
			}

			// say what it waits for.
			coop::swap_view_t view{ };
			swap.view( view );
			console_print( "[p2sr] %s: %s\n", view.m_title, view.m_note );
		}

		// -- the coop lobby --

		void act_on_lobby( const sdk::CCommand& command ) {
			coop_lobby::CoopLobbyScreen& lobby = g_client.coop( ).m_coop_lobby;

			// hosts the chamber.
			if( argument_is( command, 1, "open" ) ) {
				const char* map    = command.ArgC( ) > 2 ? command.Arg( 2 ) : nullptr;
				const bool  opened = g_client.feature_active( feature_t::coop_lobby ) && lobby.open( map );

				console_print( opened ? "[p2sr] coop lobby: open\n" : "[p2sr] coop lobby: couldn't open\n" );
				return;
			}

			// closes the screen and keeps the session.
			if( argument_is( command, 1, "close" ) ) {
				lobby.close( );
				return;
			}

			// leaves the session.
			if( argument_is( command, 1, "leave" ) ) {
				lobby.leave( );
				return;
			}

			// what the player's saved values say of the coop maps and taunts.
			if( argument_is( command, 1, "saved" ) ) {
				g_client.coop( ).m_match_lobby.print_saved(
				    []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );
				return;
			}

			// the main button.
			if( argument_is( command, 1, "start" ) )
				console_print( lobby.primary( ) ? "[p2sr] coop lobby: started\n"
				                                : "[p2sr] coop lobby: couldn't start\n" );
		}

		void print_lobby( ) {
			const coop_lobby::CoopLobbyScreen& lobby = g_client.coop( ).m_coop_lobby;

			// the match session.
			g_client.coop( ).m_match_lobby.print_status(
			    []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );

			// how many friends the invite list has, and how many show their picture.
			unsigned pictures{ };

			for( std::size_t row = 0; row < lobby.friend_count( ); ++row ) {
				if( lobby.friend_avatar( row )[ 0 ] )
					++pictures;
			}

			console_print( "[p2sr] coop lobby invite list: %u friends, %u with a picture\n",
			               static_cast< unsigned >( lobby.friend_count( ) ), pictures );

			// the screen.
			console_print( "[p2sr] coop lobby screen: %s%s\n", lobby.showing( ) ? "open" : "closed",
			               lobby.returning( ) ? ", on the way back" : "" );
			lobby.print_status( &console_print_line, nullptr );
		}

		// p2sr_coop_lobby [open [map]|close|leave|start|saved]: the action, then the lobby's
		// state (tests/game/coop_lobby.cfg, coop_partner_left.cfg).
		void coop_lobby_command( const sdk::CCommand& command ) {
			act_on_lobby( command );
			print_lobby( );
		}

		// -- the recorded partner, for the tests --

		void print_gate( const demos::gate_t& gate, std::int32_t run_start ) {
			// when, counted from the run's start.
			const std::int32_t open    = gate.m_open - run_start;
			const double       seconds = static_cast< double >( open ) / static_cast< double >( ticks_per_second );
			const vector_t&    at      = gate.m_position;

			// which demos saw it.
			const char* blue   = ( gate.m_seen & demos::seen_by_blue ) ? "blue " : "";
			const char* orange = ( gate.m_seen & demos::seen_by_orange ) ? "orange" : "";

			console_print( "[p2sr] partner gate: %s %s open %d (%d into the run, %.2f s) close %d at %.0f "
			               "%.0f %.0f owner %d seen %s%s\n",
			               demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, open, seconds, gate.m_close,
			               static_cast< double >( at.m_x ), static_cast< double >( at.m_y ),
			               static_cast< double >( at.m_z ), gate.m_owner, blue, orange );
		}

		// p2sr_partner_gates: the gates of the partner's run, as read from both of its demos.
		void partner_gates_command( const sdk::CCommand& ) {
			const recorded_partner::replay_demo_t& demo = g_client.coop( ).m_recorded_partner.replay_demo( );

			console_print( "[p2sr] partner gates: %zu on %s, the run from server tick %d\n", demo.m_gates.size( ),
			               demo.m_map, demo.m_run_start );

			for( const demos::gate_t& gate : demo.m_gates )
				print_gate( gate, demo.m_run_start );
		}

		// p2sr_test_partner_hold <ticks into the run> <ticks>: the partner stands that long there,
		// so the player gets ahead of it (tests/game/partner_links_flings_standing.cfg).
		void test_partner_hold_command( const sdk::CCommand& command ) {
			std::int32_t into{ };
			std::int32_t ticks{ };

			const bool understood = command.ArgC( ) == 3 && parse_whole( command.Arg( 1 ), into ) &&
			                        parse_whole( command.Arg( 2 ), ticks );

			if( !understood ) {
				console_print( "[p2sr] usage: p2sr_test_partner_hold <ticks into the run> <ticks>\n" );
				return;
			}

			g_client.coop( ).m_recorded_partner.test_hold( into, ticks );
		}

		// p2sr_test_partner_recover <0|1>: the partner may go back in its run, from the next level start on.
		void test_partner_recover_command( const sdk::CCommand& command ) {
			std::int32_t on{ };

			if( command.ArgC( ) != 2 || !parse_whole( command.Arg( 1 ), on ) ) {
				console_print( "[p2sr] usage: p2sr_test_partner_recover <0|1>\n" );
				return;
			}

			g_client.coop( ).m_recorded_partner.set_recovers( on != 0 );
		}

		// p2sr_test_partner_back <ticks into the run>: the partner goes back there and plays on
		// (tests/game/partner_recover_back.cfg).
		void test_partner_back_command( const sdk::CCommand& command ) {
			std::int32_t into{ };

			if( command.ArgC( ) != 2 || !parse_whole( command.Arg( 1 ), into ) ) {
				console_print( "[p2sr] usage: p2sr_test_partner_back <ticks into the run>\n" );
				return;
			}

			g_client.coop( ).m_recorded_partner.test_back( into );
		}

		// -- a player driven from a demo, for the tests --

		// the player, and the run's length when it is given.
		bool read_drive( const sdk::CCommand& command, std::int32_t& player, std::int32_t& ticks ) {
			if( command.ArgC( ) < 3 || command.ArgC( ) > 5 )
				return false;

			if( !parse_whole( command.Arg( 1 ), player ) )
				return false;

			// the length may be left out.
			if( command.ArgC( ) < 4 )
				return true;

			return parse_whole( command.Arg( 3 ), ticks ) && ticks >= 0;
		}

		// p2sr_test_drive <player> <demo> [run ticks] [other demo] | off: from the next start of the demo's
		// map, the player plays its inputs as the recorded partner does, and reads the other robot's demo too
		// when given (tests/game/test_drive_coop.cfg).
		void test_drive_command( const sdk::CCommand& command ) {
			recorded_partner::TestDrive& drive = g_client.coop( ).m_test_drive;

			if( argument_is( command, 1, "off" ) ) {
				drive.stop( );
				return;
			}

			// who, and for how long?
			std::int32_t player{ };
			std::int32_t ticks{ };

			if( !read_drive( command, player, ticks ) ) {
				console_print( "[p2sr] usage: p2sr_test_drive <0|1> <demo file> [run ticks] [the other robot's "
				               "demo file] | off\n" );

				return;
			}

			// from which demos?
			const std::string& folder = g_client.user_data( );
			const std::string  demo   = path_in( folder, command.Arg( 2 ) );
			std::string        other_demo;

			if( command.ArgC( ) == 5 )
				other_demo = path_in( folder, command.Arg( 4 ) );

			drive.drive( player, demo, ticks, other_demo );
		}

		// p2sr_test_drive_hold <player> <ticks into the run> <ticks>: the player waits that
		// long there, slower than its run, so the partner has to wait for it.
		void test_drive_hold_command( const sdk::CCommand& command ) {
			std::int32_t player{ };
			std::int32_t into{ };
			std::int32_t ticks{ };

			const bool numbers = parse_whole( command.Arg( 1 ), player ) && parse_whole( command.Arg( 2 ), into ) &&
			                     parse_whole( command.Arg( 3 ), ticks );

			if( command.ArgC( ) != 4 || !numbers ) {
				console_print( "[p2sr] usage: p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>\n" );
				return;
			}

			g_client.coop( ).m_test_drive.hold( player, into, ticks );
		}

		// p2sr_test_drive_miss <player> <ticks into the run> [back to] [then back to]: the player falls there once, stands
		// on an earlier tick of its run and goes on from there, or from one before that (partner_recover_fling.cfg).
		// without one, a player who recovers gets up by itself (amc_full_run.ps1).
		void test_drive_miss_command( const sdk::CCommand& command ) {
			std::int32_t player{ };
			std::int32_t into{ };
			std::int32_t back{ -1 };
			std::int32_t again{ -1 };

			const std::int32_t given   = command.ArgC( );
			const bool         numbers = parse_whole( command.Arg( 1 ), player ) && parse_whole( command.Arg( 2 ), into );
			const bool         returns = given < 4 || ( parse_whole( command.Arg( 3 ), back ) && back >= 0 );
			const bool         further = given < 5 || ( parse_whole( command.Arg( 4 ), again ) && again >= 0 );

			if( given < 3 || given > 5 || !numbers || !returns || !further ) {
				console_print( "[p2sr] usage: p2sr_test_drive_miss <0|1> <ticks into the run> [back to] [then back to]\n" );
				return;
			}

			g_client.coop( ).m_test_drive.miss( player, into, back, again );
		}

		// p2sr_test_drive_swap_portals <0|1>: each portal comes from the other button, so the
		// partner sees the other colour (tests/game/partner_links_flings.cfg).
		void test_drive_swap_portals_command( const sdk::CCommand& command ) {
			g_client.coop( ).m_test_drive.swap_portals( !argument_is( command, 1, "0" ) );
		}

		// p2sr_test_drive_adaptive <0|1>: the players wait on their run's links, as a
		// runner would (tests/game/partner_full_runs.ps1).
		void test_drive_adaptive_command( const sdk::CCommand& command ) {
			g_client.coop( ).m_test_drive.adapt( !argument_is( command, 1, "0" ) );
		}

		// p2sr_test_drive_recover <0|1>: the players go back in their run when they have to, as a person would
		// (tests/game/amc_full_run.ps1).
		void test_drive_recover_command( const sdk::CCommand& command ) {
			g_client.coop( ).m_test_drive.recover( !argument_is( command, 1, "0" ) );
		}

		// -- a full run with a partner, for the tests --

		// p2sr_test_full_run <map> <blue|orange> [drive] | stop: starts a session there as that robot. with drive the
		// player plays the other half of each level's run (tests/game/amc_session.ps1).
		void test_full_run_command( const sdk::CCommand& command ) {
			partner_session::PartnerSession& session = g_client.coop( ).m_partner_session;

			if( argument_is( command, 1, "stop" ) ) {
				session.stop( );
				return;
			}

			const bool blue   = argument_is( command, 2, "blue" );
			const bool drives = argument_is( command, 3, "drive" );

			if( command.ArgC( ) < 3 || ( !blue && !argument_is( command, 2, "orange" ) ) ) {
				console_print( "[p2sr] usage: p2sr_test_full_run <map> <blue|orange> [drive] | stop\n" );
				return;
			}

			partner_session::start_point_t from{ };
			from.m_map = command.Arg( 1 );

			session.drive_player( drives );
			const char* const why = session.start( blue ? robot_t::blue : robot_t::orange, from );

			console_print( "[p2sr] full run from %s: %s\n", from.m_map, why ? why : "starts" );
		}

		// p2sr_test_lobby host|invite|session|off: asks for a lobby or accepts an invite that stops short of a real one,
		// or has a match session there (tests/game/amc_session_lobby.cfg).
		void test_lobby_command( const sdk::CCommand& command ) {
			using test_lobby_t = CoopPart::test_lobby_t;
			CoopPart& coop     = g_client.coop( );

			const bool host   = argument_is( command, 1, "host" );
			const bool invite = argument_is( command, 1, "invite" );

			if( argument_is( command, 1, "session" ) )
				coop.m_test_lobby = test_lobby_t::session;
			else
				coop.m_test_lobby = host || invite ? test_lobby_t::lobby : test_lobby_t::off;

			// any number does for a lobby nobody joins.
			if( host )
				coop.m_lobby_gate.host( "mp_coop_doors", lobby_mode_t::challenge );
			else if( invite )
				coop.m_lobby_gate.join( 1 );
		}
	}

	void CoopPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// for the player's binds, and the lobby and the chat.
		engine.add_command( coop::switch_command,
		                    "Solo Co-op: hand the controls to the other robot of a splitscreen coop game.",
		                    &switch_robot_command );

		engine.add_word_command( "p2sr_coop_lobby", "Show the coop lobby's state, or act on it",
		                         "open [map]|close|leave|start|saved", &coop_lobby_command );

		engine.add_command( "p2sr_coop_swap_host",
		                    "Coop: press Swap host (the swap starts once both players pressed it; again to withdraw).",
		                    &coop_swap_host_command );

		if( !m_client->test_mode( ) )
			return;

		// the recorded partner and the driven players, for the game tests.
		engine.add_command( "p2sr_partner_gates", "Print the recorded partner's run's gates (test mode only).",
		                    &partner_gates_command );

		engine.add_command(
		    "p2sr_test_drive",
		    "Drive a player from a demo's inputs from the next level start (test mode only): p2sr_test_drive <0|1> "
		    "<demo file> [run ticks] [the other robot's demo file] | off.",
		    &test_drive_command );

		engine.add_command(
		    "p2sr_test_drive_hold",
		    "Make a driven player wait (test mode only): p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>.",
		    &test_drive_hold_command );

		engine.add_command( "p2sr_test_drive_miss",
		                    "Make a driven player miss once (test mode only): p2sr_test_drive_miss <0|1> <ticks into the "
		                    "run> [back to] [then back to].",
		                    &test_drive_miss_command );

		engine.add_command(
		    "p2sr_test_drive_swap_portals",
		    "Exchange the driven players' portal buttons (test mode only): p2sr_test_drive_swap_portals <0|1>.",
		    &test_drive_swap_portals_command );

		engine.add_command( "p2sr_test_drive_adaptive",
		                    "Drive the players on the adaptive clock (test mode only): p2sr_test_drive_adaptive <0|1>.",
		                    &test_drive_adaptive_command );

		engine.add_command( "p2sr_test_drive_recover",
		                    "Let the driven players go back in their run (test mode only): p2sr_test_drive_recover <0|1>.",
		                    &test_drive_recover_command );

		engine.add_command(
		    "p2sr_test_partner_hold",
		    "Make the recorded partner wait (test mode only): p2sr_test_partner_hold <ticks into the run> <ticks>.",
		    &test_partner_hold_command );

		engine.add_command( "p2sr_test_partner_recover",
		                    "Let the recorded partner go back in its run, from the next level start (test mode only): "
		                    "p2sr_test_partner_recover <0|1>.",
		                    &test_partner_recover_command );

		engine.add_command( "p2sr_test_partner_back",
		                    "Send the recorded partner back in its run (test mode only): p2sr_test_partner_back <ticks "
		                    "into the run>.",
		                    &test_partner_back_command );

		engine.add_word_command( "p2sr_test_lobby",
		                         "Ask for a coop lobby that never opens, or fake a match session (test mode only)",
		                         "host|invite|session|off", &test_lobby_command );

		engine.add_command( "p2sr_test_full_run",
		                    "Start a full run with a recorded partner (test mode only): p2sr_test_full_run <map> "
		                    "<blue|orange> [drive] | stop.",
		                    &test_full_run_command );
	}
}
