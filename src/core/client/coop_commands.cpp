#include "coop_part.h"

#include "boards/boards.h"
#include "boards/playback.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "console.h"
#include "console/console.h"
#include "console_takeover.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "demos/stamp_summary.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard_guard.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "mods_screen.h"
#include "pause_takeover.h"
#include "practice/practice.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/session_panel.h"
#include "settings/setting_binds.h"
#include "settings/settings_model.h"
#include "shell.h"
#include "startup_stages.h"
#include "store.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace p2sr {

	namespace {
		// p2sr_partner_gates: the recorded partner's run's gates, as
		// read from both of its demos, for development and the game tests.
		void P2SR_CDECL partner_gates_command( const sdk::CCommand& ) {
			const recorded_partner::replay_demo_t& demo = g_client.coop( ).m_recorded_partner.replay_demo( );
			console_print( "[p2sr] partner gates: %zu on %s, the run from server tick %d\n", demo.m_gates.size( ),
			               demo.m_map, demo.m_run_start );
			for( const demos::gate_t& gate : demo.m_gates ) {
				const std::int32_t open = gate.m_open - demo.m_run_start;
				console_print(
				    "[p2sr] partner gate: %s %s open %d (%d into the run, %.2f s) close %d at %.0f "
				    "%.0f %.0f owner %d seen %s%s\n",
				    demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, open,
				    static_cast< double >( open ) / 60.0, gate.m_close, static_cast< double >( gate.m_position.m_x ),
				    static_cast< double >( gate.m_position.m_y ), static_cast< double >( gate.m_position.m_z ),
				    gate.m_owner, ( gate.m_seen & demos::seen_by_blue ) ? "blue " : "",
				    ( gate.m_seen & demos::seen_by_orange ) ? "orange" : "" );
			}
		}

		// p2sr_test_drive <player> <demo> [run ticks] [other demo] | off: a player driven
		// from a demo's inputs from the next level start of its map, as the
		// recorded partner is, for the showcase video and the game
		// tests (tests/game/test_drive_coop.cfg), reading the other robot's demo
		// of the run too when given. a path that isn't absolute is in the user
		// data folder.
		void P2SR_CDECL test_drive_command( const sdk::CCommand& command ) {
			std::int32_t slot{ };
			std::int32_t ticks{ };
			if( std::strcmp( command.Arg( 1 ), "off" ) == 0 ) {
				g_client.coop( ).m_test_drive.stop( );
				return;
			}
			if( command.ArgC( ) < 3 || command.ArgC( ) > 5 || !parse_whole( command.Arg( 1 ), slot ) ||
			    ( command.ArgC( ) >= 4 && ( !parse_whole( command.Arg( 3 ), ticks ) || ticks < 0 ) ) ) {
				console_print( "[p2sr] usage: p2sr_test_drive <0|1> <demo file> [run ticks] [the other robot's "
				               "demo file] | off\n" );
				return;
			}
			// an absolute path stays as it is under /.
			const auto in_data = []( const char* given ) {
				return ( std::filesystem::u8path( g_client.user_data( ) ) / std::filesystem::u8path( given ) )
				    .u8string( );
			};
			g_client.coop( ).m_test_drive.drive( slot, in_data( command.Arg( 2 ) ), ticks,
			                                     command.ArgC( ) == 5 ? in_data( command.Arg( 4 ) ) : std::string{ } );
		}

		// p2sr_test_drive_hold <player> <ticks into the run> <ticks>: a driven
		// player waits that long there, slower than its run, for the recorded
		// partner to wait for.
		void P2SR_CDECL test_drive_hold_command( const sdk::CCommand& command ) {
			std::int32_t slot{ }, into{ }, ticks{ };
			if( command.ArgC( ) != 4 || !parse_whole( command.Arg( 1 ), slot ) ||
			    !parse_whole( command.Arg( 2 ), into ) || !parse_whole( command.Arg( 3 ), ticks ) ) {
				console_print( "[p2sr] usage: p2sr_test_drive_hold <0|1> <ticks into the run> <ticks>\n" );
				return;
			}
			g_client.coop( ).m_test_drive.hold( slot, into, ticks );
		}

		// p2sr_test_partner_hold <ticks into the run> <ticks>: the recorded
		// partner stands that long there, so the player gets ahead of it
		// (tests/game/partner_links_flings_standing.cfg).
		void P2SR_CDECL test_partner_hold_command( const sdk::CCommand& command ) {
			std::int32_t into{ }, ticks{ };
			if( command.ArgC( ) != 3 || !parse_whole( command.Arg( 1 ), into ) ||
			    !parse_whole( command.Arg( 2 ), ticks ) ) {
				console_print( "[p2sr] usage: p2sr_test_partner_hold <ticks into the run> <ticks>\n" );
				return;
			}
			g_client.coop( ).m_recorded_partner.test_hold( into, ticks );
		}

		// p2sr_chat [open|open_team|close|type <text>|key <text>|submit|select <row> <offset> <row>
		// <offset>|select_input <from> <to>|select_all|copy|cut|paste <text>]: the client's chat's state after the
		// action, for the game test (tests/game/chat.cfg). type puts the line's text, key types text at the caret as
		// typing does, submit is Enter; open and open_team open the box as the say and say_team binds do. copy, cut and
		// paste work as in p2sr_console: what reached the clipboard is printed and the clipboard gets back what it
		// held.
		void P2SR_CDECL chat_command( const sdk::CCommand& command ) {
			chat::Chat& chat   = g_client.coop( ).m_chat;
			const char* action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			std::string text;
			for( int index = 2; index < command.ArgC( ); ++index )
				text += ( index > 2 ? " " : "" ) + std::string{ command.Arg( index ) };
			if( std::strcmp( action, "open" ) == 0 || std::strcmp( action, "open_team" ) == 0 ) {
				chat.open( action[ 4 ] == '_' );
			} else if( std::strcmp( action, "close" ) == 0 )
				chat.close( );
			else if( std::strcmp( action, "type" ) == 0 )
				chat.set_input( text.c_str( ) );
			else if( std::strcmp( action, "key" ) == 0 ) {
				chat.key( 0, false, false );
				chat.text( text.c_str( ) );
			} else if( std::strcmp( action, "submit" ) == 0 )
				chat.submit( );
			else if( std::strcmp( action, "select" ) == 0 && command.ArgC( ) == 6 )
				chat.select_history(
				    std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ),
				    std::strtoul( command.Arg( 4 ), nullptr, 10 ), std::strtoul( command.Arg( 5 ), nullptr, 10 ) );
			else if( std::strcmp( action, "select_input" ) == 0 && command.ArgC( ) == 4 )
				chat.select_input( std::strtoul( command.Arg( 2 ), nullptr, 10 ),
				                   std::strtoul( command.Arg( 3 ), nullptr, 10 ) );
			else if( std::strcmp( action, "select_all" ) == 0 )
				chat.key( ui_key::a, true, false );
			else if( std::strcmp( action, "copy" ) == 0 || std::strcmp( action, "cut" ) == 0 ||
			         std::strcmp( action, "paste" ) == 0 ) {
				std::string kept;
				const bool  had_text = os::paste_text( kept );
				const bool  paste    = std::strcmp( action, "paste" ) == 0;
				if( paste )
					os::copy_text( text.c_str( ) );
				chat.key( paste ? ui_key::v : action[ 1 ] == 'o' ? ui_key::c : ui_key::x, true, false );
				chat.frame( );
				std::string clipboard;
				os::paste_text( clipboard );
				if( !paste ) {
					for( char& character : clipboard )
						character = character == '\n' ? '|' : character;
					console_print( "[p2sr] chat clipboard: %s\n", clipboard.c_str( ) );
				}
				os::copy_text( had_text ? kept.c_str( ) : "" );
			}
			chat.frame( );

			console_print( "[p2sr] chat: box %s%s, takeover %s, %zu kept, %zu in the feed, %llu shown, %llu by the "
			               "game's filters, %llu client renames, %llu SAR sync, %llu to the game's feed\n",
			               chat.showing( ) ? "open" : "closed", chat.showing( ) && chat.team( ) ? " (team)" : "",
			               g_client.coop( ).m_chat_takeover.hooked( ) ? "hooked" : "not hooked",
			               chat.history( ).size( ), chat.feed_count( ),
			               static_cast< unsigned long long >( chat.judged( chat::verdict_t::shown ) ),
			               static_cast< unsigned long long >( chat.judged( chat::verdict_t::game_filter ) ),
			               static_cast< unsigned long long >( chat.judged( chat::verdict_t::client_rename ) ),
			               static_cast< unsigned long long >( chat.judged( chat::verdict_t::sar_sync ) ),
			               static_cast< unsigned long long >( g_client.coop( ).m_chat_takeover.stock_lines( ) ) );
			// the three newest kept lines, oldest first, with who sent them.
			const chat::History& history = chat.history( );
			for( std::size_t index = history.size( ) > 3 ? history.size( ) - 3 : 0; index < history.size( ); ++index )
				console_print( "[p2sr] chat line: player %d: %s\n", history.at( index ).m_player,
				               history.at( index ).m_text );
			// the newest line each reason kept out.
			for( const chat::verdict_t verdict :
			     { chat::verdict_t::game_filter, chat::verdict_t::client_rename, chat::verdict_t::sar_sync } ) {
				if( chat.last_kept_out( verdict )[ 0 ] )
					console_print( "[p2sr] chat kept out (%s): %s\n", chat::verdict_name( verdict ),
					               chat.last_kept_out( verdict ) );
			}
			for( const std::string& line : chat.sent( ) )
				console_print( "[p2sr] chat sent: %s\n", line.c_str( ) );
			std::size_t       start{ };
			std::size_t       end{ };
			const std::string input    = chat.input( );
			const bool        selected = chat.input_selection( start, end );
			console_print( "[p2sr] chat input: %s%s%s%s%s\n", input.substr( 0, start ).c_str( ), selected ? "[" : "",
			               input.substr( start, end - start ).c_str( ), selected ? "]" : "",
			               input.substr( end ).c_str( ) );
		}

		// p2sr_coop_lobby [open [map]|close|leave|start]: the coop lobby's
		// state; with an action, the lobby screen's own first (open hosts the
		// chamber; close keeps the session), for the game tests
		// (tests/game/coop_lobby.cfg, coop_partner_left.cfg).
		void P2SR_CDECL coop_lobby_command( const sdk::CCommand& command ) {
			const char* action = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			if( std::strcmp( action, "open" ) == 0 ) {
				const bool opened = g_client.feature_active( feature_t::coop_lobby ) &&
				                    g_client.coop( ).m_coop_lobby.open( command.ArgC( ) > 2 ? command.Arg( 2 )
				                                                                            : nullptr );
				console_print( opened ? "[p2sr] coop lobby: open\n" : "[p2sr] coop lobby: couldn't open\n" );
			} else if( std::strcmp( action, "close" ) == 0 ) {
				g_client.coop( ).m_coop_lobby.close( );
			} else if( std::strcmp( action, "leave" ) == 0 ) {
				g_client.coop( ).m_coop_lobby.leave( );
			} else if( std::strcmp( action, "start" ) == 0 ) {
				console_print( g_client.coop( ).m_coop_lobby.primary( ) ? "[p2sr] coop lobby: started\n"
				                                                        : "[p2sr] coop lobby: couldn't start\n" );
			}
			g_client.coop( ).m_match_lobby.print_status(
			    []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );
			// the invite list: how many friends it lists and how many show their picture.
			const coop_lobby::CoopLobbyScreen& lobby = g_client.coop( ).m_coop_lobby;
			unsigned                           pictures{ };
			for( std::size_t row = 0; row < lobby.friend_count( ); ++row )
				pictures += lobby.friend_avatar( row )[ 0 ] ? 1u : 0u;
			console_print( "[p2sr] coop lobby invite list: %u friends, %u with a picture\n",
			               static_cast< unsigned >( lobby.friend_count( ) ), pictures );
			console_print( "[p2sr] coop lobby screen: %s%s\n", lobby.showing( ) ? "open" : "closed",
			               lobby.returning( ) ? ", on the way back" : "" );
			lobby.print_status( []( void*, const char* line ) { console_print( "%s\n", line ); }, nullptr );
		}

		// p2sr_coop_swap_host: the pause menu's Swap host entry as a bindable
		// command: both players press it, and the swap starts once
		// both have; pressed again while waiting, it withdraws.
		void P2SR_CDECL coop_swap_host_command( const sdk::CCommand& ) {
			coop::HostSwap& swap = g_client.coop( ).m_host_swap;
			const char*     why  = swap.unavailable( );
			if( swap.phase( ) == coop::swap_phase_t::idle && why[ 0 ] ) {
				console_print( "[p2sr] Swap host isn't offered: %s\n", why );
				return;
			}
			if( !swap.act( ) ) {
				console_print( "[p2sr] Swap host: a swap is already under way\n" );
				return;
			}
			coop::swap_view_t view{ };
			swap.view( view );
			console_print( "[p2sr] %s: %s\n", view.m_title, view.m_note );
		}
	}

	void CoopPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// p2sr_switch_robot: what the Switch robot bind runs.
		// the view follows the controls: the layout runs again after
		// in_forceuser, both queued in that order.
		engine.add_command( coop::switch_command,
		                    "Solo Co-op: hand the controls to the other robot of a splitscreen coop game.",
		                    []( const sdk::CCommand& ) {
			                    if( g_client.coop( ).m_robot_switch.request( ) &&
			                        g_client.feature_active( feature_t::ss_fullscreen_active ) )
				                    g_client.run_command( SplitscreenFullscreen::relayout_command );
		                    } );

		engine.add_command(
		    "p2sr_chat",
		    "Show the client's chat's state, or act on it: p2sr_chat [open|open_team|close|type <text>|key "
		    "<text>|submit|select <row> <offset> <row> <offset>|select_input <from> <to>|select_all|copy|cut|paste "
		    "<text>].",
		    &chat_command );

		engine.add_command(
		    "p2sr_coop_lobby",
		    "Show the coop lobby's state, or act on it: p2sr_coop_lobby [open [map]|close|leave|start].",
		    &coop_lobby_command );

		engine.add_command( "p2sr_coop_swap_host",
		                    "Coop: press Swap host (the swap starts once both players pressed it; again to withdraw).",
		                    &coop_swap_host_command );

		if( !m_client->test_mode( ) )
			return;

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

		// p2sr_test_drive_swap_portals <0|1>: the driven players shoot each
		// portal with the other button, so the recorded partner sees the
		// other colour (tests/game/partner_links_flings.cfg).
		engine.add_command(
		    "p2sr_test_drive_swap_portals",
		    "Exchange the driven players' portal buttons (test mode only): p2sr_test_drive_swap_portals <0|1>.",
		    []( const sdk::CCommand& command ) {
			    g_client.coop( ).m_test_drive.swap_portals( std::strcmp( command.Arg( 1 ), "0" ) != 0 );
		    } );

		// p2sr_test_drive_adaptive <0|1>: the driven players play like a
		// runner, waiting on their run's links (tests/game/partner_full_runs.ps1).
		engine.add_command( "p2sr_test_drive_adaptive",
		                    "Drive the players on the adaptive clock (test mode only): p2sr_test_drive_adaptive <0|1>.",
		                    []( const sdk::CCommand& command ) {
			                    g_client.coop( ).m_test_drive.adapt( std::strcmp( command.Arg( 1 ), "0" ) != 0 );
		                    } );

		engine.add_command(
		    "p2sr_test_partner_hold",
		    "Make the recorded partner wait (test mode only): p2sr_test_partner_hold <ticks into the run> <ticks>.",
		    &test_partner_hold_command );
	}
}
