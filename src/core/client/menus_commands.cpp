#include "menus_part.h"

#include "command_arguments.h"
#include "console.h"
#include "feature_table.h"
#include "game_part.h"
#include "menus/runner_checklist.h"
#include "run/run_mode.h"
#include "screen_input.h"
#include "shell.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// the menus' console commands, for development and the game tests.
namespace p2sr {

	namespace {
		// -- the screens' starts --

		// p2sr_cm_play <map>: the browser's Play for one chamber (tests/game/cm_browser.cfg).
		void cm_play_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.menus( ).m_cm.play_map( map );

			console_print( started ? "[p2sr] cm browser: playing %s\n" : "[p2sr] cm browser: %s couldn't start\n",
			               map );
		}

		// p2sr_fullgame_new: the Fullgame screen's Play (tests/game/fullgame_menu.cfg).
		void fullgame_new_command( const sdk::CCommand& ) {
			const bool started = g_client.menus( ).m_fullgame_menu.play( );

			console_print( started ? "[p2sr] fullgame screen: playing\n"
			                       : "[p2sr] fullgame screen: the run couldn't start\n" );
		}

		// p2sr_practice_start <map> [cm|nocm]: the Practice screen's Start.
		void practice_start_command( const sdk::CCommand& command ) {
			practice::PracticeScreen& screen = g_client.menus( ).m_practice;
			const char*               map    = command.Arg( 1 );
			const std::string_view    choice = command.Arg( 2 );

			// cm or nocm sets the screen's Challenge mode switch first.
			if( choice == "cm" || choice == "nocm" )
				screen.set_challenge( choice == "cm" );

			const bool started = screen.start_map( map );

			console_print( started ? "[p2sr] practice screen: starting %s\n"
			                       : "[p2sr] practice screen: %s couldn't start\n",
			               map );
		}

		// p2sr_practice_partner <map>: its Start with a recorded partner.
		void practice_partner_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.menus( ).m_practice.start_map( map, true );

