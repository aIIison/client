#include "test_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "demos/demo_start.h"
#include "os.h"
#include "triggers/trigger_tools.h"
#include "ui_backend.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		// -- the game tests' commands, only under -p2sr_test, which never reaches the boards --

		// p2sr_test_teleport <x> <y> <z> [player]: moves a player without sv_cheats, so a game test reaches a
		// chamber's end the way a run does (tests/game/cm_finish.cfg). player 1 is a coop host's partner
		// (tests/game/coop_cm_flags.cfg).
		void test_teleport_command( const sdk::CCommand& command ) {
			const vector_t position{ std::strtof( command.Arg( 1 ), nullptr ), std::strtof( command.Arg( 2 ), nullptr ),
			                         std::strtof( command.Arg( 3 ), nullptr ) };

			const std::int32_t player = std::strcmp( command.Arg( 4 ), "1" ) == 0 ? 1 : 0;
			const bool         moved  = g_client.game( ).teleport( player, &position, nullptr, nullptr );

			console_print( moved ? "[p2sr] test teleport: moved\n"
			                     : "[p2sr] test teleport: the player couldn't be moved\n" );
		}

		// can a file in the logs folder have this name? letters, digits, - and _ only.
		bool valid_file_name( const char* name ) {
			if( !name[ 0 ] || std::strlen( name ) >= 64 )
				return false;

			for( const char* at = name; *at; ++at ) {
				if( !std::isalnum( static_cast< unsigned char >( *at ) ) && *at != '-' && *at != '_' )
					return false;
			}

			return true;
		}

		// p2sr_test_capture <name>: the next frame as the player sees it, the client's drawing included, into
		// <user data>/logs/<name>.bmp, so a game test can show a look without a screenshot of anyone's screen
		// (tests/game/ghost_wr.cfg).
		void test_capture_command( const sdk::CCommand& command ) {
			const char* name = command.Arg( 1 );

			// a demo whose start is still being aligned hasn't started yet: its frames aren't the run's.
			if( g_client.get< demos::DemoStart >( ).starting( ) ) {
				console_print( "[p2sr] test capture: %s not saved, the demo's start is still being aligned\n", name );
				return;
			}

			if( !valid_file_name( name ) ) {
				console_print( "[p2sr] test capture: %s isn't a name of letters, digits, - and _\n", name );
				return;
			}

			// save the next frame.
			const std::string path = g_client.user_data( ) + "/logs/" + name + ".bmp";

			UiBackend::instance( ).request_capture( path.c_str( ), 0 );
			console_print( "[p2sr] test capture: logs/%s.bmp\n", name );
		}

		// where that handle (right, left, front, back, top, bottom, centre) of the trigger editor's selected zone is on
		// the screen now, in pixels. false when nothing is edited or it is off screen.
		bool handle_on_screen( const std::string& name, float& x, float& y ) {
			constexpr const char* names[]{ "right", "left", "front", "back", "top", "bottom", "centre" };
			static_assert( std::size( names ) == static_cast< std::size_t >( triggers::handle_t::count ) );

			const triggers::zone_t* const zone   = g_client.get< triggers::TriggerTools >( ).editor( ).selected_zone( );
			const auto* const             handle = std::find( std::begin( names ), std::end( names ), name );
			triggers::game_view_t         view{ };

			if( !zone || handle == std::end( names ) ||
			    !g_client.game( ).view( view.m_matrix, view.m_width, view.m_height ) )
				return false;

			const vector_t point = triggers::handle_point( *zone, static_cast< triggers::handle_t >( handle - names ) );
			return world_to_screen( view.m_matrix, point, view.m_width, view.m_height, x, y );
		}

		// `glide handle <name> <dx> <dy> [ms]` becomes a glide to that point on the screen: the handle of the
		// trigger editor's selected zone, where it is now, moved by dx and dy. false when it isn't on the screen.
		bool aim_at_handle( std::vector< std::string >& words ) {
			float x{ };
			float y{ };

			if( !handle_on_screen( words[ 2 ], x, y ) )
				return false;

			// where it is, moved by the distances asked for.
			x += std::strtof( words[ 3 ].c_str( ), nullptr );
			y += std::strtof( words[ 4 ].c_str( ), nullptr );

			char x_text[ 32 ];
			char y_text[ 32 ];

			std::snprintf( x_text, sizeof( x_text ), "%.1f", x );
			std::snprintf( y_text, sizeof( y_text ), "%.1f", y );

			// the point takes the place of the handle's four words.
			words.erase( words.begin( ) + 1, words.begin( ) + 5 );
			words.insert( words.begin( ) + 1, { x_text, y_text } );

			return true;
		}

		// p2sr_test_pointer <step>: the UI's own scripted pointer (test_pointer.h), so a hidden game run drags in
		// a screen without anyone's mouse.
		void test_pointer_command( const sdk::CCommand& command ) {
			std::vector< std::string > words;

			for( int index = 1; index < command.ArgC( ); ++index )
				words.emplace_back( command.Arg( index ) );

			// does it aim at a handle of the trigger editor?
			const bool to_handle = words.size( ) >= 5 && words[ 0 ] == "glide" && words[ 1 ] == "handle";

			if( to_handle && !aim_at_handle( words ) ) {
				console_print( "[p2sr] test pointer: no handle %s of a selected zone on the screen\n",
				               words[ 2 ].c_str( ) );

				return;
			}

			// read the steps.
			std::vector< test_pointer_step_t > steps;
			std::string                        error;

			if( !parse_test_pointer( words, steps, error ) ) {
				console_print( "[p2sr] test pointer: %s\n", error.c_str( ) );
				return;
			}

			// a glide to a point says where, for the test's log.
			const test_pointer_step_t& first = steps.front( );

			if( first.m_kind == test_pointer_step_t::kind_t::glide && first.m_screen.empty( ) )
				console_print( "[p2sr] test pointer: glide to %.0f %.0f\n", first.m_x, first.m_y );

			UiBackend::instance( ).queue_test_pointer( std::move( steps ) );
		}

		// p2sr_test_record <name> [fps] [seconds] | stop: a recording that doesn't slow the game down
		// (frame_recorder.h), into <user data>/logs/<name>_<n>.qoi (QOI images) and <name>.txt.
		void test_record_command( const sdk::CCommand& command ) {
			const char*    name     = command.Arg( 1 );
			FrameRecorder& recorder = UiBackend::instance( ).recorder( );

			if( std::strcmp( name, "stop" ) == 0 ) {
				recorder.stop( );
				console_print( "[p2sr] test record: stopping\n" );
				return;
			}

			// the name becomes a file name.
			if( !valid_file_name( name ) ) {
				console_print( "[p2sr] test record: %s isn't a name of letters, digits, - and _\n", name );
				return;
			}

			// 60 fps, until stop, unless asked for something else.
			const double fps     = command.ArgC( ) > 2 ? std::strtod( command.Arg( 2 ), nullptr ) : 60.0;
			const double seconds = command.ArgC( ) > 3 ? std::strtod( command.Arg( 3 ), nullptr ) : 0.0;
			const bool   started = recorder.start( g_client.user_data( ) + "/logs/" + name, fps, seconds );

			console_print( started ? "[p2sr] test record: logs/%s at %.0f fps\n"
			                       : "[p2sr] test record: %s not started (a recording is still being written, "
			                         "or the fps or seconds are wrong)\n",
			               name, fps );
		}

		// down or up is only that half of a press; anything else is both.
		os::key_post_t key_half( const char* half ) {
			if( std::strcmp( half, "down" ) == 0 )
				return os::key_post_t::press;

			if( std::strcmp( half, "up" ) == 0 )
				return os::key_post_t::release;

			return os::key_post_t::tap;
		}

		// the character a key goes by in os::post_test_key; 0 for one it can't post.
		char test_key_character( const char* key ) {
			if( std::strcmp( key, "enter" ) == 0 )
				return os::enter_character;

			if( std::strcmp( key, "escape" ) == 0 )
				return os::escape_character;

			if( std::strcmp( key, "mouse4" ) == 0 )
				return os::mouse4_character;

			return key[ 0 ] && !key[ 1 ] ? key[ 0 ] : '\0';
		}

		// p2sr_test_key <letter|enter|escape|mouse4> [down|up]: a press and release of a key posted to the game's window, so
		// a game test shows a game bind running (tests/game/binds.cfg) without anyone's keyboard or focus. down or
		// up sends only that half: a key held, and its repeats (tests/game/held_keys_restart.cfg).
		void test_key_command( const sdk::CCommand& command ) {
			const char*          key  = command.Arg( 1 );
			const char*          half = command.Arg( 2 );
			const os::key_post_t post = key_half( half );

			// one key, then down, up or nothing.
			const char character  = test_key_character( key );
			const bool known_half = !half[ 0 ] || post != os::key_post_t::tap;

			// send it to the game window.
			const bool sent = known_half && os::post_test_key( UiBackend::instance( ).window( ), character, post );

			console_print(
			    sent ? "[p2sr] test key: %s %s\n"
			         : "[p2sr] test key: %s %s couldn't be sent (a letter, enter, escape or mouse4; down, up or nothing)\n",
			    key, half[ 0 ] ? half : "pressed" );
		}

		// -- development --

		// p2sr_ui_probe <screen> [action]: what clicks on the screen's elements reach, and in a game test a click on
		// the element with that action ("play()", tests/game/demo_menu.cfg). the report comes with the next
		// p2sr_ui_probe, after a frame ran it.
		void ui_probe_command( const sdk::CCommand& command ) {
			// the last probe's report, line by line.
			std::string report;

			if( UiBackend::instance( ).probe_report( report ) ) {
				std::size_t start = 0;

				while( start < report.size( ) ) {
					const std::size_t end = std::min( report.find( '\n', start ), report.size( ) );

					console_print( "%s\n", report.substr( start, end - start ).c_str( ) );
					start = end + 1;
				}
			}

			if( command.ArgC( ) < 2 )
				return;

			// the next probe.
			const char* asked  = command.Arg( 2 );
			const char* action = TestCommands::probe_action( asked, g_client.test_mode( ) );
			if( action[ 0 ] != asked[ 0 ] )
				console_print( "[p2sr] p2sr_ui_probe only reports here: it acts on a screen in game tests\n" );

			UiBackend::instance( ).request_probe( command.Arg( 1 ), action );
		}
	}

	TestCommands::TestCommands( ) : SelfAdding{ "test_commands", stage_t::mods } {
	}

	const char* TestCommands::probe_action( const char* asked, bool test_mode ) noexcept {
		return asked && test_mode ? asked : "";
	}

	void TestCommands::first_frame( ) {
		game( ).add_command( "p2sr_ui_probe",
		                     "Check what clicks on an open screen reach: p2sr_ui_probe <screen> [action to "
		                     "click, in game tests only]; without a screen, print the last report.",
		                     &ui_probe_command );

		// the rest is for game tests.
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_teleport",
		                     "Move a player (test mode only): p2sr_test_teleport <x> <y> <z> [player].",
		                     &test_teleport_command );

		game( ).add_command( "p2sr_test_capture",
		                     "Save the next frame to logs/<name>.bmp (test mode only): p2sr_test_capture <name>.",
		                     &test_capture_command );

		game( ).add_command(
		    "p2sr_test_pointer",
		    "Move the UI's scripted pointer (test mode only): p2sr_test_pointer glide <x> <y> [ms]|glide @<screen> "
		    "<action>[#n] [ms]|glide handle <name> <dx> <dy> [ms]|press|release|click|wait <ms>|key <name>|type "
		    "<text>|hide|rate <moves a second>.",
		    &test_pointer_command );

		game( ).add_command(
		    "p2sr_test_record",
		    "Record the game without slowing it (test mode only): p2sr_test_record <name> [fps 60] [seconds, 0 "
		    "until stop] | stop.",
		    &test_record_command );

		game( ).add_command(
		    "p2sr_test_key",
		    "Press and let go of a key in the game's window (test mode only): p2sr_test_key <a-z|enter|escape|mouse4> "
		    "[down|up].",
		    &test_key_command );
	}
}
