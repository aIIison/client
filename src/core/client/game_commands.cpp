#include "game_part.h"

#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "console.h"
#include "console/console.h"
#include "coop/chat.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "demos_part.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_screen.h"
#include "game_options/game_options_screen.h"
#include "game_state.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "import/sar_import_screen.h"
#include "loading_part.h"
#include "match_lobby.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "mod_loader.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "practice/practice_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "run/ghost.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "tools_part.h"
#include "ui_backend.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {

	namespace {
		// p2sr_test_teleport <x> <y> <z> [player]: moves a player without
		// sv_cheats, so a game test reaches a chamber's end the way a run
		// does (tests/game/cm_finish.cfg); player 1 is a coop host's partner
		// (tests/game/coop_cm_flags.cfg). only under -p2sr_test, which never
		// reaches the boards.
		void P2SR_CDECL test_teleport_command( const sdk::CCommand& command ) {
			const vector_t position{ std::strtof( command.Arg( 1 ), nullptr ), std::strtof( command.Arg( 2 ), nullptr ),
			                         std::strtof( command.Arg( 3 ), nullptr ) };
			const std::int32_t player = std::strcmp( command.Arg( 4 ), "1" ) == 0 ? 1 : 0;
			console_print( g_client.game( ).m_engine.teleport( player, &position, nullptr, nullptr )
			                   ? "[p2sr] test teleport: moved\n"
			                   : "[p2sr] test teleport: the player couldn't be moved\n" );
		}

		// p2sr_test_restart <runs|instant> [script]: the badge's restart,
		// with the script the next start runs in place of this
		// one's (tests/game/game_restart.ps1). only under -p2sr_test.
		void P2SR_CDECL test_restart_command( const sdk::CCommand& command ) {
			const bool instant = std::strcmp( command.Arg( 1 ), "instant" ) == 0;
			if( !instant && std::strcmp( command.Arg( 1 ), "runs" ) != 0 ) {
				console_print( "[p2sr] usage: p2sr_test_restart <runs|instant> [next script]\n" );
				return;
			}
			g_client.loading( ).m_restart_script = command.ArgC( ) >= 3 ? command.Arg( 2 ) : "";
			g_client.loading( ).restart_game( instant );
		}

		// p2sr_test_capture <name>: the next frame as the player sees it, the
		// client's drawing included, into <user data>/logs/<name>.bmp, so a
		// game test can show a look without a screenshot of anyone's screen
		// (tests/game/ghost_wr.cfg). letters, digits, - and _ only.
		void P2SR_CDECL test_capture_command( const sdk::CCommand& command ) {
			const char* name = command.Arg( 1 );
			// a demo whose start is still being aligned hasn't
			// started yet: its frames aren't the run's.
			if( g_client.demos( ).m_demo_start.starting( ) ) {
				console_print( "[p2sr] test capture: %s not saved, the demo's start is still being aligned\n", name );
				return;
			}
			bool ok = name[ 0 ] != '\0' && std::strlen( name ) < 64;
			for( const char* at = name; ok && *at; ++at )
				ok = std::isalnum( static_cast< unsigned char >( *at ) ) || *at == '-' || *at == '_';
			if( ok )
				UiBackend::instance( ).request_capture( ( g_client.user_data( ) + "/logs/" + name + ".bmp" ).c_str( ),
				                                        0 );
			console_print( ok ? "[p2sr] test capture: logs/%s.bmp\n"
			                  : "[p2sr] test capture: %s isn't a name of letters, digits, - and _\n",
			               name );
		}

		// p2sr_test_pointer <step>: the UI's own scripted pointer (test_pointer.h),
		// so a hidden game run drags in a screen without anyone's mouse;
		// `glide handle <name> <dx> <dy> [ms]` aims at the trigger editor's
		// handle of the selected zone, as it is on the screen now.
		void P2SR_CDECL test_pointer_command( const sdk::CCommand& command ) {
			std::vector< std::string > words;
			for( int index = 1; index < command.ArgC( ); ++index )
				words.emplace_back( command.Arg( index ) );
			if( words.size( ) >= 5 && words[ 0 ] == "glide" && words[ 1 ] == "handle" ) {
				float x{ };
				float y{ };
				if( !g_client.tools( ).m_trigger_tools.handle_on_screen( words[ 2 ].c_str( ), x, y ) ) {
					console_print( "[p2sr] test pointer: no handle %s of a selected zone on the screen\n",
					               words[ 2 ].c_str( ) );
					return;
				}
				char position[ 2 ][ 32 ];
				std::snprintf( position[ 0 ], sizeof( position[ 0 ] ), "%.1f",
				               x + std::strtof( words[ 3 ].c_str( ), nullptr ) );
				std::snprintf( position[ 1 ], sizeof( position[ 1 ] ), "%.1f",
				               y + std::strtof( words[ 4 ].c_str( ), nullptr ) );
				words.erase( words.begin( ) + 1, words.begin( ) + 5 );
				words.insert( words.begin( ) + 1, { position[ 0 ], position[ 1 ] } );
			}
			std::vector< test_pointer_step_t > steps;
			std::string                        error;
			if( !parse_test_pointer( words, steps, error ) ) {
				console_print( "[p2sr] test pointer: %s\n", error.c_str( ) );
				return;
			}
			if( steps.front( ).m_kind == test_pointer_step_t::kind_t::glide && steps.front( ).m_screen.empty( ) )
				console_print( "[p2sr] test pointer: glide to %.0f %.0f\n", steps.front( ).m_x, steps.front( ).m_y );
			UiBackend::instance( ).queue_test_pointer( std::move( steps ) );
		}

		// p2sr_test_record <name> [fps] [seconds] | stop: a recording that
		// doesn't slow the game down (frame_recorder.h), into
		// <user data>/logs/<name>_<n>.qoi (QOI images) and <name>.txt.
		void P2SR_CDECL test_record_command( const sdk::CCommand& command ) {
			const char*    name     = command.Arg( 1 );
			FrameRecorder& recorder = UiBackend::instance( ).recorder( );
			if( std::strcmp( name, "stop" ) == 0 ) {
				recorder.stop( );
				console_print( "[p2sr] test record: stopping\n" );
				return;
			}
			bool ok = name[ 0 ] != '\0' && std::strlen( name ) < 64;
			for( const char* at = name; ok && *at; ++at )
				ok = std::isalnum( static_cast< unsigned char >( *at ) ) || *at == '-' || *at == '_';
			const double fps     = command.ArgC( ) > 2 ? std::strtod( command.Arg( 2 ), nullptr ) : 60.0;
			const double seconds = command.ArgC( ) > 3 ? std::strtod( command.Arg( 3 ), nullptr ) : 0.0;
			if( !ok ) {
				console_print( "[p2sr] test record: %s isn't a name of letters, digits, - and _\n", name );
				return;
			}
			const bool started = recorder.start( g_client.user_data( ) + "/logs/" + name, fps, seconds );
			console_print( started ? "[p2sr] test record: logs/%s at %.0f fps\n"
			                       : "[p2sr] test record: %s not started (a recording is still being written, "
			                         "or the fps or seconds are wrong)\n",
			               name, fps );
		}

		// p2sr_test_key <letter> [down|up]: a press and release of a letter
		// key posted to the game's window, so a game test shows a game bind
		// running (tests/game/binds.cfg) without anyone's keyboard or
		// focus; down or up sends only that half: a key held, and its
		// repeats (tests/game/held_keys_restart.cfg).
		void P2SR_CDECL test_key_command( const sdk::CCommand& command ) {
			const char*          key  = command.Arg( 1 );
			const char*          half = command.Arg( 2 );
			const os::key_post_t post = std::strcmp( half, "down" ) == 0 ? os::key_post_t::press
			                            : std::strcmp( half, "up" ) == 0 ? os::key_post_t::release
			                                                             : os::key_post_t::tap;
			const bool           ok   = key[ 0 ] && !key[ 1 ] && ( !half[ 0 ] || post != os::key_post_t::tap ) &&
			                os::post_letter_key( UiBackend::instance( ).window( ), key[ 0 ], post );
			console_print( ok ? "[p2sr] test key: %s %s\n"
			                  : "[p2sr] test key: %s %s couldn't be sent (one letter, a to z; down, up or nothing)\n",
			               key, half[ 0 ] ? half : "pressed" );
		}

		// p2sr_ui_probe <screen> [action]: what clicks on the screen's
		// elements reach, and a click on the element with that action
		// ("play()"), for the game tests (tests/game/demo_menu.cfg); the
		// report comes with the next p2sr_ui_probe, after a frame ran it.
		void P2SR_CDECL ui_probe_command( const sdk::CCommand& command ) {
			std::string report;
			if( UiBackend::instance( ).probe_report( report ) ) {
				for( std::size_t start = 0, end; start < report.size( ); start = end + 1 ) {
					end = report.find( '\n', start );
					console_print( "%s\n", report.substr( start, end - start ).c_str( ) );
					if( end == std::string::npos )
						break;
				}
			}
			if( command.ArgC( ) > 1 )
				UiBackend::instance( ).request_probe( command.Arg( 1 ), command.Arg( 2 ) );
		}

		// comparisons: the Video page's NVIDIA Reflex and AMD
		// Anti-Lag 2 rows without the settings screen. client is both Off.
		void P2SR_CDECL latency_mode_command( const sdk::CCommand& command ) {
			Config&            config   = g_client.config( );
			const setting_id_t reflex   = config.find( LatencyRows::reflex_setting );
			const setting_id_t anti_lag = config.find( LatencyRows::anti_lag_setting );
			if( command.ArgC( ) == 2 ) {
				// a row that isn't offered reads Off and takes nothing else.
				const auto put = []( setting_id_t row, const char* id ) {
					Config& rows = g_client.config( );
					return std::strcmp( rows.text( row ), id ) == 0 || rows.set_text( row, id );
				};
				const std::string mode  = command.Arg( 1 );
				const bool        known = mode == "client" || mode == "reflex" || mode == "boost" || mode == "anti_lag";
				const bool        set   = known &&
				                 put( reflex, mode == "reflex"  ? "on"
				                              : mode == "boost" ? "boost"
				                                                : "off" ) &&
				                 put( anti_lag, mode == "anti_lag" ? "on" : "off" );
				if( !set )
					console_print( "[p2sr] p2sr_latency_mode: %s isn't offered here\n", command.Arg( 1 ) );
			}
			// whether each row is on the Video page (its GPU has the path).
			const auto shown = []( setting_id_t row ) {
				const setting_info_t* info = g_client.config( ).info( row );
				return info && settings::SettingsModel::listed( *info ) ? "shown" : "hidden";
			};
			console_print( "[p2sr] video_reflex %s (%s), video_anti_lag %s (%s)\n", config.text( reflex ),
			               shown( reflex ), config.text( anti_lag ), shown( anti_lag ) );
		}
	}

	void GamePart::add_commands( ) {
		EngineBridge& engine = m_engine;

		engine.add_command( "p2sr_ui_probe",
		                    "Check what clicks on an open screen reach: p2sr_ui_probe <screen> [action to "
		                    "click]; without a screen, print the last report.",
		                    &ui_probe_command );

		engine.add_command( "p2sr_latency_mode",
		                    "Development: read or set NVIDIA Reflex and AMD Anti-Lag 2: p2sr_latency_mode "
		                    "[client|reflex|boost|anti_lag].",
		                    &latency_mode_command );

		if( !m_client->test_mode( ) )
			return;

		engine.add_command( "p2sr_test_teleport",
		                    "Move a player (test mode only): p2sr_test_teleport <x> <y> <z> [player].",
		                    &test_teleport_command );

		engine.add_command( "p2sr_test_restart",
		                    "Restart the game for runs or with instant savestates (test mode only): "
		                    "p2sr_test_restart <runs|instant> [next script].",
		                    &test_restart_command );

		engine.add_command( "p2sr_test_capture",
		                    "Save the next frame to logs/<name>.bmp (test mode only): p2sr_test_capture <name>.",
		                    &test_capture_command );

		engine.add_command(
		    "p2sr_test_pointer",
		    "Move the UI's scripted pointer (test mode only): p2sr_test_pointer glide <x> <y> [ms]|glide @<screen> "
		    "<action>[#n] [ms]|glide handle <name> <dx> <dy> [ms]|press|release|click|wait <ms>|key <name>|type "
		    "<text>|hide.",
		    &test_pointer_command );

		engine.add_command(
		    "p2sr_test_record",
		    "Record the game without slowing it (test mode only): p2sr_test_record <name> [fps 60] [seconds, 0 "
		    "until stop] | stop.",
		    &test_record_command );

		engine.add_command(
		    "p2sr_test_key",
		    "Press and let go of a letter key in the game's window (test mode only): p2sr_test_key <a-z> "
		    "[down|up].",
		    &test_key_command );
	}
}
