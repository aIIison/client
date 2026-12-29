#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "runner_checklist.h"

#include <cstddef>
#include <string_view>

// the runner checklist's console command, for the game tests.
namespace p2sr::menu {
	namespace {
		// p2sr_test_checklist [first]: opens the runner checklist the way a first start does, or prints its lines as the
		// player sees them (tests/game/runner_checklist.cfg).
		void test_checklist_command( const sdk::CCommand& command ) {
			auto& checklist = g_client.get< RunnerChecklist >( );

			if( std::string_view{ command.Arg( 1 ) } == "first" ) {
				checklist.open_with_menu( );
				return;
			}

			console_print( "[p2sr] checklist: %s, %s before, line %zu picked\n", checklist.showing( ) ? "open" : "closed",
			               checklist.shown_before( ) ? "shown" : "not shown", checklist.picked( ) );

			for( std::size_t index = 0; index < checklist_step_count; ++index ) {
				const checklist_line_t& line = checklist.line( static_cast< checklist_step_t >( index ) );

				if( line.m_shown )
					console_print( "[p2sr] checklist line %zu: %s%s: %s\n", index, line.m_label,
					               line.m_done ? ", done" : "", line.m_note );
			}
		}
	}

	void RunnerChecklist::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_checklist",
			                     "Open the runner checklist as a first start does, or print its lines (test mode "
			                     "only): p2sr_test_checklist [first].",
			                     &test_checklist_command );
	}
}