			console_print( started ? "[p2sr] practice screen: starting %s with a recorded partner\n"
			                       : "[p2sr] practice screen: %s couldn't start with a recorded partner\n",
			               map );
		}

		// -- the runner checklist --

		// p2sr_test_checklist [first]: opens the runner checklist the way a first start does, or prints its lines as the
		// player sees them (tests/game/runner_checklist.cfg).
		void test_checklist_command( const sdk::CCommand& command ) {
			auto& checklist = g_client.get< menu::RunnerChecklist >( );

			if( std::string_view{ command.Arg( 1 ) } == "first" ) {
				checklist.open_with_menu( );
				return;
			}

			console_print( "[p2sr] checklist: %s, %s before, line %zu picked\n", checklist.showing( ) ? "open" : "closed",
			               checklist.shown_before( ) ? "shown" : "not shown", checklist.picked( ) );

			for( std::size_t index = 0; index < menu::checklist_step_count; ++index ) {
				const menu::checklist_line_t& line = checklist.line( static_cast< menu::checklist_step_t >( index ) );

				if( line.m_shown )
					console_print( "[p2sr] checklist line %zu: %s%s: %s\n", index, line.m_label,
					               line.m_done ? ", done" : "", line.m_note );
			}
		}

		// -- the Workshop page --

		// the maps p2sr_test_workshop puts in Steam's lists, by their number.
		std::vector< std::uint64_t > g_test_maps;

		bool ask_test_maps( void*, const workshop::request_t& request ) {
			MenusPart& menus = g_client.menus( );

			// the maps on this PC are the real ones.
			if( request.m_list == workshop::list_t::on_this_pc )
				return menus.m_workshop_here.ask( request );

			workshop::answer_t answer;
			answer.m_number = request.m_number;

			for( std::uint64_t number : g_test_maps ) {
				workshop::map_t map;
				map.m_id   = number;
				map.m_name = "Map " + std::to_string( number );

				answer.m_maps.push_back( std::move( map ) );
			}

			menus.m_workshop_here.refresh( );
			menus.m_workshop_page.show_answer( std::move( answer ) );
			return true;
		}

		// p2sr_test_workshop <number>...: Steam's lists on the Workshop page have these maps, and nothing is asked of Steam
		// (tests/game/workshop_page.cfg).
		void test_workshop_command( const sdk::CCommand& command ) {
			g_test_maps.clear( );

			for( int index = 1; index < command.ArgC( ); ++index )
				g_test_maps.push_back( std::strtoull( command.Arg( index ), nullptr, 10 ) );

			// everything of Steam's goes.
			MenusPart&               menus   = g_client.menus( );
			workshop::page_sources_t sources = menus.workshop_sources( );

			sources.m_ask           = &ask_test_maps;
			sources.m_download      = []( void*, const workshop::map_t& ) { return false; };
			sources.m_tick          = []( void*, float ) { g_client.menus( ).m_workshop_here.tick( ); };
			sources.m_stop          = []( void* ) { g_client.menus( ).m_workshop_here.stop( ); };
			sources.m_missing       = nullptr;
			sources.m_is_subscribed = nullptr;
			sources.m_subscribe     = nullptr;
			sources.m_vote          = nullptr;
			sources.m_read_vote     = nullptr;

			const bool listed = menus.m_workshop_page.install( sources );
			menus.connect_workshop_maps( );

			console_print( listed ? "[p2sr] workshop page: %u maps for a test\n" : "[p2sr] workshop page: couldn't take %u maps\n",
			               static_cast< unsigned >( g_test_maps.size( ) ) );
		}

		// p2sr_test_workshop_download [number bytes]: downloads a map through Steam into the client's own folder, or prints
		// how far that is (tests/game/workshop_download.cfg).
		void test_workshop_download_command( const sdk::CCommand& command ) {
			workshop::MapDownload& download = g_client.menus( ).m_workshop_download;

			if( command.ArgC( ) > 2 ) {
				workshop::map_t map;
				map.m_id   = std::strtoull( command.Arg( 1 ), nullptr, 10 );
				map.m_size = std::strtoll( command.Arg( 2 ), nullptr, 10 );
				map.m_name = "Test map";

				console_print( download.start( map ) ? "[p2sr] workshop download: started\n"
				                                     : "[p2sr] workshop download: couldn't start\n" );
				return;
			}

			workshop::download_t shown{ };
			download.read( shown );

			const char* state{ "none" };
			if( shown.m_state != workshop::download_t::state_t::none )
				state = shown.m_state == workshop::download_t::state_t::running ? "running" : "ended";

			console_print( "[p2sr] workshop download: %s, %lld of %lld bytes, file %s, problem %s\n", state,
			               static_cast< long long >( shown.m_received ), static_cast< long long >( shown.m_total ),
			               shown.m_file[ 0 ] ? shown.m_file : "none", shown.m_problem[ 0 ] ? shown.m_problem : "none" );
		}

		// p2sr_test_workshop_page: what the page shows.
		void test_workshop_page_command( const sdk::CCommand& ) {
			const workshop::WorkshopScreen& page   = g_client.menus( ).m_workshop_page;
			const workshop::map_t* const    marked = page.map( page.marked( ) );

			console_print( "[p2sr] workshop page: %s, list %d, %u maps, marked %s, file %s, PB %s\n",
			               page.showing( ) ? "open" : "closed", static_cast< int >( page.list( ) ),
			               static_cast< unsigned >( page.map_count( ) ), marked ? marked->m_name.c_str( ) : "none",
			               marked ? marked->m_file.c_str( ) : "none", page.card( ).m_pb );

			// what Steam said about the marked one.
			const workshop::MapAbout::shown_t& about = page.about( );

			console_print( "[p2sr] workshop card: described %d, %u comments, subscribers %s\n", about.m_described ? 1 : 0,
			               static_cast< unsigned >( about.m_row_count ), about.m_subscribers );

			// the maps on this PC.
			const std::vector< workshop::workshop_map_t >& here = g_client.menus( ).m_workshop_here.maps( );

			const auto coop = std::count_if( here.begin( ), here.end( ),
			                                 []( const workshop::workshop_map_t& map ) { return map.m_coop; } );
			const auto item = std::count_if( here.begin( ), here.end( ),
			                                 []( const workshop::workshop_map_t& map ) { return map.m_item != 0; } );

			console_print( "[p2sr] workshop maps on this PC: %u, %u for coop, %u with a page on the Workshop\n",
			               static_cast< unsigned >( here.size( ) ), static_cast< unsigned >( coop ),
			               static_cast< unsigned >( item ) );
		}

		// -- what the menus show --

		// p2sr_preflight: the pre-run check's lines (tests/game/preflight.cfg).
		void preflight_command( const sdk::CCommand& ) {
			g_client.menus( ).m_preflight.print( &console_print_line, nullptr );
		}

		// p2sr_menu: the chamber the main menu resumes (tests/game/menu_board_pb.cfg).
		void menu_command( const sdk::CCommand& ) {
			const menu::MenuScreen&  menu = g_client.menus( ).m_menu;
			const menu::menu_view_t& view = menu.view( );

			const char* state        = menu.showing( ) ? "open" : "closed";
			const char* continue_map = view.m_has_continue ? view.m_continue_map : "none";

			console_print( "[p2sr] main menu: %s, continue %s, PB %s, WR %s, gap %s, rank %s\n", state,
			               continue_map, view.m_pb, view.m_world_record, view.m_gap,
			               view.m_rank[ 0 ] ? view.m_rank : "none" );
		}

		// the browser's Board tab, on the chamber of map.
		bool open_board( const char* map ) {
			cm::CmScreen&      browser = g_client.menus( ).m_cm;
			const std::int32_t index   = cm::map_index( map );

			if( index < 0 || !browser.open( ) )
				return false;

			browser.select_chamber( index );
			browser.panel( ).show_board( true );

			return true;
		}

		// how many of a board's runners have a Steam id, and how many of those show a picture.
		struct runner_counts_t {
			unsigned m_known;
			unsigned m_friends;
			unsigned m_friend_pictures;
			unsigned m_stranger_pictures;
		};

		void count_runner( const boards::board_row_t& row, std::size_t runner, runner_counts_t& counts ) {
			if( row.m_ids[ runner ] == 0 )
				return;

			const bool is_friend   = row.m_friends[ runner ];
			const bool has_picture = row.m_avatars[ runner ][ 0 ] != '\0';

			++counts.m_known;

			if( is_friend )
				++counts.m_friends;

			if( has_picture )
				++( is_friend ? counts.m_friend_pictures : counts.m_stranger_pictures );
		}

		// p2sr_test_board_account <button>: a button of the boards account's row (tests/game/board_submit.cfg).
		void test_board_account_command( const sdk::CCommand& command ) {
			board_submit::BoardSubmit& account = g_client.menus( ).m_board_submit;
			const auto                 button  = static_cast< std::size_t >( std::atoi( command.Arg( 1 ) ) );

			console_print( "[p2sr] board submit: pressed \"%s\"\n", account.row( ).label( button ) );
			account.press( button );
		}

		// p2sr_test_board_pictures [map]: counts the board's rows and their Steam pictures, on that
		// chamber's Board tab when a map is given (tests/game/board_avatars.cfg).
		void test_board_pictures_command( const sdk::CCommand& command ) {
			const bool has_map = command.ArgC( ) > 1;

			if( has_map && !open_board( command.Arg( 1 ) ) ) {
				console_print( "[p2sr] board pictures: couldn't open the browser on %s\n", command.Arg( 1 ) );
				return;
			}

			// a coop row has two runners.
			const boards::board_panel_t& board = g_client.menus( ).m_cm.panel( ).board_panel( );
			runner_counts_t              counts{ };

			for( std::size_t row = 0; row < board.m_count; ++row ) {
				count_runner( board.m_rows[ row ], 0, counts );
				count_runner( board.m_rows[ row ], 1, counts );
			}

			console_print( "[p2sr] board pictures: %u rows, %u runners with a Steam id, %u friends (%u with a "
			               "picture), %u others (%u with a picture)\n",
			               static_cast< unsigned >( board.m_count ), counts.m_known, counts.m_friends,
			               counts.m_friend_pictures, counts.m_known - counts.m_friends, counts.m_stranger_pictures );
		}

		// -- the pause menu --

		// takes Select chamber, picks the map in its list and loads it, as a click on each would.
		void select_chamber( pause::PauseScreen& screen, const char* map ) {
			screen.activate( pause::entry_t::select_chamber );

			// no list opens where the entry can't act, or where it goes back to the Practice screen.
			if( !screen.picking( ) ) {
				console_print( "[p2sr] pause menu: no chamber list: %s\n", screen.view( ).m_select_note );
				return;
			}

			// is the map in the list?
			const auto chapter = static_cast< std::int32_t >( cm::chapter_of( map ) );
			const bool listed  = screen.show_chapter( chapter ) && screen.pick_chamber( cm::map_index( map ) );

			console_print( "[p2sr] pause menu: select chamber %s, list %s, %u chambers\n", map,
			               listed ? "picked it" : "doesn't hold it",
			               static_cast< unsigned >( screen.chamber_count( ) ) );

			// load it, or close the list again.
			if( listed )
				screen.load_chamber( );
			else
				screen.key( ui_key::escape );
		}

		// chooses the open menu's entry of that name.
		void choose_pause_entry( pause::PauseScreen& screen, std::string_view name ) {
			struct entry_name_t {
				const char*    m_name;
				pause::entry_t m_entry;
			};

			constexpr entry_name_t entries[]{
			    { "resume", pause::entry_t::resume },
			    { "restart", pause::entry_t::restart },
			    { "settings", pause::entry_t::settings },
			    { "exit", pause::entry_t::exit_to_menu },
			    { "quit", pause::entry_t::quit },
			    { "hud_layout", pause::entry_t::hud_layout },
			    { "hub", pause::entry_t::go_to_hub },
			};

			for( const entry_name_t& entry : entries ) {
				if( name == entry.m_name )
					screen.activate( entry.m_entry );
			}
		}

		// p2sr_pause [entry]: chooses an entry of the open pause menu, then prints its state. mode flips
		// its Run/Practice switch as Tab does (tests/game/pause.cfg, pause_select_chamber.cfg).
		void pause_command( const sdk::CCommand& command ) {
			MenusPart&             menus  = g_client.menus( );
			pause::PauseScreen&    screen = menus.m_pause;
			const std::string_view name   = command.Arg( 1 );

			// an entry needs the menu open.
			if( screen.showing( ) ) {
				if( name == "mode" )
					screen.key( ui_key::tab );
				else if( name == "chamber" && command.ArgC( ) > 2 )
					select_chamber( screen, command.Arg( 2 ) );
				else
					choose_pause_entry( screen, name );
			}

			console_print( "[p2sr] pause menu: %s, game %s, game ui %s, takeover %s\n",
			               screen.showing( ) ? "open" : "closed",
			               g_client.game_state( ).m_paused ? "paused" : "running",
			               menus.m_pause_takeover.game_ui_visible( ) ? "up" : "down",
			               menus.m_pause_takeover.hooked( ) ? "hooked" : "not hooked" );
		}

		// -- the console --

		// a key of the input line, by the name p2sr_console gives it.
		struct console_key_t {
			const char*  m_name;
			std::int32_t m_key;
			bool         m_control;
			bool         m_shift;
		};

		constexpr console_key_t console_keys[]{
		    { "up", ui_key::up, false, false },
		    { "down", ui_key::down, false, false },
		    { "tab", ui_key::tab, false, false },
		    { "shift_tab", ui_key::tab, false, true },
		    { "select_all", ui_key::a, true, false },
		};

		// Ctrl+V with this text, without leaving it on the player's clipboard.
		void paste_in_console( console::Console& console, const std::string& text ) {
			// keep what the clipboard holds.
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			// paste the text.
			os::copy_text( text.c_str( ) );
			console.key( ui_key::v, true, false );
			console.frame( );

			// put it back. a clipboard without text before is left empty.
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		// Ctrl+C or Ctrl+X, and prints what that put on the clipboard.
		void copy_from_console( console::Console& console, std::int32_t key ) {
			// keep what the clipboard holds.
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			// copy or cut.
			console.key( key, true, false );
			console.frame( );

			// print it on one line.
			std::string copied;
			os::paste_text( copied );
			std::replace( copied.begin( ), copied.end( ), '\n', '|' );

			console_print( "[p2sr] console clipboard: %s\n", copied.c_str( ) );

			// put it back. a clipboard without text before is left empty.
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		void act_on_console( console::Console& console, const sdk::CCommand& command ) {
			const std::string_view action = command.Arg( 1 );
			const std::string      text   = words_from( command, 2 );

			// open and close it.
			if( action == "open" && g_client.feature_active( feature_t::console ) )
				console.open( );
			else if( action == "close" )
				console.close( );

			// type, and look through the output.
			else if( action == "type" )
				console.set_input( text.c_str( ) );
			else if( action == "submit" )
				console.submit( );
			else if( action == "filter" )
				console.set_filter( text.c_str( ) );

			// select output as a drag does, or part of the input line.
			else if( action == "select" && command.ArgC( ) == 6 )
				console.select_output( number_argument( command, 2 ), number_argument( command, 3 ), number_argument( command, 4 ),
				                       number_argument( command, 5 ) );
			else if( action == "select_input" && command.ArgC( ) == 4 )
				console.select_input( number_argument( command, 2 ), number_argument( command, 3 ) );

			// the clipboard.
			else if( action == "copy" )
				copy_from_console( console, ui_key::c );
			else if( action == "cut" )
				copy_from_console( console, ui_key::x );
			else if( action == "paste" )
				paste_in_console( console, text );

			// the other keys.
			for( const console_key_t& key : console_keys ) {
				if( action == key.m_name )
					console.key( key.m_key, key.m_control, key.m_shift );
			}
		}

		void print_console_state( const console::Console& console ) {
			EngineBridge&     engine      = g_client.game( ).m_engine;
			const ConsoleLog* log         = engine.console_log( );
			const std::size_t suggestions = console.suggestion_count( );

			const bool        hooked       = g_client.menus( ).m_console_takeover.hooked( );
			const char*       state        = console.showing( ) ? "open" : "closed";
			const char*       game_console = engine.console_visible( ) ? "visible" : "hidden";
			const char*       takeover     = hooked ? "hooked" : "not hooked";
			const char*       capture      = log ? "on" : "off";
			const std::size_t lines        = log ? log->count( ) : 0;

			// the first suggestion by name.
			std::string first;

			if( suggestions )
				first = std::string{ ", first " } + console.suggestions( )[ 0 ].m_name;

			console_print( "[p2sr] console: %s, game console %s, takeover %s, capture %s (%zu lines), %zu shown, %zu "
			               "suggestions%s, %zu history\n",
			               state, game_console, takeover, capture, lines, console.row_count( ), suggestions,
			               first.c_str( ), console.history_size( ) );
		}

		void print_console( const console::Console& console ) {
			print_console_state( console );

			// the three newest shown lines, oldest first; the state line isn't among them yet.
			const std::size_t newest = std::min< std::size_t >( console.row_count( ), 3 );

			for( std::size_t index = newest; index > 0; --index )
				console_print( "[p2sr] console line: %s\n", console.rows( )[ index - 1 ].m_text );

			// the input line, with its selection in brackets.
			std::size_t       start{ };
			std::size_t       end{ };
			const std::string input    = console.input( );
			const bool        selected = console.input_selection( start, end );

			const std::string before = input.substr( 0, start );
			const std::string inside = input.substr( start, end - start );
			const std::string after  = input.substr( end );

			console_print( "[p2sr] console input: %s%s%s%s%s\n", before.c_str( ), selected ? "[" : "", inside.c_str( ),
			               selected ? "]" : "", after.c_str( ) );
		}

		// p2sr_console [action]: acts on the client's console through its own input, then prints its
		// state (tests/game/console.cfg).
		void console_command( const sdk::CCommand& command ) {
			console::Console& console = g_client.menus( ).m_console;

			act_on_console( console, command );

			// the state as of the next frame's work, which runs a submitted line.
			console.frame( );
			print_console( console );
		}
	}

	void MenusPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the screens' starts.
		engine.add_command( "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.",
		                    &cm_play_command );

		engine.add_command( "p2sr_fullgame_new", "Play the selected category through the Full game screen.",
		                    &fullgame_new_command );

		engine.add_command( "p2sr_practice_start",
		                    "Start a map in practice through the Practice screen: p2sr_practice_start <map> [cm|nocm].",
		                    &practice_start_command );

		engine.add_command(
		    "p2sr_practice_partner",
		    "Start a coop map in practice with a recorded partner through the Practice screen: p2sr_practice_partner "
		    "<map>.",
		    &practice_partner_command );

		// what the menus show.
		engine.add_command( "p2sr_preflight",
		                    "Print the pre-run check: what keeps an attempt from counting or from showing as verified.",
		                    &preflight_command );

		engine.add_command( "p2sr_menu", "Print the main menu's Continue card and recent PBs.", &menu_command );

		// the pause menu and the console.
		engine.add_word_command( "p2sr_pause", "Show the pause menu's state, or choose an entry of the open one",
		                         "resume|restart|settings|exit|quit|hud_layout|hub|mode|chamber <map>", &pause_command );

		engine.add_word_command( "p2sr_console", "Show the client's console's state, or act on it",
		                         "open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|"
		                         "select_input <from> <to>|up|down|tab|shift_tab|select_all|copy|cut|paste <text>",
		                         &console_command );

		// the rest only for a scripted check.
		if( !m_client->test_mode( ) )
			return;

		engine.add_command( "p2sr_test_board_account",
		                    "Press a button of the boards account's row, 0 for the one at the right (test mode only): "
		                    "p2sr_test_board_account <button>.",
		                    &test_board_account_command );

		engine.add_command( "p2sr_test_board_pictures",
		                    "Open the browser's Board tab on a chamber and count its rows' pictures (test mode only): "
		                    "p2sr_test_board_pictures [map].",
		                    &test_board_pictures_command );

		engine.add_command( "p2sr_test_checklist",
		                    "Open the runner checklist as a first start does, or print its lines (test mode only): "
		                    "p2sr_test_checklist [first].",
		                    &test_checklist_command );

		engine.add_command( "p2sr_test_workshop",
		                    "Fill the Workshop page's lists with these maps, without asking Steam (test mode only): "
		                    "p2sr_test_workshop <number>...",
		                    &test_workshop_command );

		engine.add_command( "p2sr_test_workshop_download",
		                    "Download a workshop map through Steam, or print how far it is (test mode only): "
		                    "p2sr_test_workshop_download [<number> <bytes>].",
		                    &test_workshop_download_command );

		engine.add_command( "p2sr_test_workshop_page", "Print what the Workshop page shows (test mode only).",
		                    &test_workshop_page_command );
	}
}
