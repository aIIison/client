#include "sandbox_common.h"

#include "os.h"
#include "hud/crosshair.h"
#include "sample_settings.h"
#include "text.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "version.h"
#include "window.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <utility>

namespace p2sr::sandbox {
	namespace {
		// the release a development build offers in the sample (#1054).
		constexpr const char* sample_offer{ "0.5.0-beta.2" };

		// one line per flag, in the order parse reads them. A plain argument is the .rml document.
		constexpr const char* usage{
		    "usage: ui_sandbox [flags] [document.rml]   (no flag hides the window: use --hidden or --screenshot)\n"
		    "  -h, --help                  this text\n"
		    "  --hidden                    off-screen window that is never shown (implied by --screenshot, --record)\n"
		    "  --screenshot FILE.png       write a PNG after --wait seconds, then exit\n"
		    "  --record DIR                render a clip into DIR (--frames N, --fps F, --warmup N, --frame-times)\n"
		    "  --timeline FILE             script for --record\n"
		    "  --wait S, --width W, --height H   capture delay and window size\n"
		    "  --game DIR                  Portal 2 folder (Linux; also P2SR_GAME)\n"
		    "  --mid WHAT                  change just before the capture: dropdown|toast|hover X Y|close|section "
		    "NAME|keys LIST|menu NAME|row NAME\n"
		    "  --hud [layout|coop|long]    the HUD; --hud-editor [state]; --hud-option A B C; --hud-element DOC\n"
		    "  --badge STATE               run badge: legal|fixes|modpacks|mods|both|plugins|cheats|...\n"
		    "  --compare pb|best|wr        what the HUD splits compare against\n"
		    "  --settings [section] [n]    Settings (--scaling smooth|point, --colour NAME, --by-place [state], "
		    "--sar-import [state])\n"
		    "  --menu, --in-map, --invite, --import-offer [nosar], --available, --dropdown\n"
		    "  --mods [id], --modpacks, --custom-actions [state], --viewsnaps [state], --triggers [screen]\n"
		    "  --fullgame, --fullgame-menu [stage], --cm [imported|loading|long|play|stats|board [map]], --cm-finish "
		    "[state]\n"
		    "  --practice [partner [state] [orange]], --demos, --coop-lobby [screen], --session [practice] [place]\n"
		    "  --pause [chambers|swap|swap-off], --preflight, --chapter N, --options [video|audio|controls], --gpu "
		    "nvidia|amd [off|on|boost]\n"
		    "  --loading [fullgame], --boot [stage], --switching [instant], --console [state], --chat [state], "
		    "--toasts [one|long|stack]\n"
		    "  --stylesheet FILE, --unstyle, --switch N, --probe A B\n" };

		// --record: the time of the frame being made, the UI's clock too.
		double g_record_seconds{ };

		double record_clock( ) noexcept {
			return g_record_seconds;
		}
	}

