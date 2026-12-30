#include "boot_instant.h"

#include "boot_log.h"
#include "dialog.h"
#include "loading/instant_launch.h"
#include "splash.h"
#include "user_data.h"

namespace p2sr::boot {
	namespace {
		os::choice_t ask_in_dialog( ) {
			std::string problem;

			const os::choice_t choice = os::ask_two( "P2SR Client", game_restart::question_heading,
			                                         game_restart::question_text, game_restart::question_with,
			                                         game_restart::question_without, problem );
			if( choice == os::choice_t::unavailable )
				write_log( "[p2sr] instant savestates: the question couldn't be asked: %s", problem.c_str( ) );

			return choice;
		}

		game_restart::answer_t answer_of( os::choice_t choice ) {
			switch( choice ) {
			case os::choice_t::first:
				return game_restart::answer_t::with;
			case os::choice_t::second:
				return game_restart::answer_t::without;
			default:
				return game_restart::answer_t::unavailable;
			}
		}

		// in the film where that can play. one that ends without an answer leaves the question to the dialog.
		game_restart::answer_t ask( const folders_t& folders, bool test_mode, bool& film ) {
			film = start_film( folders, test_mode, true );

			os::choice_t choice = film ? os::wait_for_splash_answer( ) : os::choice_t::unavailable;
			if( choice == os::choice_t::unavailable ) {
				film   = false;
				choice = ask_in_dialog( );
			}

			return answer_of( choice );
		}
	}

	bool choose_instant_savestates( const folders_t& folders, bool test_mode ) {
		const std::string& folder = folders.m_data;

		// an update went in behind the film that plays: the version before asked, and the answer stands.
		if( os::splash_plays( ) && !game_restart::restarted( folder ) )
			return false;

		bool                                film   = false;
		const game_restart::launch_choice_t choice = game_restart::choose_at_boot(
		    folder, test_mode, os::environment_variable( game_restart::test_answer_variable ),
		    [ & ] { return ask( folders, test_mode, film ); } );

		// set or cleared every time: only this boot step speaks for this start.
		os::set_environment_variable( game_restart::instant_variable, choice.m_instant ? "1" : "" );

		const char* what = choice.m_instant ? "with them" : "without them";

		if( choice.m_restart )
			what = "as the restart's resume file says";

		write_log( "[p2sr] instant savestates: this start %s (%s%s)", what, choice.m_asked ? "asked: " : "",
		           choice.m_why );
		return film;
	}
}
