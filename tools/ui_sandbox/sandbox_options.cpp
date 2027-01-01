// ui_sandbox's command line: each flag and what it sets in options_t.
#include "sandbox_common.h"

#include "hud/hud_layout.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace p2sr::sandbox {
	namespace {
		// one line per flag, in the order parse reads them. A plain argument is the .rml document.
		constexpr const char* usage{
		    "usage: ui_sandbox [flags] [document.rml]   (no flag hides the window: use --hidden or --screenshot)\n"
		    "  -h, --help                  this text\n"
		    "  --hidden                    off-screen window that is never shown (implied by --screenshot, --record)\n"
		    "  --screenshot FILE.png       write a PNG after --wait seconds, then exit\n"
		    "  --record DIR                render a clip into DIR (--frames N, --fps F, --warmup N, --frame-times)\n"
		    "  --timeline FILE             script for --record\n"
		    "  --jumps                     press every switch of the screen, print what moves or appears in one frame\n"
		    "  --wait S, --width W, --height H   capture delay and window size\n"
		    "  --game DIR                  Linux: the Portal 2 folder, whose DXVK-native and SDL2 it uses (also P2SR_GAME)\n"
		    "  --mid WHAT                  change just before the capture: dropdown|toast|hover X Y|close|section "
		    "NAME|keys LIST|menu NAME [X]|row NAME\n"
		    "  --hud [layout|coop|long]    the HUD; --hud-editor [state]; --hud-option A B C; --hud-element DOC\n"
		    "  --badge STATE               run badge: legal|fixes|modpacks|mods|both|plugins|cheats|...\n"
		    "  --compare pb|best|wr        what the HUD splits compare against\n"
		    "  --settings [section] [n]    Settings (--scaling smooth|point, --set SETTING VALUE, --colour NAME, --by-place [state], "
		    "--sar-import [state], --board-account unlinked|sar|waiting|checking|linked|named|unreached|refused)\n"
		    "  --menu, --in-map, --invite, --checklist [done|nosar], --available, --dropdown\n"
		    "  --player noname|unknown|offline|loading\n"
		    "  --mods [id], --custom-actions [state], --viewsnaps [state], --triggers [screen]\n"
		    "  --fullgame-menu [stage], --cm [imported|loading|long|play|stats|board [map]], --cm-finish "
		    "[state], --workshop-finish [state]\n"
		    "  --practice [partner [state] [orange]] [takeover [state]], --partner [needed|downloading|ready|missing], --demos, --workshop "
		    "[empty|offline|download|voted|plain|white|delete|delete-game], "
		    "--coop-lobby [screen], --session [practice] [place]\n"
		    "  --pause [chambers|swap|swap-off|hub|demo], --preflight, --chapter N, --gpu "
		    "nvidia|amd [off|on|boost]\n"
		    "  --loading [fullgame] [hung] [workshop FILE], --boot [stage], --switching [instant], --console [state], --chat [state], "
		    "--toasts [one|long|stack]\n"
		    "  --stylesheet FILE, --unstyle, --switch N, --probe A B\n" };

		// the command line, read from left to right.
		struct arguments_t {
			int    m_count;
			char** m_values;
			int    m_index{ };  // the flag being read, or the last word it took

			// are there this many words left?
			bool more( int words = 1 ) const {
				return m_index + words < m_count;
			}

			// the next word, "" after the last one.
			std::string peek( ) const {
				return more( ) ? m_values[ m_index + 1 ] : "";
			}

			// only when more( ) says there is one.
			const char* take( ) {
				return m_values[ ++m_index ];
			}

			int take_number( ) {
				return std::atoi( take( ) );
			}

			bool take_word( const char* word ) {
				if( peek( ) != word )
					return false;

				++m_index;

				return true;
			}

			// takes the next word into value when it is one of these.
			bool take_one_of( std::initializer_list< const char* > words, std::string& value ) {
				const std::string next = peek( );

				if( std::find( words.begin( ), words.end( ), next ) == words.end( ) )
					return false;

				value = take( );

				return true;
			}

			// takes the next word when it is neither a flag nor the document.
			void take_name( std::string& value ) {
				const std::string next = peek( );

				if( more( ) && next[ 0 ] != '-' && next.find( ".rml" ) == std::string::npos )
					value = take( );
			}
		};

		// -- flags with words of their own --

		void read_hud( options_t& options, arguments_t& arguments ) {
			options.m_hud             = true;
			const std::string variant = arguments.peek( );
			options.m_hud_coop        = variant == "coop";
			options.m_hud_long        = variant == "long";

			// is it a layout, or one of the sample's states?
			hud::layout_id_t layout{ };
			bool             named = hud::layout_named( variant.c_str( ), layout ) || variant.rfind( "partner-", 0 ) == 0;

			for( const char* state :
			     { "demo", "nobar", "clean", "leave", "leave-clean", "maps", "present", "coop-splits", "coop-done",
			       "coop-long", "viewsnap", "viewsnap-available", "viewsnap-no-key", "takeover", "takeover-cover", "subtitles",
			       "subtitles-long", "subtitles-two" } )
				named = named || variant == state;

			// the word is taken only if it named something.
			if( named )
				options.m_hud_layout = variant;

			if( options.m_hud_coop || options.m_hud_long || !options.m_hud_layout.empty( ) )
				++arguments.m_index;
		}

		void read_hud_editor( options_t& options, arguments_t& arguments ) {
			options.m_hud        = true;
			options.m_hud_editor = true;
			arguments.take_one_of( { "drag", "top", "hidden", "every", "nobar", "options", "options-end", "picker",
			                         "search", "picker-edit", "picker-edit-right", "share", "import", "resize", "ask" },
			                       options.m_hud_editor_state );
		}

		void read_hud_option( options_t& options, arguments_t& arguments ) {
			// the element, the option and the value.
			for( int word = 0; word < 3; ++word )
				options.m_hud_options.push_back( arguments.take( ) );
		}

		void read_hud_element( options_t& options, arguments_t& arguments ) {
			options.m_hud_elements.push_back( arguments.take( ) );
		}

		void read_settings( options_t& options, arguments_t& arguments ) {
			options.m_settings = true;
			arguments.take_name( options.m_settings_section );

			// then the sub-section's number.
			const std::string next = arguments.peek( );

			if( arguments.more( ) && next[ 0 ] >= '1' && next[ 0 ] <= '9' )
				options.m_settings_subsection = arguments.take_number( );
		}

		void read_checklist( options_t& options, arguments_t& arguments ) {
			options.m_checklist = true;
			arguments.take_name( options.m_checklist_state );
		}

		void read_mods( options_t& options, arguments_t& arguments ) {
			options.m_mods = true;
			arguments.take_name( options.m_mods_view );
		}

		void read_sar_import( options_t& options, arguments_t& arguments ) {
			options.m_sar_import       = true;
			options.m_settings         = true;
			options.m_settings_section = "Import";

			if( !arguments.take_one_of( { "empty", "nothing", "expanded", "off", "search", "aliases" }, options.m_sar_import_state ) )
				return;

			if( options.m_sar_import_state == "search" && arguments.more( ) )
				options.m_sar_import_query = arguments.take( );
		}

		void read_custom_actions( options_t& options, arguments_t& arguments ) {
			options.m_custom_actions = true;
			arguments.take_one_of( { "list", "editor", "remap_key", "remap", "keys", "map" },
			                       options.m_custom_actions_state );
		}

		void read_viewsnaps( options_t& options, arguments_t& arguments ) {
			options.m_viewsnaps = true;
			arguments.take_one_of( { "builtin", "edit", "long", "unread", "reset", "share", "import", "import-own",
			                         "record", "run", "menu", "left", "collapsed", "empty", "page", "page-revert",
			                         "page-broken" },
			                       options.m_viewsnaps_state );
		}

		void read_by_place( options_t& options, arguments_t& arguments ) {
			options.m_settings         = true;
			options.m_settings_section = "Console";
			options.m_by_place         = "tag";
			arguments.take_one_of( { "tag", "editor", "maps", "new", "filter" }, options.m_by_place );
		}

		void read_cm( options_t& options, arguments_t& arguments ) {
			options.m_cm = true;

			// --cm loading: the times come half a second late. long: hour-long times. play: Play pressed with
			// problems, so the pre-run check holds the start.
			options.m_cm_imported = arguments.take_word( "imported" ) || options.m_cm_imported;
			options.m_cm_loading  = arguments.take_word( "loading" ) || options.m_cm_loading;
			options.m_cm_long     = arguments.take_word( "long" ) || options.m_cm_long;
			options.m_cm_play     = arguments.take_word( "play" ) || options.m_cm_play;

			// --cm stats [map] or board [map]: that tab, on Portal Carousel or the map.
			std::string tab;

			if( !arguments.take_one_of( { "stats", "board" }, tab ) )
				return;

			options.m_cm_board = tab == "board";
			options.m_stats    = "sp_a1_intro2";

			if( arguments.more( ) && arguments.peek( )[ 0 ] != '-' )
				options.m_stats = arguments.take( );
		}

		void read_fullgame_menu( options_t& options, arguments_t& arguments ) {
			options.m_fullgame_menu = true;

			// --fullgame-menu stats [many] | empty: the runs page; many has over 1000 attempts, 70 of them finished.
			// livesplit | livesplit-one | livesplit-start | imported: the LiveSplit import. board | board-sp |
			// board-long | board-download: the Board tab. sp_ch9 or another category's id: its page.
			const std::string stage = arguments.peek( );

			if( stage.rfind( "board", 0 ) == 0 || stage.rfind( "sp_", 0 ) == 0 ) {
				options.m_stats = arguments.take( );
				return;
			}

			if( arguments.take_one_of( { "livesplit", "livesplit-one", "livesplit-start", "imported", "empty" },
			                           options.m_stats ) )
				return;

			if( arguments.take_word( "stats" ) )
				options.m_stats = arguments.take_word( "many" ) ? "many" : "stats";
		}

		// --practice [partner [state] [orange]] [takeover [state]], a state being unknown, downloading, ready, no_demo
		// or failed.
		void read_practice( options_t& options, arguments_t& arguments ) {
			options.m_practice = true;

			if( arguments.take_word( "partner" ) ) {
				options.m_practice_partner = "downloading";
				arguments.take_one_of( { "unknown", "downloading", "ready", "no_demo", "failed" },
				                       options.m_practice_partner );

				if( arguments.take_word( "orange" ) )
					options.m_practice_partner += " orange";
			}

			if( arguments.take_word( "takeover" ) ) {
				options.m_practice_takeover = "ready";
				arguments.take_one_of( { "unknown", "downloading", "ready", "no_demo", "failed" },
				                       options.m_practice_takeover );
			}
		}

		void read_partner( options_t& options, arguments_t& arguments ) {
			options.m_partner = "needed";
			arguments.take_one_of( { "needed", "downloading", "ready", "missing" }, options.m_partner );
		}

		// --workshop [empty|offline|download|voted|plain|white|delete|delete-game]: no maps, no Steam, a download that
		// runs, a map with a thumbs down, one without a description and comments, white pictures, or Delete pressed on a map
		// of the client's own or on one of the game's.
		void read_workshop( options_t& options, arguments_t& arguments ) {
			options.m_workshop = "full";
			arguments.take_one_of( { "empty", "offline", "download", "voted", "plain", "white", "delete-game", "delete" },
			                       options.m_workshop );
		}

		// --loading [fullgame] [hung] [workshop FILE]: fullgame shows a run's time on it, hung is a coop load that stands
		// still, with its Leave button, and workshop loads a workshop map with this picture.
		void read_loading( options_t& options, arguments_t& arguments ) {
			options.m_loading          = true;
			options.m_loading_fullgame = arguments.take_word( "fullgame" ) || options.m_loading_fullgame;
			options.m_loading_hung     = arguments.take_word( "hung" ) || options.m_loading_hung;

			if( arguments.take_word( "workshop" ) )
				arguments.take_name( options.m_loading_picture );
		}

		// --boot [stage]: the boot screen with its bar at an engine start-up stage (boot_screen.cpp); "none"
		// leaves it empty.
		void read_boot( options_t& options, arguments_t& arguments ) {
			options.m_loading = true;
			options.m_boot    = "g_ClientDLL->Init";

			if( arguments.more( ) && arguments.peek( )[ 0 ] != '-' )
				options.m_boot = arguments.take( );
		}

		// --switching [instant]: a restart's switching screen.
		void read_switching( options_t& options, arguments_t& arguments ) {
			options.m_loading   = true;
			options.m_switching = "runs";
			arguments.take_one_of( { "instant" }, options.m_switching );
		}

		void read_gpu( options_t& options, arguments_t& arguments ) {
			options.m_gpu = arguments.take( );
			arguments.take_one_of( { "off", "on", "boost" }, options.m_gpu_value );
		}

		void read_triggers( options_t& options, arguments_t& arguments ) {
			options.m_triggers = true;
			arguments.take_one_of( { "page", "editor", "share", "import", "revert", "make", "removed", "stop", "left",
			                         "collapsed", "inputs", "ghosts" },
			                       options.m_triggers_screen );
		}

		void read_console( options_t& options, arguments_t& arguments ) {
			options.m_console = true;
			arguments.take_one_of( { "output", "complete", "search", "select", "drag", "tall", "short", "hover" },
			                       options.m_console_state );
		}

		void read_chat( options_t& options, arguments_t& arguments ) {
			options.m_chat = true;
			arguments.take_one_of( { "feed", "box", "select", "fade", "partner" }, options.m_chat_state );
		}

		void read_session( options_t& options, arguments_t& arguments ) {
			options.m_session          = true;
			options.m_pause            = true;  // the menu shows beside the panel
			options.m_session_practice = arguments.take_word( "practice" ) || options.m_session_practice;
			arguments.take_one_of( { "cm", "partner", "story", "host", "fullgame", "viewsnaps", "takeover" },
			                       options.m_session_place );
		}

		void read_pause( options_t& options, arguments_t& arguments ) {
			options.m_pause = true;

			if( arguments.take_word( "chambers" ) )
				options.m_pause_chambers = true;
			else
				arguments.take_one_of( { "swap", "swap-off", "hub", "demo" }, options.m_pause_state );
		}

		void read_preflight( options_t& options, arguments_t& ) {
			options.m_pause     = true;
			options.m_preflight = true;
		}

		void read_cm_finish( options_t& options, arguments_t& arguments ) {
			options.m_cm_finish = true;
			arguments.take_one_of( { "pb", "wr", "friends", "slower", "noboard", "cheated", "unguarded", "guest",
			                         "partner", "partner-splits", "splits", "practice", "browse", "coop", "splits-best",
			                         "splits-wr", "splits-run", "splits-pick", "submitted" },
			                       options.m_cm_finish_state );
		}

		void read_workshop_finish( options_t& options, arguments_t& arguments ) {
			options.m_workshop_finish = true;
			arguments.take_one_of( { "pb", "first", "slower", "cheated", "save", "long", "black", "next", "away" },
			                       options.m_workshop_finish_state );
		}

		void read_coop_lobby( options_t& options, arguments_t& arguments ) {
			options.m_coop_lobby = true;
			arguments.take_one_of( { "host", "campaign", "dropped", "guest", "stars", "workshop", "workshop-guest" },
			                       options.m_coop_lobby_screen );
		}

		void read_mid( options_t& options, arguments_t& arguments ) {
			options.m_mid = arguments.take( );

			// some changes name what they change.
			if( options.m_mid == "section" && arguments.more( ) )
				options.m_mid_section = arguments.take( );
			else if( options.m_mid == "keys" && arguments.more( ) )
				options.m_mid_keys = arguments.take( );
			else if( options.m_mid == "menu" && arguments.more( ) ) {
				options.m_mid_menu = arguments.take( );
				options.m_mid_x    = arguments.more( ) && arguments.peek( )[ 0 ] != '-' ? arguments.take_number( ) : -1;
			}
			else if( options.m_mid == "row" && arguments.more( ) )
				options.m_mid_row = arguments.take( );
			else if( options.m_mid == "hover" && arguments.more( 2 ) ) {
				options.m_mid_x = arguments.take_number( );
				options.m_mid_y = arguments.take_number( );
			}
		}

		void read_fps( options_t& options, arguments_t& arguments ) {
			options.m_record_fps = std::max( 1, arguments.take_number( ) );
		}

		void read_warmup( options_t& options, arguments_t& arguments ) {
			options.m_warmup = std::max( 0, arguments.take_number( ) );
		}

		void read_wait( options_t& options, arguments_t& arguments ) {
			options.m_wait = static_cast< float >( std::atof( arguments.take( ) ) );
		}

		void read_toasts( options_t& options, arguments_t& arguments ) {
			options.m_toasts = "stack";
			arguments.take_one_of( { "one", "long", "stack" }, options.m_toasts );
		}

		void read_set( options_t& options, arguments_t& arguments ) {
			const char* setting = arguments.take( );
			const char* value   = arguments.take( );
			options.m_set.emplace_back( setting, value );
		}

		void read_probe( options_t& options, arguments_t& arguments ) {
			const char* screen = arguments.take( );
			const char* action = arguments.take( );
			options.m_probes.emplace_back( screen, action );
		}

		// -- the tables --

		// a flag that only turns something on.
		struct switch_t {
			const char* m_flag;
			bool options_t::* m_sets;
		};

		// a flag that takes one word, kept as it is.
		struct text_t {
			const char* m_flag;
			std::string options_t::* m_sets;
		};

		// a flag that takes one whole number.
		struct number_t {
			const char*  m_flag;
			std::int32_t options_t::* m_sets;
		};

		// a flag that reads for itself; it isn't one without this many words after it.
		struct flag_t {
			const char* m_flag;
			int         m_needs;
			void ( *m_read )( options_t& options, arguments_t& arguments );
		};

		constexpr switch_t switches[]{
		    { "--help", &options_t::m_help },
		    { "-h", &options_t::m_help },
		    { "--hidden", &options_t::m_hidden },
		    { "--in-map", &options_t::m_in_map },
		    { "--menu", &options_t::m_menu },
		    { "--invite", &options_t::m_invite },
		    { "--demos", &options_t::m_demos },
		    { "--available", &options_t::m_all_available },
		    { "--dropdown", &options_t::m_dropdown },
		    { "--frame-times", &options_t::m_frame_times },
		    { "--unstyle", &options_t::m_unstyle },
		    { "--jumps", &options_t::m_jumps },
		};

		constexpr text_t texts[]{
		    { "--scaling", &options_t::m_scaling },
		    { "--colour", &options_t::m_colour },
		    { "--record", &options_t::m_record },
		    { "--timeline", &options_t::m_timeline },
		    { "--screenshot", &options_t::m_screenshot },
		    { "--game", &options_t::m_game },
		    { "--badge", &options_t::m_badge },
		    { "--compare", &options_t::m_compare },
		    { "--stylesheet", &options_t::m_stylesheet },
		    { "--player", &options_t::m_player },
		    { "--board-account", &options_t::m_board_account },
		};

		constexpr number_t numbers[]{
		    { "--chapter", &options_t::m_chapter },
		    { "--frames", &options_t::m_record_frames },
		    { "--switch", &options_t::m_switch_page },
		    { "--width", &options_t::m_width },
		    { "--height", &options_t::m_height },
		};

		constexpr flag_t flags[]{
		    { "--hud", 0, &read_hud },
		    { "--hud-editor", 0, &read_hud_editor },
		    { "--hud-option", 3, &read_hud_option },
		    { "--hud-element", 1, &read_hud_element },
		    { "--settings", 0, &read_settings },
		    { "--checklist", 0, &read_checklist },
		    { "--mods", 0, &read_mods },
		    { "--sar-import", 0, &read_sar_import },
		    { "--custom-actions", 0, &read_custom_actions },
		    { "--viewsnaps", 0, &read_viewsnaps },
		    { "--by-place", 0, &read_by_place },
		    { "--cm", 0, &read_cm },
		    { "--fullgame-menu", 0, &read_fullgame_menu },
		    { "--practice", 0, &read_practice },
		    { "--partner", 0, &read_partner },
		    { "--workshop", 0, &read_workshop },
		    { "--loading", 0, &read_loading },
		    { "--boot", 0, &read_boot },
		    { "--switching", 0, &read_switching },
		    { "--gpu", 1, &read_gpu },
		    { "--triggers", 0, &read_triggers },
		    { "--console", 0, &read_console },
		    { "--chat", 0, &read_chat },
		    { "--session", 0, &read_session },
		    { "--pause", 0, &read_pause },
		    { "--preflight", 0, &read_preflight },
		    { "--cm-finish", 0, &read_cm_finish },
		    { "--workshop-finish", 0, &read_workshop_finish },
		    { "--coop-lobby", 0, &read_coop_lobby },
		    { "--mid", 1, &read_mid },
		    { "--fps", 1, &read_fps },
		    { "--warmup", 1, &read_warmup },
		    { "--wait", 1, &read_wait },
		    { "--toasts", 0, &read_toasts },
		    { "--probe", 2, &read_probe },
		    { "--set", 2, &read_set },
		};

		// reads the flag and its words; false when the sandbox has no such flag, or words are missing.
		bool read_flag( const std::string& flag, options_t& options, arguments_t& arguments ) {
			// the first table that has the flag reads it.
			for( const switch_t& entry : switches ) {
				if( flag == entry.m_flag ) {
					options.*entry.m_sets = true;
					return true;
				}
			}

			// a flag with a word after it.
			for( const text_t& entry : texts ) {
				if( flag == entry.m_flag && arguments.more( ) ) {
					options.*entry.m_sets = arguments.take( );
					return true;
				}
			}

			// with a number.
			for( const number_t& entry : numbers ) {
				if( flag == entry.m_flag && arguments.more( ) ) {
					options.*entry.m_sets = arguments.take_number( );
					return true;
				}
			}

			// and the ones that read for themselves.
			for( const flag_t& entry : flags ) {
				if( flag == entry.m_flag && ( entry.m_needs == 0 || arguments.more( entry.m_needs ) ) ) {
					entry.m_read( options, arguments );
					return true;
				}
			}

			return false;
		}
	}

	options_t parse( int count, char** arguments ) {
		options_t   options;
		arguments_t words{ count, arguments };

		for( words.m_index = 1; words.m_index < count; ++words.m_index ) {
			const std::string argument = arguments[ words.m_index ];

			if( read_flag( argument, options, words ) )
				continue;

			// only the first unknown flag is reported.
			if( argument[ 0 ] != '-' )
				options.m_document = argument;
			else if( options.m_unknown.empty( ) )
				options.m_unknown = argument;
		}

		// without a document, the UI test document (ui/test/test.rml).
		if( options.m_document.empty( ) )
			options.m_document = "test/test.rml";

		// a capture (a screenshot or a recording) never shows a window: it
		// runs while someone uses this computer.
		if( !options.m_screenshot.empty( ) || options.steps( ) )
			options.m_hidden = true;

		return options;
	}

	bool exit_for_usage( const options_t& options, int& exit_code ) {
		if( !options.m_help && options.m_unknown.empty( ) )
			return false;

		if( !options.m_unknown.empty( ) )
			std::fprintf( stderr, "ui_sandbox: unknown flag, or a flag missing its value: %s\n\n",
			              options.m_unknown.c_str( ) );

		std::fputs( usage, options.m_help ? stdout : stderr );
		exit_code = options.m_help ? 0 : 2;

		return true;
	}
}