	options_t parse( int count, char** arguments ) {
		options_t options;

		for( int index = 1; index < count; ++index ) {
			const std::string argument = arguments[ index ];
			if( argument == "--help" || argument == "-h" )
				options.m_help = true;
			else if( argument == "--hidden" )
				options.m_hidden = true;
			else if( argument == "--hud" ) {
				options.m_hud             = true;
				const std::string variant = index + 1 < count ? arguments[ index + 1 ] : "";
				options.m_hud_coop        = variant == "coop";
				options.m_hud_long        = variant == "long";

				hud::layout_id_t layout{ };
				if( hud::layout_named( variant.c_str( ), layout ) || variant == "demo" || variant == "nobar" ||
				    variant == "clean" || variant == "leave" || variant == "leave-clean" || variant == "maps" ||
				    variant == "present" || variant == "coop-splits" || variant == "coop-done" ||
				    variant == "coop-long" || variant == "viewsnap" || variant.rfind( "partner-", 0 ) == 0 )
					options.m_hud_layout = variant;

				if( options.m_hud_coop || options.m_hud_long || !options.m_hud_layout.empty( ) )
					++index;
			}
			else if( argument == "--settings" ) {
				options.m_settings = true;

				if( index + 1 < count && arguments[ index + 1 ][ 0 ] != '-' &&
				    std::string{ arguments[ index + 1 ] }.find( ".rml" ) == std::string::npos )
					options.m_settings_section = arguments[ ++index ];

				if( index + 1 < count && arguments[ index + 1 ][ 0 ] >= '1' && arguments[ index + 1 ][ 0 ] <= '9' )
					options.m_settings_subsection = std::atoi( arguments[ ++index ] );
			}
			else if( argument == "--in-map" )
				options.m_in_map = true;
			else if( argument == "--scaling" && index + 1 < count )
				options.m_scaling = arguments[ ++index ];
			else if( argument == "--menu" )
				options.m_menu = true;
			else if( argument == "--invite" )
				options.m_invite = true;
			else if( argument == "--import-offer" ) {
				options.m_import_offer = 1;

				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "nosar" ) {
					options.m_import_offer = 2;
					++index;
				}
			}
			else if( argument == "--mods" ) {
				options.m_mods = true;

				if( index + 1 < count && arguments[ index + 1 ][ 0 ] != '-' &&
				    std::string{ arguments[ index + 1 ] }.find( ".rml" ) == std::string::npos )
					options.m_mods_view = arguments[ ++index ];
			}
			else if( argument == "--modpacks" )
				options.m_modpacks = true;
			else if( argument == "--sar-import" ) {
				options.m_sar_import       = true;
				options.m_settings         = true;
				options.m_settings_section = "Import";

				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "empty" || state == "expanded" || state == "off" || state == "search" ) {
					options.m_sar_import_state = arguments[ ++index ];

					if( state == "search" && index + 1 < count )
						options.m_sar_import_query = arguments[ ++index ];
				}
			}
			else if( argument == "--custom-actions" ) {
				options.m_custom_actions = true;
				const std::string state  = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "list" || state == "editor" || state == "remap_key" || state == "remap" ||
				    state == "controls" || state == "keys" || state == "keys_end" )
					options.m_custom_actions_state = arguments[ ++index ];
			}
			else if( argument == "--viewsnaps" ) {
				options.m_viewsnaps     = true;
				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "builtin" || state == "edit" || state == "reset" || state == "share" ||
				    state == "record" || state == "run" || state == "menu" || state == "left" || state == "collapsed" ||
				    state == "empty" || state == "page" || state == "page-revert" )
					options.m_viewsnaps_state = arguments[ ++index ];
			}
			else if( argument == "--by-place" ) {
				options.m_settings         = true;
				options.m_settings_section = "Console";
				options.m_by_place         = "tag";

				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "tag" || state == "editor" || state == "maps" || state == "new" || state == "filter" )
					options.m_by_place = arguments[ ++index ];
			}
			else if( argument == "--fullgame" )
				options.m_fullgame = true;
			else if( argument == "--cm" ) {
				options.m_cm = true;

				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "imported" ) {
					options.m_cm_imported = true;
					++index;
				}

				// --cm loading: the times come half a second late (#643).
				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "loading" ) {
					options.m_cm_loading = true;
					++index;
				}

				// --cm long: hour-long times (#652).
				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "long" ) {
					options.m_cm_long = true;
					++index;
				}

				// --cm play: Play pressed with problems: the pre-run check holds the start (#934).
				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "play" ) {
					options.m_cm_play = true;
					++index;
				}

				// --cm stats [map] or board [map]: that tab, on Portal Carousel or the map.
				const std::string tab = index + 1 < count ? arguments[ index + 1 ] : "";
				if( tab == "stats" || tab == "board" ) {
					++index;
					options.m_cm_board = tab == "board";
					options.m_stats    = index + 1 < count && arguments[ index + 1 ][ 0 ] != '-' ? arguments[ ++index ]
					                                                                             : "sp_a1_intro2";
				}
			}
			else if( argument == "--fullgame-menu" ) {
				options.m_fullgame_menu = true;

				// --fullgame-menu stats [many]: the runs page's stats; many has 1000 attempts.
				// --fullgame-menu livesplit | livesplit-one | livesplit-start | imported: the LiveSplit import (#1244,
				// #1255).
				// --fullgame-menu board | board-sp | board-download: the Board tab (#1426);
				// board-long | board-more | board-more-failed: its pages (#1510).
				const std::string stage = index + 1 < count ? arguments[ index + 1 ] : "";
				if( stage == "livesplit" || stage == "livesplit-one" || stage == "livesplit-start" ||
				    stage == "imported" || stage.rfind( "board", 0 ) == 0 )
					options.m_stats = arguments[ ++index ];
				else if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "stats" ) {
					++index;
					options.m_stats = index + 1 < count && std::string{ arguments[ index + 1 ] } == "many"
					                      ? arguments[ ++index ]
					                      : "stats";
				}
			}
			else if( argument == "--practice" ) {
				options.m_practice = true;

				// --practice partner [unknown | downloading | ready | no_demo | failed] [orange]
				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "partner" ) {
					++index;
					options.m_practice_partner = "downloading";

					const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
					if( state == "unknown" || state == "downloading" || state == "ready" || state == "no_demo" ||
					    state == "failed" )
						options.m_practice_partner = arguments[ ++index ];

					if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "orange" ) {
						options.m_practice_partner += " orange";
						++index;
					}
				}
			}
			else if( argument == "--demos" )
				options.m_demos = true;

			// --loading [fullgame]: fullgame shows a run's time on it (#1226).
			else if( argument == "--loading" ) {
				options.m_loading = true;

				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "fullgame" ) {
					options.m_loading_fullgame = true;
					++index;
				}
			}

			// --boot [stage]: the boot screen (#1226) with its bar at an engine
			// start-up stage (boot_screen.cpp); "none" leaves it empty.
			else if( argument == "--boot" ) {
				options.m_loading = true;
				options.m_boot    = "g_ClientDLL->Init";

				if( index + 1 < count && arguments[ index + 1 ][ 0 ] != '-' )
					options.m_boot = arguments[ ++index ];
			}

			// --switching [instant]: a restart's switching screen (#1226).
			else if( argument == "--switching" ) {
				options.m_loading   = true;
				options.m_switching = "runs";

				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "instant" )
					options.m_switching = arguments[ ++index ];
			}
			else if( argument == "--options" ) {
				options.m_game_options = true;
				const std::string page = index + 1 < count ? arguments[ index + 1 ] : "";
				if( page == "video" || page == "audio" || page == "controls" )
					options.m_options_page = arguments[ ++index ];
			}
			else if( argument == "--gpu" && index + 1 < count ) {
				options.m_gpu           = arguments[ ++index ];
				const std::string value = index + 1 < count ? arguments[ index + 1 ] : "";
				if( value == "off" || value == "on" || value == "boost" )
					options.m_gpu_value = arguments[ ++index ];
			}
			else if( argument == "--available" )
				options.m_all_available = true;
			else if( argument == "--triggers" ) {
				options.m_triggers       = true;
				const std::string screen = index + 1 < count ? arguments[ index + 1 ] : "";
				if( screen == "page" || screen == "editor" || screen == "share" || screen == "import" ||
				    screen == "revert" || screen == "make" || screen == "removed" || screen == "stop" ||
				    screen == "left" || screen == "collapsed" || screen == "inputs" || screen == "ghosts" )
					options.m_triggers_screen = arguments[ ++index ];
			}
			else if( argument == "--console" ) {
				options.m_console       = true;
				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "output" || state == "complete" || state == "search" || state == "select" ||
				    state == "drag" || state == "tall" || state == "short" || state == "hover" )
					options.m_console_state = arguments[ ++index ];
			}
			else if( argument == "--chat" ) {
				options.m_chat          = true;
				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "feed" || state == "box" || state == "select" || state == "fade" || state == "partner" )
					options.m_chat_state = arguments[ ++index ];
			}
			else if( argument == "--session" ) {
				options.m_session = true;
				options.m_pause   = true;  // the menu shows beside the panel

				if( index + 1 < count && std::string{ arguments[ index + 1 ] } == "practice" ) {
					options.m_session_practice = true;
					++index;
				}

				const std::string place = index + 1 < count ? arguments[ index + 1 ] : "";
				if( place == "cm" || place == "partner" || place == "story" || place == "host" || place == "fullgame" ||
				    place == "viewsnaps" )
					options.m_session_place = arguments[ ++index ];
			}
			else if( argument == "--pause" ) {
				options.m_pause         = true;
				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "chambers" ) {
					options.m_pause_chambers = true;
					++index;
				}
				else if( state == "swap" || state == "swap-off" )
					options.m_pause_swap = arguments[ ++index ];
			}
			else if( argument == "--chapter" && index + 1 < count )
				options.m_chapter = std::atoi( arguments[ ++index ] );
			else if( argument == "--preflight" ) {
				options.m_pause     = true;
				options.m_preflight = true;
			}
			else if( argument == "--hud-editor" ) {
				options.m_hud        = true;
				options.m_hud_editor = true;

				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "drag" || state == "top" || state == "hidden" || state == "nobar" || state == "options" ||
				    state == "options-end" || state == "picker" || state == "search" || state == "picker-edit" ||
				    state == "picker-edit-right" || state == "share" || state == "import" || state == "resize" )
					options.m_hud_editor_state = arguments[ ++index ];
			}
			else if( argument == "--dropdown" )
				options.m_dropdown = true;
			else if( argument == "--colour" && index + 1 < count )
				options.m_colour = arguments[ ++index ];
			else if( argument == "--cm-finish" ) {
				options.m_cm_finish     = true;
				const std::string state = index + 1 < count ? arguments[ index + 1 ] : "";
				if( state == "pb" || state == "wr" || state == "friends" || state == "slower" || state == "noboard" ||
				    state == "cheated" || state == "unguarded" || state == "guest" || state == "partner" ||
				    state == "partner-splits" || state == "splits" || state == "practice" || state == "browse" ||
				    state == "coop" || state == "splits-best" || state == "splits-wr" || state == "splits-run" ||
				    state == "splits-pick" )
					options.m_cm_finish_state = arguments[ ++index ];
			}
			else if( argument == "--coop-lobby" ) {
				options.m_coop_lobby     = true;
				const std::string screen = index + 1 < count ? arguments[ index + 1 ] : "";
				if( screen == "host" || screen == "guest" || screen == "stars" )
					options.m_coop_lobby_screen = arguments[ ++index ];
			}
			else if( argument == "--mid" && index + 1 < count ) {
				options.m_mid = arguments[ ++index ];
				if( options.m_mid == "section" && index + 1 < count )
					options.m_mid_section = arguments[ ++index ];

				if( options.m_mid == "keys" && index + 1 < count )
					options.m_mid_keys = arguments[ ++index ];

				if( options.m_mid == "menu" && index + 1 < count )
					options.m_mid_menu = arguments[ ++index ];

				if( options.m_mid == "row" && index + 1 < count )
					options.m_mid_row = arguments[ ++index ];

				if( options.m_mid == "hover" && index + 2 < count ) {
					options.m_mid_x = std::atoi( arguments[ ++index ] );
					options.m_mid_y = std::atoi( arguments[ ++index ] );
				}
			}
			else if( argument == "--record" && index + 1 < count )
				options.m_record = arguments[ ++index ];
			else if( argument == "--timeline" && index + 1 < count )
				options.m_timeline = arguments[ ++index ];
			else if( argument == "--frames" && index + 1 < count )
				options.m_record_frames = std::atoi( arguments[ ++index ] );
			else if( argument == "--fps" && index + 1 < count )
				options.m_record_fps = std::max( 1, std::atoi( arguments[ ++index ] ) );
			else if( argument == "--frame-times" )
				options.m_frame_times = true;
			else if( argument == "--warmup" && index + 1 < count )
				options.m_warmup = std::max( 0, std::atoi( arguments[ ++index ] ) );
			else if( argument == "--screenshot" && index + 1 < count )
				options.m_screenshot = arguments[ ++index ];
			else if( argument == "--game" && index + 1 < count )
				options.m_game = arguments[ ++index ];
			else if( argument == "--toasts" ) {
				options.m_toasts        = "stack";
				const std::string which = index + 1 < count ? arguments[ index + 1 ] : "";
				if( which == "one" || which == "long" || which == "stack" )
					options.m_toasts = arguments[ ++index ];
			}
			else if( argument == "--badge" && index + 1 < count )
				options.m_badge = arguments[ ++index ];
			else if( argument == "--compare" && index + 1 < count )
				options.m_compare = arguments[ ++index ];
			else if( argument == "--hud-option" && index + 3 < count ) {
				for( int word = 1; word <= 3; ++word )
					options.m_hud_options.push_back( arguments[ index + word ] );

				index += 3;
			}
			else if( argument == "--hud-element" && index + 1 < count )
				options.m_hud_elements.push_back( arguments[ ++index ] );
			else if( argument == "--stylesheet" && index + 1 < count )
				options.m_stylesheet = arguments[ ++index ];
			else if( argument == "--unstyle" )
				options.m_unstyle = true;
			else if( argument == "--switch" && index + 1 < count )
				options.m_switch_page = std::atoi( arguments[ ++index ] );
			else if( argument == "--probe" && index + 2 < count ) {
				options.m_probes.emplace_back( arguments[ index + 1 ], arguments[ index + 2 ] );
				index += 2;
			}
			else if( argument == "--wait" && index + 1 < count )
				options.m_wait = static_cast< float >( std::atof( arguments[ ++index ] ) );
			else if( argument == "--width" && index + 1 < count )
				options.m_width = std::atoi( arguments[ ++index ] );
			else if( argument == "--height" && index + 1 < count )
				options.m_height = std::atoi( arguments[ ++index ] );
			else if( argument[ 0 ] == '-' ) {
				if( options.m_unknown.empty( ) )
					options.m_unknown = argument;
			}
			else
				options.m_document = argument;
		}

		// without a document, the UI test document (ui/test/test.rml).
		if( options.m_document.empty( ) )
			options.m_document = "test/test.rml";

		// a capture (a screenshot or a recording) never shows a window: it
		// runs while someone uses this computer (#1387).
		if( !options.m_screenshot.empty( ) || !options.m_record.empty( ) )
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

	run_mode::badge_t sample_badge( const std::string& state, run_mode_t mode ) {
		feature_values_t values{ };
		feature_flags_t  available{ };
		available.fill( true );

		if( state == "fixes" || state == "both" )
			values[ static_cast< std::size_t >( feature_t::newer_dxvk ) ] = 1;

		run_mode::game_setup_t game{ };
		game.m_plugins           = state == "plugins";
		game.m_cheats            = state == "cheats";
		game.m_development_build = state == "devbuild";

		// a start with instant savestates, and one without them that
		// Practice mode offers them to (#1019, #1218).
		game.m_instant_savestates = state == "instant";
		game.m_restart_possible   = game.m_instant_savestates || state == "instant-practice";

		return run_mode::make_badge( mode, values, available, state == "mods" || state == "both", state == "modpacks",
		                             game );
	}

	Sandbox::Sandbox( const options_t& options )
	    : m_options( options ), m_hud( m_ui, m_hud_config ), m_settings( m_config, m_ui ),
	      m_menu( m_ui, m_config, m_settings ), m_mods( m_ui, m_config, m_settings ),
	      m_modpacks( m_ui, m_config, m_settings ), m_fullgame( m_ui, m_fullgame_config ), m_cm( m_ui ),
	      m_fullgame_menu( m_ui ), m_practice( m_ui ), m_demos( m_ui ),
	      m_game_options( m_ui, m_config, m_settings, m_menu_sounds ),
	      m_custom_actions( m_ui, m_config, m_settings, m_game_options ), m_viewsnaps( m_ui, m_config, m_settings ),
	      m_sar_import( m_ui, m_config, m_game_options ), m_triggers( m_ui, m_settings ), m_pause( m_ui ),
	      m_loading( m_ui ), m_coop_lobby( m_ui ), m_console( m_ui ), m_chat( m_ui ), m_cm_finish( m_ui ) {
		std::printf( "ui_sandbox %s: %s\n", version( ), options.m_document.c_str( ) );
	}

	bool Sandbox::start( IDirect3DDevice9* device, void* window ) {
		// the documents and the theme are copied next to the executable.
		const std::string executable = os::executable_path( );
		const std::string folder     = folder_of( executable );
		const std::string ui         = ( folder.empty( ) ? std::string{ "." } : folder ) + "/ui";

		// --record: the UI's clock moves with the frames from the start.
		if( !m_options.m_record.empty( ) ) {
			std::error_code error;
			std::filesystem::create_directories( std::filesystem::u8path( m_options.m_record ), error );
			set_ui_clock( &record_clock );
		}

		std::string wrong;

		if( !m_options.m_timeline.empty( ) && !m_timeline.load( m_options.m_timeline, wrong ) ) {
			std::printf( "--timeline: %s\n", wrong.c_str( ) );
			return false;
		}

		m_cursor_shown = m_timeline.moves_pointer( );

		UiBackend& backend = UiBackend::instance( );
		UiBackend::set_log_sink( []( const char* line ) { std::fputs( line, stdout ); } );

		if( !backend.attach( device, m_options.m_hidden ? nullptr : window, ui.c_str( ) ) ) {
			std::printf( "RmlUi couldn't start\n" );
			return false;
		}

		// the menus' sounds go to the log: what plays, from which file, how loud.
		if( !m_menu_sounds.install( m_config, backend.sounds( ) ) ) {
			std::printf( "the menu sounds' settings couldn't be added\n" );
			return false;
		}

		backend.sounds( ).set_player(
		    []( void*, ui_sound_t sound, const char* file, float volume ) {
			    std::printf( "[p2sr] ui sound %s: %s at %.2f\n", ui_sound_name( sound ), file, volume );
		    },
		    nullptr );

		m_device = device;
		m_model  = m_ui.create_model( "sandbox" );
		m_ui.bind_text( m_model, "time", m_time, sizeof( m_time ) );
		m_ui.bind_integer( m_model, "frames", &m_frames );
		const ui_field_t row_fields[]{
		    { "name", ui_value_t::text, offsetof( row_t, m_name ), sizeof( row_t::m_name ) },
		    { "value", ui_value_t::integer, offsetof( row_t, m_value ), 0 },
		    { "on", ui_value_t::toggle, offsetof( row_t, m_on ), 0 },
		};

		m_ui.bind_list( m_model, "rows", row_fields, 3, m_rows, sizeof( row_t ), &m_row_count );

		if( m_options.m_hud ) {
			if( !m_hud.start( m_options.m_badge, m_options.m_hud_coop, m_options.m_hud_long, m_options.m_compare,
			                  m_options.m_hud_layout ) )
				std::printf( "the HUD couldn't start\n" );
			else if( !m_hud.add_elements( m_options.m_hud_elements ) )
				std::printf( "a --hud-element couldn't join the HUD\n" );
			else if( !m_hud.set_options( m_options.m_hud_options ) )
				std::printf( "a --hud-option names no element, option or value\n" );
			else if( m_options.m_hud_editor && !m_hud.edit( m_options.m_hud_editor_state ) )
				std::printf( "the HUD layout editor couldn't start\n" );
		}
		else if( m_options.m_fullgame ) {
			if( !m_fullgame.start( ) )
				std::printf( "the fullgame HUD element couldn't start\n" );
		}
		else if( m_options.m_menu ) {
			add_sample_settings( m_config );

			if( !m_settings.install( ) ||
			    !m_menu.start( m_options.m_badge, m_options.m_invite, m_options.m_import_offer ) )
				std::printf( "the main menu couldn't start\n" );
		}
		else if( m_options.m_mods ) {
			add_sample_settings( m_config );

			if( !m_settings.install( ) || !m_mods.start( m_options.m_mods_view ) )
				std::printf( "the Mods page couldn't start\n" );
		}
		else if( m_options.m_modpacks ) {
			add_sample_settings( m_config );

			if( !m_settings.install( ) || !m_mods.start( ) || !m_modpacks.start( ) )
				std::printf( "the Modpacks page couldn't start\n" );
		}
		else if( m_options.m_cm ) {
			if( !m_cm.start( m_options.m_badge, m_options.m_cm_imported, m_options.m_stats, m_options.m_cm_long,
			                 m_options.m_cm_loading, m_options.m_cm_board, m_options.m_cm_play ) )
				std::printf( "the challenge mode browser couldn't start\n" );
			else if( m_options.m_chapter > 0 )
				m_cm.show_chapter( static_cast< std::size_t >( m_options.m_chapter - 1 ) );
		}
		else if( m_options.m_fullgame_menu ) {
			if( !m_fullgame_menu.start( m_options.m_badge, m_options.m_stats ) )
				std::printf( "the Fullgame screen couldn't start\n" );
		}
		else if( m_options.m_practice ) {
			if( !m_practice.start( m_options.m_badge, m_options.m_practice_partner ) )
				std::printf( "the Practice screen couldn't start\n" );
		}
		else if( m_options.m_demos ) {
			if( !m_demos.start( m_options.m_badge ) )
				std::printf( "the Demos screen couldn't start\n" );
		}
		else if( m_options.m_game_options ) {
			add_sample_settings( m_config );
			add_sample_latency_rows( m_config, m_options.m_gpu, m_options.m_gpu_value );

			if( !m_settings.install( ) || !m_game_options.start( m_options.m_options_page ) )
				std::printf( "the game options pages couldn't start\n" );
		}
		else if( m_options.m_custom_actions ) {
			add_sample_settings( m_config );

			if( !m_settings.install( ) || !m_custom_actions.prepare( ) || !m_game_options.start( "video" ) ||
			    !m_custom_actions.start( m_options.m_custom_actions_state ) )
				std::printf( "the Custom actions page couldn't start\n" );
		}
		else if( m_options.m_viewsnaps ) {
			add_sample_settings( m_config );

			if( m_options.m_viewsnaps_state.rfind( "page", 0 ) == 0 && !m_settings.install( ) )
				std::printf( "the settings screen couldn't start\n" );

			if( !m_viewsnaps.start( m_options.m_viewsnaps_state ) )
				std::printf( "the viewsnap route editor couldn't start\n" );
		}
		else if( m_options.m_triggers ) {
			add_sample_settings( m_config );

			if( !m_settings.install( ) || !m_triggers.start( m_options.m_triggers_screen ) )
				std::printf( "the Triggers page or the trigger editor couldn't start\n" );
		}
		else if( m_options.m_session ) {
			// the Session settings panel (#1079) over the feature rows and the
			// sample settings, with the row menus the client gives them.
			m_feature_settings.use_session( &m_session_rows );
			m_settings.set_session( &m_session_rows );

			// --badge no-instant or instant-practice: a game started without instant savestates.
			const bool no_savestates = m_options.m_badge == "no-instant" || m_options.m_badge == "instant-practice";
			add_sample_feature_settings(
			    m_config, m_feature_settings, m_options.m_session_practice, m_options.m_all_available, no_savestates,
			    m_options.m_session_place != "fullgame" && m_options.m_session_place != "story" );
			add_sample_settings( m_config );

			// --session viewsnaps: Viewsnaps on, its rows under it.
			if( m_options.m_session_place == "viewsnaps" )
				m_config.set_toggle( m_config.find( "feature_viewsnaps" ), true );

			m_feature_settings.rows_added( );
			m_settings.set_row_state( &settings::FeatureSettings::row_state, &m_feature_settings );
			m_settings.set_heading_state( &settings::FeatureSettings::heading_state, &m_feature_settings );
			use_row_menu( );
			settings::SessionPanel::sources_t panel{ &m_ui, nullptr, &m_settings, this };
			panel.m_edit_triggers = []( void* context ) {
				static_cast< Sandbox* >( context )->m_ui.toast( "The trigger editor would open for this map",
				                                                toast_t::success );

				return true;
			};

			panel.m_run_mode = []( void* context ) {
				const auto& sandbox = *static_cast< Sandbox* >( context );
				return !sandbox.m_options.m_session_practice && !sandbox.m_session_switched;
			};

			// Switch to Practice: the mode changes at once, the panel stays (#1219).
			panel.m_practice = []( void* context ) {
				static_cast< Sandbox* >( context )->m_session_switched = true;
				set_sample_practice( true );
			};

			// --session ... partner: a coop chamber; story: one out of challenge mode; host: one hosted online (#1212).
			panel.m_where = []( void* context, settings::session_where_t& where ) {
				const std::string& place = static_cast< Sandbox* >( context )->m_options.m_session_place;
				where.m_coop             = place == "partner" || place == "story" || place == "host";
				where.m_coop_chamber     = where.m_coop;
				where.m_hosting          = place == "host";

				if( place == "viewsnaps" )
					copy_text( where.m_map, "sp_a3_crazy_box" );
			};

			if( !m_pause.start( m_options.m_badge, false, false ) )
				std::printf( "the pause menu couldn't start\n" );

			add_sample_tool_rows( m_settings, no_savestates );

			if( !m_settings.install( ) || !m_session.install( panel ) || !m_session.open( ) )
				std::printf( "the Session settings panel couldn't start\n" );
		}
		else if( m_options.m_pause ) {
			if( !m_pause.start( m_options.m_badge, m_options.m_preflight, m_options.m_invite, m_options.m_pause_swap ) )
				std::printf( "the pause menu couldn't start\n" );
			else if( m_options.m_pause_chambers )
				m_pause.show_chambers( m_options.m_chapter > 0 ? m_options.m_chapter - 1 : 0 );
		}
		else if( m_options.m_loading ) {
			const bool started = !m_options.m_switching.empty( )
			                         ? m_loading.start_switching( m_options.m_switching == "instant" )
			                     : !m_options.m_boot.empty( )
			                         ? m_loading.start_boot( m_options.m_boot )
			                         : m_loading.start( m_options.m_badge, m_options.m_loading_fullgame );
			if( !started )
				std::printf( "the loading screen couldn't start\n" );
		}
		else if( m_options.m_cm_finish ) {
			if( !m_cm_finish.start( m_options.m_cm_finish_state ) )
				std::printf( "the run-finished panel couldn't start\n" );
		}
		else if( m_options.m_coop_lobby ) {
			if( !m_coop_lobby.start( m_options.m_coop_lobby_screen ) )
				std::printf( "the coop lobby couldn't start\n" );
		}
		else if( m_options.m_console ) {
			if( !m_console.start( m_options.m_console_state ) )
				std::printf( "the console couldn't start\n" );
		}
		else if( m_options.m_chat ) {
			if( !m_chat.start( m_options.m_chat_state.empty( ) ? "feed" : m_options.m_chat_state ) )
				std::printf( "the chat couldn't start\n" );
		}
		else if( m_options.m_settings ) {
			// every page the game adds to the navigation; the list shows.
			// the feature rows first, as the client adds them, so each
			// switch leads its section.
			add_sample_feature_settings( m_config, m_feature_settings, false, m_options.m_all_available );
			add_sample_settings( m_config );
			add_sample_latency_rows( m_config, m_options.m_gpu, m_options.m_gpu_value );
			m_settings.set_row_state( &settings::FeatureSettings::row_state, &m_feature_settings );
			m_settings.set_heading_state( &settings::FeatureSettings::heading_state, &m_feature_settings );

			// the rows' menus, with a few values by place; a bind opens the
			// sample Controls page at its row, waiting for a key.
			m_feature_settings.rows_added( );
			use_row_menu( );

			// Run mode: each section of practice-only rows offers Practice (#1102).
			const char* practice_sections[ settings::FeatureSettings::max_practice_sections ]{ };

			const std::size_t practice_count = m_feature_settings.practice_sections( practice_sections,
			                                                                         std::size( practice_sections ) );
			for( std::size_t index = 0; index < practice_count; ++index ) {
				m_settings.set_heading_button(
				    practice_sections[ index ], "Switch to Practice",
				    []( void* context ) {
					    static_cast< Sandbox* >( context )->m_ui.toast( "Practice mode would start now",
					                                                    toast_t::info );

					    return true;
				    },
				    this );
			}

			// --in-map: a map is loaded, so the Crosshair section is locked (#1012).
			if( m_options.m_in_map )
				m_feature_settings.lock_section( crosshair::section, crosshair::map_lock_note );

			// the headings' buttons the client adds (#189, #523); here they only say what they'd do.
			m_settings.set_heading_button(
			    "HUD", "Edit layout",
			    []( void* context ) {
				    static_cast< Sandbox* >( context )->m_ui.toast( "The game would open the HUD layout editor now",
				                                                    toast_t::success );

				    return true;
			    },
			    this );
			m_settings.set_heading_button(
			    "Leaderboards", "Import my times",
			    []( void* context ) {
				    static_cast< Sandbox* >( context )->m_ui.toast( "Importing your times from the boards",
				                                                    toast_t::info );

				    return true;
			    },
			    this );

			// the imports' rows as the client adds them (#1246): Import… and,
			// as after an import, Undo with the import's date.
			settings::row_tool_t import{ "tool_sar_import" };
			import.m_context     = this;
			import.m_labels[ 0 ] = "Import…";
			import.m_labels[ 1 ] = "Undo";
			import.m_act         = []( void* context, std::int32_t action ) {
                auto& sandbox = *static_cast< Sandbox* >( context );

                if( action == 0 )
                    sandbox.m_sar_import.start( sandbox.m_options.m_sar_import_state,
					                                    sandbox.m_options.m_sar_import_query );
                else
                    sandbox.m_ui.toast( "The game would undo the SAR setup import now", toast_t::info );
			};

			import.m_note = []( void* ) { return "Imported 2026-12-16 15:05"; };
			m_settings.set_row_tool( import );
			settings::row_tool_t livesplit{ "livesplit_import" };
			livesplit.m_context     = this;
			livesplit.m_labels[ 0 ] = "Import…";
			livesplit.m_labels[ 1 ] = "Undo";
			livesplit.m_act         = []( void* context, std::int32_t action ) {
                const char* said = action == 0 ? "The system's file picker would open now"
				                                       : "The game would undo the LiveSplit import now";

                static_cast< Sandbox* >( context )->m_ui.toast( said, toast_t::info );
			};

			livesplit.m_note = []( void* ) { return "Imported 2026-12-16 15:12"; };
			m_settings.set_row_tool( livesplit );

			// the crosshair's colours take their opacity digits, as in the game.
			for( const char* colour : { "crosshair_colour", "quickhud_blue", "quickhud_orange" } )
				m_settings.set_colour_alpha( colour, nullptr );

			m_settings.set_heading_button(
			    "Crosshair", "Open folder",
			    []( void* context ) {
				    static_cast< Sandbox* >( context )->m_ui.toast( "The crosshairs folder would open now",
				                                                    toast_t::info );

				    return true;
			    },
			    this );

			// a development build's way back (#1054), with the client's labels.
			m_settings.set_heading_button(
			    update_check::UpdateCheck::section,
			    update_check::UpdateCheck::install_label( update_check::dev_install_t::idle, sample_offer ).c_str( ),
			    &press_offer, this );

			// every page the client adds, in its order (core/client/client_screens.cpp).
			if( !m_settings.install( ) || !m_custom_actions.prepare( ) || !m_game_options.start( "video" ) ||
			    !m_custom_actions.start( "list" ) || !m_mods.start( ) || !m_modpacks.start( ) ||
			    !m_triggers.start( "page" ) ||
			    !m_about.install( m_ui, m_settings, version( ), folder_of( os::executable_path( ) ).c_str( ) ) ||
			    !m_settings.show( -1 ) )
				std::printf( "the settings screen couldn't start\n" );
			else if( !m_options.m_settings_section.empty( ) &&
			         !show_settings( m_options.m_settings_section, m_options.m_settings_subsection ) )
				std::printf( "no settings page or section %s\n", m_options.m_settings_section.c_str( ) );

			if( m_options.m_sar_import &&
			    !m_sar_import.start( m_options.m_sar_import_state, m_options.m_sar_import_query ) )
				std::printf( "the SAR setup import's review couldn't start\n" );

			show_by_place( );

			// --scaling: the real Crosshair feature over the sample rows, so the preview under the heading is built by
			// it.
			if( !m_options.m_scaling.empty( ) ) {
				crosshair::crosshair_sources_t sources{ };
				sources.m_events        = &m_crosshair_events;
				sources.m_config        = &m_config;
				sources.m_draw          = &m_crosshair_draw;
				sources.m_portal_gun    = []( void*, std::int32_t, crosshair::quickhud_state_t& ) { return false; };
				sources.m_window_height = []( void* ) { return 0.0f; };
				sources.m_set_preview   = []( void* context, const char* source ) {
                    static_cast< Sandbox* >( context )->m_settings.set_heading_image( crosshair::section, source );
				};

				sources.m_context = this;
				sources.m_ui      = &m_ui;

				if( !m_config.set_text( m_config.find( crosshair::scaling_setting ), m_options.m_scaling.c_str( ) ) ||
				    !m_crosshair.install( sources ) )
					std::printf( "the Crosshair feature couldn't start with --scaling %s\n",
					             m_options.m_scaling.c_str( ) );
			}

			// the pages load ahead as in the client (Client::preload_frame, #946).
			m_game_options.fill( );

			for( std::size_t index = 0; index < m_settings.page_count( ); ++index )
				UiBackend::instance( ).preload( m_settings.pages( )[ index ].m_screen );
		}
		else {
			m_ui.add_screen( "document", m_options.m_document.c_str( ) );
			m_ui.open( "document" );
			m_ui.toast( "ui_sandbox: fake data model 'sandbox' (time, frames, rows)", toast_t::info );
		}

		for( std::size_t index = 0; !m_options.m_hud && index < m_options.m_hud_elements.size( ); ++index ) {
			const std::string id = "sandbox_element_" + std::to_string( index );
			m_ui.add_hud_element( id.c_str( ), m_options.m_hud_elements[ index ].c_str( ) );
			m_ui.set_hud_element_position( id.c_str( ), 0.4f, 0.25f + 0.25f * static_cast< float >( index ) );
		}

		if( !m_options.m_stylesheet.empty( ) )
			m_ui.add_stylesheet( "sandbox", m_options.m_stylesheet.c_str( ) );

		// --toasts: a full stack, one of each kind but success, its middle one
		// two lines long; one: a single line; long: the two-line one alone,
		// the plugin block's (#945).
		constexpr const char* long_toast = "Blocked the server plugin sar: P2SR Client doesn't load other plugins";

		if( m_options.m_toasts == "one" )
			m_ui.toast( "Demo saved as portal_carousel_212.dem", toast_t::info );
		else if( m_options.m_toasts == "long" )
			m_ui.toast( long_toast, toast_t::warning );
		else if( m_options.m_toasts == "stack" ) {
			m_ui.toast( "Demo saved as portal_carousel_212.dem", toast_t::info );
			m_ui.toast( long_toast, toast_t::warning );
			m_ui.toast( "Couldn't load the mod \"fancy_hud\"", toast_t::error );
		}

		m_start = std::chrono::steady_clock::now( );
		return true;
	}

	// the first press asks, the second says what the client would do.
	bool Sandbox::press_offer( void* context ) {
		auto&      sandbox   = *static_cast< Sandbox* >( context );
		const bool asked     = sandbox.m_offer_step == update_check::dev_install_t::confirming;
		sandbox.m_offer_step = asked ? update_check::dev_install_t::installing
		                             : update_check::dev_install_t::confirming;
		const std::string toast =
		    asked ? std::string{ "The client would download and check the package now." }
		          : "Version " + std::string{ sample_offer } +
		                " replaces this development build the next time you start. Press Confirm to download it.";
		sandbox.m_ui.toast( toast.c_str( ), toast_t::info );

		return sandbox.m_settings.set_heading_button(
		    update_check::UpdateCheck::section,
		    update_check::UpdateCheck::install_label( sandbox.m_offer_step, sample_offer ).c_str( ), &press_offer,
		    context );
	}

	void Sandbox::use_row_menu( ) {
		settings::RowMenu::source_t row_menu{ };
		row_menu.m_context = this;
		row_menu.m_offers  = []( void* context, setting_id_t setting ) {
            return static_cast< Sandbox* >( context )->m_feature_settings.offers( setting );
		};

		row_menu.m_place = []( void* context, setting_id_t setting, std::size_t index, char* label, std::size_t size ) {
			const auto& sandbox = *static_cast< const Sandbox* >( context );
			return settings::place_item( sandbox.m_feature_settings.places( setting ),
			                             *sandbox.m_config.info( setting ), index, label, size );
		};

		row_menu.m_edit_place = []( void* context, setting_id_t setting, std::int32_t index ) {
			static_cast< Sandbox* >( context )->m_settings.places( ).open( setting, index );
		};

		row_menu.m_bind = []( void* context, setting_id_t setting, settings::bind_kind_t kind ) {
			auto&                 sandbox = *static_cast< Sandbox* >( context );
			const setting_info_t* info    = sandbox.m_config.info( setting );

			if( settings::number_bind( kind ) )
				sandbox.m_settings.edit_values( setting, kind );
			else if( sandbox.m_options.m_session )
				sandbox.m_ui.toast( "The Controls page would wait for a key now", toast_t::info );
			else if( info )
				sandbox.m_game_options.capture_setting_bind( settings::setting_bind( kind, info->m_name ).c_str( ) );
		};

		m_settings.set_row_menu( &settings::FeatureSettings::row_menu, &m_feature_settings, row_menu );
		settings::PlaceEditor::source_t places{ };
		places.m_context = this;
		places.m_places  = []( void* context, setting_id_t setting ) {
            return static_cast< Sandbox* >( context )->m_feature_settings.places( setting );
		};

		places.m_set_places = []( void* context, setting_id_t setting,
		                          const std::vector< settings::exception_t >& exceptions ) {
			return static_cast< Sandbox* >( context )->m_feature_settings.set_places( setting, exceptions );
		};

		m_settings.places( ).set_source( places );
	}

	void Sandbox::show_by_place( ) {
		// the rows' values by place: Console's two numbers, and the PB
		// ghost on only as the orange player in coop.
		namespace only_in                      = settings::only_in;
		const setting_id_t               lines = m_config.find( "console_notify_lines" );
		const std::vector< std::string > maps{ "sp_a1_intro3", "sp_a1_intro4", "sp_a2_laser_intro" };
		m_feature_settings.set_places( lines, { settings::exception_t{ { only_in::challenge_mode, {} }, 4.0 },
		                                        settings::exception_t{ { only_in::anywhere, maps }, 8.0 } } );
		m_feature_settings.set_places( m_config.find( "console_height" ),
		                               { settings::exception_t{ { only_in::practice, { "sp_a2_bts6" } }, 60.0 } } );
		m_feature_settings.set_places( m_config.find( "feature_pb_ghost" ),
		                               { settings::exception_t{ { only_in::coop | only_in::orange, {} }, 1.0 } } );

		if( m_options.m_by_place == "editor" )
			m_settings.places( ).open( lines, 0 );
		else if( m_options.m_by_place == "maps" )
			m_settings.places( ).open( lines, 1 );
		else if( m_options.m_by_place == "new" )
			m_settings.places( ).open( lines, -1 );
		else if( m_options.m_by_place == "filter" )
			m_settings.set_by_place( true );

		if( m_options.m_by_place == "maps" )
			m_settings.places( ).open_maps( );
	}

	bool Sandbox::show_settings( const std::string& name, std::int32_t subsection ) {
		// a page by its id or label, at its sub-section (counted from 1), as
		// clicking them in the navigation shows them: the list's pages first.
		const settings::SettingsModel& model = m_settings.model( );
		for( std::size_t page = 0; page < model.page_count( ); ++page ) {
			if( !equal_without_case( name, model.pages( )[ page ].m_id ) &&
			    !equal_without_case( name, model.pages( )[ page ].m_label ) )
				continue;

			if( !m_settings.show_list_page( page ) || subsection <= 1 || *model.section_count( ) == 0 )
				return model.page( ) == static_cast< std::int32_t >( page );

			const std::string section =
			    model
			        .sections( )[ std::min< std::size_t >( static_cast< std::size_t >( subsection - 1 ),
			                                               *model.section_count( ) - 1 ) ]
			        .m_label;

			return m_settings.select_section( section.c_str( ) );
		}

		for( std::size_t page = 0; page < m_settings.page_count( ); ++page ) {
			if( equal_without_case( name, m_settings.pages( )[ page ].m_id ) ||
			    equal_without_case( name, m_settings.pages( )[ page ].m_label ) )
				return m_settings.show( static_cast< std::int32_t >( page ), subsection - 1 );
		}

		// otherwise one of the list's sections.
		return m_settings.select_section( name.c_str( ) );
	}

	void Sandbox::resize( D3DPRESENT_PARAMETERS& parameters, std::int32_t width, std::int32_t height ) {
		if( width <= 0 || height <= 0 )
			return;

		UiBackend::instance( ).device_lost( );
		parameters.BackBufferWidth  = static_cast< UINT >( width );
		parameters.BackBufferHeight = static_cast< UINT >( height );
		m_device->Reset( &parameters );
	}

	void Sandbox::open_dropdown( ) {
		if( m_options.m_game_options ) {
			m_game_options.open_dropdown( );
			return;
		}

		const settings::SettingsModel& model = m_settings.model( );
		for( std::size_t index = 0; index < *model.row_count( ); ++index ) {
			const settings::row_t& row = model.rows( )[ index ];
			if( row.m_kind == static_cast< std::int32_t >( settings::row_kind_t::setting ) &&
			    row.m_type == static_cast< std::int32_t >( setting_type_t::choice ) ) {
				m_settings.dropdown( ).open( row.m_id );
				return;
			}
		}
	}

	void Sandbox::start_mid( ) {
		if( m_options.m_mid == "dropdown" )
			open_dropdown( );
		else if( m_options.m_mid == "toast" )
			m_ui.toast( "Saved: Portal Carousel 25.45, a new personal best", toast_t::success );
		else if( m_options.m_mid == "close" )
			m_settings.close( );
		else if( m_options.m_mid == "section" )
			m_settings.select_section( m_options.m_mid_section.c_str( ) );
		else if( m_options.m_mid == "menu" )
			m_settings.press_row( m_config.find( m_options.m_mid_menu.c_str( ) ), 1 );
		else if( m_options.m_mid == "row" )
			m_settings.focus_page_row( m_config.find( m_options.m_mid_row.c_str( ) ), true );
		else if( m_options.m_mid == "practice" )
			m_session.switch_to_practice( );
		else if( m_options.m_mid == "keys" ) {
			// each key pressed and let go, through the window's input as a player's.
			const std::pair< const char*, os::key_t > names[]{
			    { "up", os::key_t::up },
			    { "down", os::key_t::down },
			    { "left", os::key_t::left },
			    { "right", os::key_t::right },
			    { "home", os::key_t::home },
			    { "end", os::key_t::end },
			    { "pageup", os::key_t::page_up },
			    { "pagedown", os::key_t::page_down },
			    { "delete", os::key_t::delete_key },
			    { "enter", os::key_t::enter },
			    { "escape", os::key_t::escape },
			    { "space", os::key_t::space },
			    { "f2", os::key_t::f2 },
			    { "s", os::key_t::s },
			    { "m", os::key_t::m },
			};

			std::size_t start = 0;
			while( start <= m_options.m_mid_keys.size( ) ) {
				std::size_t end        = m_options.m_mid_keys.find( ',', start );
				end                    = end == std::string::npos ? m_options.m_mid_keys.size( ) : end;
				const std::string name = m_options.m_mid_keys.substr( start, end - start );

				for( const auto& [ known, key ] : names ) {
					if( name != known )
						continue;

					os::input_event_t press{ };
					press.m_kind = os::input_kind_t::key_down;
					press.m_key  = key;
					UiBackend::instance( ).push_input( press );
					press.m_kind = os::input_kind_t::key_up;
					UiBackend::instance( ).push_input( press );
				}

				start = end + 1;
			}
		}
		else if( m_options.m_mid == "hover" ) {
			os::input_event_t move{ };
			move.m_kind = os::input_kind_t::mouse_move;
			move.m_x    = m_options.m_mid_x;
			move.m_y    = m_options.m_mid_y;
			UiBackend::instance( ).push_input( move );
		}
	}

	void Sandbox::paint_game_frame( std::int32_t width, std::int32_t height ) {
		// coloured bands and a bright panel, like a test chamber's lit walls.
		constexpr D3DCOLOR colours[]{ D3DCOLOR_XRGB( 196, 120, 40 ), D3DCOLOR_XRGB( 60, 130, 200 ),
		                              D3DCOLOR_XRGB( 230, 230, 225 ), D3DCOLOR_XRGB( 40, 160, 90 ),
		                              D3DCOLOR_XRGB( 30, 32, 36 ) };

		constexpr std::int32_t bands = 10;
		for( std::int32_t band = 0; band < bands; ++band ) {
			const D3DRECT rect{ band * width / bands, 0, ( band + 1 ) * width / bands, height };
			m_device->Clear( 1, &rect, D3DCLEAR_TARGET, colours[ band % 5 ], 1.0f, 0 );
		}

		const D3DRECT panel{ width / 2, height / 4, width * 3 / 4, height * 3 / 4 };
		m_device->Clear( 1, &panel, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 250, 250, 250 ), 1.0f, 0 );
	}

	bool Sandbox::frame( const D3DPRESENT_PARAMETERS& parameters ) {
		// the sandbox's game thread is this loop: the screens' events raised
		// by the last frame run first, as the client runs them (#504).
		const auto frame_from = std::chrono::steady_clock::now( );
		UiBackend::instance( ).run_events( );
		const auto   events_to = std::chrono::steady_clock::now( );
		const bool   recording = !m_options.m_record.empty( );
		const double seconds =
		    recording ? static_cast< double >( m_frames ) / m_options.m_record_fps
		              : std::chrono::duration< double >( std::chrono::steady_clock::now( ) - m_start ).count( );
		g_record_seconds = seconds;
		++m_frames;
		std::snprintf( m_time, sizeof( m_time ), "%.2f", seconds );
		m_ui.dirty( m_model, "time" );
		m_ui.dirty( m_model, "frames" );

		if( m_options.m_unstyle && m_frames == 5 )
			m_ui.remove_stylesheet( "sandbox" );

		// once the page has shown and read its values.
		if( m_options.m_dropdown && m_frames == 5 )
			open_dropdown( );

		if( !m_options.m_colour.empty( ) && m_frames == 5 )
			m_settings.colours( ).open( static_cast< std::int32_t >( m_config.find( m_options.m_colour.c_str( ) ) ) );

		// --probe: one probe every few frames once the screen shows, and
		// the report of the one before.
		if( m_frames % 5 == 0 && m_frames >= 10 ) {
			print_probe( );

			if( m_probed < m_options.m_probes.size( ) ) {
				UiBackend::instance( ).request_probe( m_options.m_probes[ m_probed ].first.c_str( ),
				                                      m_options.m_probes[ m_probed ].second.c_str( ) );
				++m_probed;
			}
		}

		m_device->Clear( 0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 42, 46, 51 ), 1.0f, 0 );

		// --pause and --console: a stand-in for the game's frame, with hard
		// edges, so the blurred backdrop behind the pause menu (#246), the
		// chamber behind the run-finished panel (#326) and the
		// game below the console's bar (#311) can be seen.
		if( m_options.m_pause || m_options.m_console || m_options.m_cm_finish || m_options.m_chat )
			paint_game_frame( static_cast< std::int32_t >( parameters.BackBufferWidth ),
			                  static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		// --hud and --pause: the frame (the update and the UI's draw) is timed.
		const auto drawn_from = std::chrono::steady_clock::now( );

		if( m_options.m_hud )
			m_hud.tick( );

		if( m_options.m_fullgame )
			m_fullgame.tick( );

		if( m_options.m_loading )
			m_loading.tick( seconds );

		if( m_options.m_triggers )
			m_triggers.tick( static_cast< std::int32_t >( parameters.BackBufferWidth ),
			                 static_cast< std::int32_t >( parameters.BackBufferHeight ), seconds );

		// the panel's frame listener in the client (#1219).
		if( m_options.m_session )
			m_session.settle( );

		if( m_options.m_pause )
			m_pause.frame( );

		if( m_options.m_cm )
			m_cm.frame( );

		if( m_options.m_fullgame_menu )
			m_fullgame_menu.frame( );

		if( m_options.m_demos )
			m_demos.frame( );

		if( m_options.m_cm_finish )
			m_cm_finish.frame( );

		if( m_options.m_coop_lobby )
			m_coop_lobby.frame( );

		if( m_options.m_console )
			m_console.frame( );

		if( m_options.m_chat )
			m_chat.frame( );

		if( m_options.m_modpacks || m_options.m_settings )
			m_modpacks.frame( );

		if( m_options.m_menu )
			m_menu.frame( static_cast< float >( seconds - m_last_frame ) );

		m_last_frame = seconds;

		if( recording )
			record_input( );

		UiBackend::instance( ).frame( static_cast< std::int32_t >( parameters.BackBufferWidth ),
		                              static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		// --frame-times: what the game thread's events and the UI's frame
		// cost, so a timeline's typing shows what each key costs.
		if( m_options.m_frame_times && recording && m_frames > m_options.m_warmup )
			std::printf(
			    "frame %d: %.3f ms (events %.3f ms)\n", static_cast< int >( m_frames - 1 - m_options.m_warmup ),
			    std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now( ) - frame_from ).count( ),
			    std::chrono::duration< double, std::milli >( events_to - frame_from ).count( ) );

		if( ( m_options.m_hud || m_options.m_pause ) && m_frames > 5 ) {
			m_hud_us +=
			    std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - drawn_from ).count( );
			++m_hud_frames;
		}

		// fonts and images load on the first frames; half a second (the
		// default --wait) covers them even on a software Vulkan driver.
		bool running = !recording || record_frame( parameters );

		// --mid: the change a few frames before the picture, so the picture
		// catches its transition (0.12 s) on the way; an opened row menu
		// once it has settled; a Session settings row once the smooth scroll
		// to it has ended.
		// Session settings' Switch to Practice: once its sections have
		// faded in (a --record run with a probe shows the fade).
		const double mid_lead = m_options.m_mid == "row"        ? 1.5
		                        : m_options.m_mid == "practice" ? 1.0
		                        : m_options.m_mid == "menu"     ? 0.3
		                                                        : 0.05;
		if( !m_options.m_mid.empty( ) && m_mid_at < 0.0 && seconds > m_options.m_wait - mid_lead && m_frames >= 10 ) {
			start_mid( );
			m_mid_at = seconds;
		}

		// --switch: the page opens two frames before the picture, well
		// inside a fade, so a fade would show in it.
		const bool ready = !m_options.m_screenshot.empty( ) && seconds > m_options.m_wait && m_frames >= 10;
		if( ready && m_options.m_switch_page > -2 && m_switch_frame == 0 ) {
			m_settings.show( m_options.m_switch_page );
			m_switch_frame = m_frames;
		}

		if( ready && ( m_switch_frame == 0 || m_frames >= m_switch_frame + 2 ) &&
		    ( m_options.m_mid.empty( ) || ( m_mid_at >= 0.0 && seconds > m_mid_at + mid_lead ) ) ) {
			if( m_mid_at >= 0.0 )
				std::printf( "--mid %s: %.0f ms before the picture\n", m_options.m_mid.c_str( ),
				             ( seconds - m_mid_at ) * 1000.0 );

			std::printf( save_back_buffer( m_device, m_options.m_screenshot.c_str( ) ) ? "saved %s\n"
			                                                                           : "couldn't save %s\n",
			             m_options.m_screenshot.c_str( ) );
			running = false;
		}

		m_device->Present( nullptr, nullptr, nullptr, nullptr );

		return running;
	}

	void Sandbox::record_input( ) {
		const std::int32_t index = m_frames - 1 - m_options.m_warmup;
		if( index < 0 )
			return;

		const auto probe = []( void*, const std::string& screen, const std::string& action ) {
			UiBackend::instance( ).request_probe( screen.c_str( ), action.c_str( ) );
		};

		m_timeline.step( index, &resolve_target, probe, this, m_timeline_events );

		for( const os::input_event_t& event : m_timeline_events )
			UiBackend::instance( ).push_input( event );
	}

	bool Sandbox::record_frame( const D3DPRESENT_PARAMETERS& parameters ) {
		const std::int32_t index = m_frames - 1 - m_options.m_warmup;
		if( index < 0 )
			return true;

		if( m_cursor_shown && m_timeline.pointer_x( ) >= 0.0f )
			m_cursor.draw( m_device, m_timeline.pointer_x( ), m_timeline.pointer_y( ), m_timeline.pointer_down( ),
			               static_cast< std::int32_t >( parameters.BackBufferHeight ) );

		char name[ 16 ];
		std::snprintf( name, sizeof( name ), "/%05d.bmp", static_cast< int >( index ) );

		if( !save_back_buffer( m_device, ( m_options.m_record + name ).c_str( ) ) ) {
			std::printf( "couldn't save %s%s\n", m_options.m_record.c_str( ), name );
			return false;
		}

		if( index + 1 < m_options.m_record_frames )
			return true;

		std::printf( "recorded %d frames at %d fps into %s\n", static_cast< int >( m_options.m_record_frames ),
		             static_cast< int >( m_options.m_record_fps ), m_options.m_record.c_str( ) );

		return false;
	}

	bool Sandbox::resolve_target( void* context, const std::string& screen, const std::string& name, float& x,
	                              float& y ) {
		auto& sandbox = *static_cast< Sandbox* >( context );

		if( screen == "hud" )
			return sandbox.m_hud.element_centre( name, x, y );

		// `action#n`: the nth element with that action, from 1 (a list's rows share theirs).
		const std::size_t mark = name.rfind( '#' );
		const int         nth  = mark != std::string::npos ? std::atoi( name.c_str( ) + mark + 1 ) : 1;

		return nth >= 1 && UiBackend::instance( ).clickable_centre( screen.c_str( ), name.substr( 0, mark ).c_str( ),
		                                                            static_cast< std::size_t >( nth - 1 ), x, y );
	}

	void Sandbox::print_probe( ) {
		std::string report;

		if( UiBackend::instance( ).probe_report( report ) )
			std::printf( "%s", report.c_str( ) );
	}

	void Sandbox::stop( ) {
		UiBackend& backend = UiBackend::instance( );

		if( m_options.m_hud && m_hud_frames > 0 )
			std::printf( "hud frame: %.1f us average over %llu frames (HUD update and UI draw)\n",
			             m_hud_us / static_cast< double >( m_hud_frames ),
			             static_cast< unsigned long long >( m_hud_frames ) );

		if( m_options.m_pause && m_hud_frames > 0 )
			std::printf(
			    "pause frame: %.1f us average over %llu frames (UI update and draw); backdrop capture: %u us, once\n",
			    m_hud_us / static_cast< double >( m_hud_frames ), static_cast< unsigned long long >( m_hud_frames ),
			    backend.backdrop_us( ) );

		print_probe( );
		std::printf( "ui warnings: %u\n", backend.warnings( ) );
		backend.detach( );
	}

	void sample_invite( coop_lobby::InviteCard& card ) {
		coop_lobby::InviteCard::sources_t sources{ };
		sources.m_invites = []( void*, lobby_invite_t* out, std::size_t capacity ) -> std::size_t {
			if( capacity == 0 )
				return 0;

			out[ 0 ] = { 76561198000000001ull, 9000, "Ally" };
			return 1;
		};

		sources.m_join = []( void*, std::uint64_t lobby ) {
			std::printf( "the game would join the friend's session %llu now\n",
			             static_cast< unsigned long long >( lobby ) );

			return false;
		};

		card.set_sources( sources );
		card.refresh( );
	}
}
