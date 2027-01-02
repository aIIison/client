#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "demos.h"
#include "setting_stamps.h"
#include "stamp_summary.h"
#include "store.h"

#include <string>

// what a demo holds, and what one that starts now would record, in the console.
namespace p2sr::demos {
	namespace {
		// p2sr_demo_verify [file]: players see the summary on the Demos screen. a path that
		// isn't absolute is in the demos folder; without one, it is the newest demo.
		void demo_verify_command( const sdk::CCommand& command ) {
			const char* file = command.Arg( 1 );
			demo_t      newest{ };

			// no file given: take the newest.
			if( !file[ 0 ] ) {
				if( g_client.store( ).demos( nullptr, &newest, 1 ) != 1 ) {
					console_print( "[p2sr] demo verify: no recorded demo\n" );
					return;
				}

				file = newest.m_file;
			}

			// read it.
			const std::string path = path_in( g_client.get< Demos >( ).folder( ), file );
			stamp::report_t   report;

			if( !stamp::read_file( path, report ) ) {
				console_print( "[p2sr] demo verify: %s couldn't be read as a demo\n", path.c_str( ) );
				return;
			}

			// say what it holds.
			console_print( "[p2sr] demo verify: %s\n", path.c_str( ) );
			print_report(
			    report, []( void*, const char* line ) { console_print( "[p2sr]   %s\n", line ); }, nullptr );
		}

		// p2sr_demo_settings: the settings outside the console that a demo starting now
		// records, with each picture's BLAKE3; the Settings page shows them to players.
		void demo_settings_command( const sdk::CCommand& ) {
			print_settings(
			    g_client, []( void*, const char* line ) { console_print( "[p2sr] demo setting: %s\n", line ); }, nullptr );
		}
	}

	void DemoStamps::first_frame( ) {
		game( ).add_command(
		    "p2sr_demo_verify",
		    "Check a demo's signature and demo data format and print its verification data: p2sr_demo_verify [file], "
		    "the newest demo without one.",
		    &demo_verify_command );

		game( ).add_command(
		    "p2sr_demo_settings",
		    "Print the crosshair and portal indicator settings a demo records, with each picture's file and BLAKE3.",
		    &demo_settings_command );
	}
}
