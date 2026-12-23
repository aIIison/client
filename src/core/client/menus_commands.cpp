#include "menus_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "chat_takeover.h"
#include "console.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demo_stamps.h"
#include "demos/demo_start.h"
#include "demos/demos.h"
#include "demos/demos_screen.h"
#include "demos/engine_demo_recorder.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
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
#include "match_lobby.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "practice/practice.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "settings/settings_screen.h"
#include "shell.h"
#include "startup_stages.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace p2sr {

	namespace {
		// p2sr_test_board_pictures [map]: with a map, opens the challenge mode
		// browser on that chamber's Board tab; either way says how many rows
		// of the board show now and how many show a Steam picture
		// (tests/game/board_avatars.cfg).
		void P2SR_CDECL test_board_pictures_command( const sdk::CCommand& command ) {
			if( command.ArgC( ) > 1 ) {
				const std::int32_t index = cm::map_index( command.Arg( 1 ) );
				if( index < 0 || !g_client.menus( ).m_cm.open( ) ) {
					console_print( "[p2sr] board pictures: couldn't open the browser on %s\n", command.Arg( 1 ) );
					return;
				}
				g_client.menus( ).m_cm.select_chamber( index );
				g_client.menus( ).m_cm.panel( ).show_board( true );
			}

			const boards::board_panel_t& board = g_client.menus( ).m_cm.panel( ).board_panel( );
			unsigned                     known{ };
			unsigned                     friends{ };
			unsigned                     friend_pictures{ };
			unsigned                     stranger_pictures{ };
			for( std::size_t row = 0; row < board.m_count; ++row ) {
				for( std::size_t runner = 0; runner < 2; ++runner ) {
					if( board.m_rows[ row ].m_ids[ runner ] == 0 )
						continue;

					const bool is_friend = board.m_rows[ row ].m_friends[ runner ];
					const bool picture   = board.m_rows[ row ].m_avatars[ runner ][ 0 ] != '\0';
					++known;
					friends += is_friend ? 1u : 0u;
					friend_pictures += is_friend && picture ? 1u : 0u;
					stranger_pictures += !is_friend && picture ? 1u : 0u;
				}
			}
			console_print( "[p2sr] board pictures: %u rows, %u runners with a Steam id, %u friends (%u with a "
			               "picture), %u others (%u with a picture)\n",
			               static_cast< unsigned >( board.m_count ), known, friends, friend_pictures, known - friends,
			               stranger_pictures );
		}

		// p2sr_cm_play <map>: the browser's Play for one chamber, for the
		// game tests (tests/game/cm_browser.cfg).
		void P2SR_CDECL cm_play_command( const sdk::CCommand& command ) {
			const char* map = command.Arg( 1 );
			console_print( g_client.menus( ).m_cm.play_map( map ) ? "[p2sr] cm browser: playing %s\n"
			                                                      : "[p2sr] cm browser: %s couldn't start\n",
			               map );
		}

		void P2SR_CDECL practice_start_command( const sdk::CCommand& command ) {
			const char* map = command.Arg( 1 );
			// cm or nocm sets the screen's Challenge mode switch first.
			if( std::strcmp( command.Arg( 2 ), "cm" ) == 0 || std::strcmp( command.Arg( 2 ), "nocm" ) == 0 )
				g_client.menus( ).m_practice.set_challenge( std::strcmp( command.Arg( 2 ), "cm" ) == 0 );
			console_print( g_client.menus( ).m_practice.start_map( map )
			                   ? "[p2sr] practice screen: starting %s\n"
			                   : "[p2sr] practice screen: %s couldn't start\n",
			               map );
		}

		void P2SR_CDECL practice_partner_command( const sdk::CCommand& command ) {
			const char* map = command.Arg( 1 );
			console_print( g_client.menus( ).m_practice.start_map( map, true )
			                   ? "[p2sr] practice screen: starting %s with a recorded partner\n"
			                   : "[p2sr] practice screen: %s couldn't start with a recorded partner\n",
			               map );
		}

		// p2sr_menu: what the main menu's Continue card and Recent PBs show,
		// for the game tests (tests/game/menu_board_pb.cfg).
		void P2SR_CDECL menu_command( const sdk::CCommand& ) {
			const menu::menu_view_t& view = g_client.menus( ).m_menu.view( );
			std::string              recent;
			for( std::size_t index = 0; index < view.m_recent_count; ++index )
				recent += std::string{ index ? ", " : "" } + view.m_recent[ index ].m_name + " " +
				          view.m_recent[ index ].m_time;
			console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s; recent PBs: %s\n",
			               g_client.menus( ).m_menu.showing( ) ? "open" : "closed",
			               view.m_has_continue ? view.m_continue_map : "none", view.m_pb, view.m_world_record,
			               view.m_gap, recent.empty( ) ? "none" : recent.c_str( ) );
		}

		// p2sr_pause [entry]: whether the pause menu is open and the game
		// paused; with an entry (resume, restart, settings, exit, quit, hud_layout) the
		// open menu's entry is chosen first, mode flips its Run/Practice
		// switch as Tab does, and chamber <map> takes Select chamber, picks
		// the map in its list and loads it, as a click on each would, for
		// the game tests (tests/game/pause.cfg, hud_layouts.cfg,
		// pause_select_chamber.cfg). gameui_activate opens the menu the way Esc does.
		void P2SR_CDECL pause_command( const sdk::CCommand& command ) {
			const char* const   names[]{ "resume", "restart", "settings", "exit", "quit", "hud_layout" };
			const char*         name   = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			pause::PauseScreen& screen = g_client.menus( ).m_pause;
			if( std::strcmp( name, "mode" ) == 0 && screen.showing( ) )
				screen.key( ui_key::tab );
			if( std::strcmp( name, "chamber" ) == 0 && command.ArgC( ) > 2 && screen.showing( ) ) {
				const char* map = command.Arg( 2 );
				screen.activate( pause::entry_t::select_chamber );
				const bool listed = screen.show_chapter( static_cast< std::int32_t >( cm::chapter_of( map ) ) ) &&
				                    screen.pick_chamber( cm::map_index( map ) );
				console_print( "[p2sr] pause menu: select chamber %s, list %s, %u chambers\n", map,
				               listed ? "picked it" : "doesn't hold it",
				               static_cast< unsigned >( screen.chamber_count( ) ) );
				if( listed )
					screen.load_chamber( );
				else
					screen.key( ui_key::escape );
			}
			for( std::size_t entry = 0; name[ 0 ] && entry < sizeof( names ) / sizeof( names[ 0 ] ); ++entry ) {
				if( std::strcmp( name, names[ entry ] ) == 0 && g_client.menus( ).m_pause.showing( ) )
					g_client.menus( ).m_pause.activate( static_cast< pause::entry_t >( entry ) );
			}
			console_print( "[p2sr] pause menu: %s, game %s, game ui %s, takeover %s\n",
			               g_client.menus( ).m_pause.showing( ) ? "open" : "closed",
			               g_client.game_state( ).m_paused ? "paused" : "running",
			               g_client.menus( ).m_pause_takeover.game_ui_visible( ) ? "up" : "down",
			               g_client.menus( ).m_pause_takeover.hooked( ) ? "hooked" : "not hooked" );
		}

		// p2sr_console [open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|select_input
		// <from> <to>|up|down|select_all|copy|cut|paste <text>]: the client's console's state after the action, for the
		// game test (tests/game/console.cfg). type and submit go through the screen's own input, as typing and Enter
		// do; showconsole opens it the way the console
		// key's bind does.
		void P2SR_CDECL console_command( const sdk::CCommand& command ) {
			console::Console& console = g_client.menus( ).m_console;
			const char*       action  = command.ArgC( ) > 1 ? command.Arg( 1 ) : "";
			std::string       text;
			for( int index = 2; index < command.ArgC( ); ++index )
				text += ( index > 2 ? " " : "" ) + std::string{ command.Arg( index ) };
			if( std::strcmp( action, "open" ) == 0 ) {
				if( g_client.feature_active( feature_t::console ) )
					console.open( );
			} else if( std::strcmp( action, "close" ) == 0 )
				console.close( );
			else if( std::strcmp( action, "type" ) == 0 )
				console.set_input( text.c_str( ) );
			else if( std::strcmp( action, "submit" ) == 0 )
				console.submit( );
			// up, down: the arrow keys in the input line.
			else if( std::strcmp( action, "up" ) == 0 || std::strcmp( action, "down" ) == 0 )
				console.key( action[ 0 ] == 'u' ? ui_key::up : ui_key::down, false, false );
			// tab, shift_tab: Tab and Shift+Tab, the completions in turn.
			else if( std::strcmp( action, "tab" ) == 0 || std::strcmp( action, "shift_tab" ) == 0 )
				console.key( ui_key::tab, false, action[ 0 ] == 's' );
			else if( std::strcmp( action, "filter" ) == 0 )
				console.set_filter( text.c_str( ) );
			// select <row> <offset> <row> <offset>: output, as a drag selects it.
			else if( std::strcmp( action, "select" ) == 0 && command.ArgC( ) == 6 )
				console.select_output(
				    std::strtoul( command.Arg( 2 ), nullptr, 10 ), std::strtoul( command.Arg( 3 ), nullptr, 10 ),
				    std::strtoul( command.Arg( 4 ), nullptr, 10 ), std::strtoul( command.Arg( 5 ), nullptr, 10 ) );
			// select_input <from> <to>: part of the input line.
			else if( std::strcmp( action, "select_input" ) == 0 && command.ArgC( ) == 4 )
				console.select_input( std::strtoul( command.Arg( 2 ), nullptr, 10 ),
				                      std::strtoul( command.Arg( 3 ), nullptr, 10 ) );
			// select_all, copy, cut, paste: Ctrl+A, Ctrl+C, Ctrl+X and Ctrl+V.
			// what copy and cut put on the clipboard is printed, and paste
			// pastes text; the clipboard gets back the text it held before, so
			// a test run doesn't leave its own text on the player's clipboard.
			else if( std::strcmp( action, "select_all" ) == 0 )
				console.key( ui_key::a, true, false );
			else if( std::strcmp( action, "copy" ) == 0 || std::strcmp( action, "cut" ) == 0 ||
			         std::strcmp( action, "paste" ) == 0 ) {
				std::string kept;
				const bool  had_text = os::paste_text( kept );
				const bool  paste    = std::strcmp( action, "paste" ) == 0;
				if( paste )
					os::copy_text( text.c_str( ) );
				console.key( paste ? ui_key::v : action[ 1 ] == 'o' ? ui_key::c : ui_key::x, true, false );
				console.frame( );
				std::string clipboard;
				os::paste_text( clipboard );
				if( !paste ) {
					for( char& character : clipboard )
						character = character == '\n' ? '|' : character;
					console_print( "[p2sr] console clipboard: %s\n", clipboard.c_str( ) );
				}
				// a clipboard without text before (empty, or a picture it
				// can't hold on to) is left empty rather than with the test's text.
				os::copy_text( had_text ? kept.c_str( ) : "" );
			}
			// the state as of the next frame's work, which runs a submitted line.
			console.frame( );

			const ConsoleLog* log = g_client.game( ).m_engine.console_log( );
			console_print( "[p2sr] console: %s, game console %s, takeover %s, capture %s (%zu lines), %zu shown, %zu "
			               "suggestions%s%s, %zu history\n",
			               console.showing( ) ? "open" : "closed",
			               g_client.game( ).m_engine.console_visible( ) ? "visible" : "hidden",
			               g_client.menus( ).m_console_takeover.hooked( ) ? "hooked" : "not hooked", log ? "on" : "off",
			               log ? log->count( ) : 0, console.row_count( ), console.suggestion_count( ),
			               console.suggestion_count( ) ? ", first " : "",
			               console.suggestion_count( ) ? console.suggestions( )[ 0 ].m_name : "",
			               console.history_size( ) );
			// the three newest shown lines, oldest first; the state line above isn't among them yet.
			for( std::size_t index = console.row_count( ) < 3 ? console.row_count( ) : 3; index > 0; --index )
				console_print( "[p2sr] console line: %s\n", console.rows( )[ index - 1 ].m_text );
			// the input line with its selection in brackets.
			std::size_t       start{ };
			std::size_t       end{ };
			const std::string input    = console.input( );
			const bool        selected = console.input_selection( start, end );
			console_print( "[p2sr] console input: %s%s%s%s%s\n", input.substr( 0, start ).c_str( ), selected ? "[" : "",
			               input.substr( start, end - start ).c_str( ), selected ? "]" : "",
			               input.substr( end ).c_str( ) );
		}
	}

	void MenusPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		engine.add_command( "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.",
		                    &cm_play_command );

		// p2sr_fullgame_new and p2sr_practice_start <map>: the Fullgame
		// screen's Play and the Practice screen's Start, for the game tests
		// (tests/game/fullgame_menu.cfg, fullgame_categories.cfg).
		engine.add_command( "p2sr_fullgame_new", "Play the selected category through the Fullgame screen.",
		                    []( const sdk::CCommand& ) {
			                    console_print( g_client.menus( ).m_fullgame_menu.play( )
			                                       ? "[p2sr] fullgame screen: playing\n"
			                                       : "[p2sr] fullgame screen: the run couldn't start\n" );
		                    } );

		engine.add_command( "p2sr_practice_start",
		                    "Start a map in practice through the Practice screen: p2sr_practice_start <map> [cm|nocm].",
		                    &practice_start_command );

		engine.add_command(
		    "p2sr_practice_partner",
		    "Start a coop map in practice with a recorded partner through the Practice screen: p2sr_practice_partner "
		    "<map>.",
		    &practice_partner_command );

		// p2sr_preflight: the pre-run check's lines, for development
		// and the game test (tests/game/preflight.cfg); players open it from
		// the run badge.
		engine.add_command(
		    "p2sr_preflight",
		    "Print the pre-run check: what keeps an attempt from counting or from showing as verified.",
		    []( const sdk::CCommand& ) { g_client.menus( ).m_preflight.print( &console_print_line, nullptr ); } );

		engine.add_command( "p2sr_menu", "Print the main menu's Continue card and recent PBs.", &menu_command );

		engine.add_command( "p2sr_pause",
		                    "Show the pause menu's state, or choose an entry of the open one: p2sr_pause "
		                    "[resume|restart|settings|exit|quit|hud_layout|mode|chamber <map>].",
		                    &pause_command );

		engine.add_command(
		    "p2sr_console",
		    "Show the client's console's state, or act on it: p2sr_console [open|close|type <text>|submit|filter "
		    "<text>|select <row> <offset> <row> <offset>|select_input <from> "
		    "<to>|up|down|tab|shift_tab|select_all|copy|cut|paste <text>].",
		    &console_command );

		if( !m_client->test_mode( ) )
			return;

		engine.add_command( "p2sr_test_board_pictures",
		                    "Open the browser's Board tab on a chamber and count its rows' pictures (test mode only): "
		                    "p2sr_test_board_pictures [map].",
		                    &test_board_pictures_command );
	}
}
