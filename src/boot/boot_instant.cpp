#include "boot_instant.h"

#include "boot_log.h"
#include "dialog.h"
#include "loading/instant_launch.h"
#include "splash.h"
#include "user_data.h"

namespace p2sr::boot {
	namespace {
		game_restart::answer_t ask( ) {
			std::string problem;

			const os::choice_t choice = os::ask_two( "P2SR Client", game_restart::question_heading,
			                                         game_restart::question_text, game_restart::question_with,
			                                         game_restart::question_without, problem );
			if( choice == os::choice_t::unavailable ) {
				write_log( "[p2sr] instant savestates: the question couldn't be asked: %s", problem.c_str( ) );
				return game_restart::answer_t::unavailable;
			}

			return choice == os::choice_t::first ? game_restart::answer_t::with : game_restart::answer_t::without;
		}
	}

	void choose_instant_savestates( const std::string& folder, bool test_mode ) {
		// an update went in behind the film that plays: the version before asked, and the answer stands.
		if( os::splash_plays( ) && !game_restart::restarted( folder ) )
			return;

		const game_restart::launch_choice_t choice = game_restart::choose_at_boot(
		    folder, test_mode, os::environment_variable( game_restart::test_answer_variable ), &ask );

		// set or cleared every time: only this boot step speaks for this start.
		os::set_environment_variable( game_restart::instant_variable, choice.m_instant ? "1" : "" );

		const char* what = choice.m_instant ? "with them" : "without them";

		if( choice.m_restart )
			what = "as the restart's resume file says";

		write_log( "[p2sr] instant savestates: this start %s (%s%s)", what, choice.m_asked ? "asked: " : "",
		           choice.m_why );
	}
}
