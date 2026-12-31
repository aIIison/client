#include "run/run_mode.h"
#include "run_mode_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

// Practice for one start from Full game, and the way back to Run mode.
namespace p2sr::tests {
	namespace {
		// Practice for one start is over at the main menu, or once the coop lobby closes without one.
		bool test_practice_until_menu( ) {
			run_rig_t rig;
			if( !rig.install( ) )
				return false;

			bool lobby  = false;
			rig.m_lobby = &lobby;

			const auto practises = [ &rig ] { return rig.m_mode == run_mode_t::practice; };
			checks_t   check;

			// the menu the start came from doesn't end it, nor does the menu between two maps.
			rig.m_run_mode.practise_until_menu( );
			rig.frames( 5 );
			check( practises( ) );
			copy_text( rig.m_state.m_map, "mp_coop_doors" );
			rig.frames( 5 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frames( 1 );
			rig.m_state.m_loading = true;
			rig.frames( 5 );
			check( practises( ) );

			rig.m_state.m_loading = false;
			rig.frames( 2 );
			check( !practises( ) );

			// the lobby, closed again.
			rig.m_run_mode.practise_until_menu( );
			lobby = true;
			rig.frames( 5 );
			check( practises( ) );
			lobby = false;
			rig.frames( 2 );
			check( !practises( ) );

			// a start that didn't work.
			rig.m_run_mode.practise_until_menu( );
			rig.m_run_mode.end_visit( );
			check( !practises( ) );

			// practice that was on already stays.
			run_rig_t::set_mode( &rig, run_mode_t::practice );
			rig.m_run_mode.practise_until_menu( );
			rig.m_run_mode.end_visit( );
			copy_text( rig.m_state.m_map, "sp_a1_intro1" );
			rig.frames( 2 );
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frames( 5 );
			check( practises( ) );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "run_mode_until_menu", &test_practice_until_menu },
		};
	}

	const add_tests_t add{ tests };
}
