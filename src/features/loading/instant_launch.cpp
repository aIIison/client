#include "instant_launch.h"

#include "files.h"
#include "resume.h"

#include <filesystem>
#include <system_error>

namespace p2sr::game_restart {
	namespace {
		bool exists( const std::string& path ) {
			std::error_code error;
			return std::filesystem::is_regular_file( std::filesystem::u8path( path ), error );
		}
	}

	bool ran_with_instant( const std::string& folder ) {
		return exists( folder + "/" + instant_mark_name );
	}

	bool mark_instant( const std::string& folder, bool instant ) {
		const std::string path = folder + "/" + instant_mark_name;

		// the next start asks because of this file.
		if( instant )
			return write_file( path, "the last game ran with instant savestates: the next start asks (#1218)\n" );

		// without them the mark goes; one that isn't there is fine.
		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( path ), error );

		return !error;
	}

	answer_t parse_answer( const std::string& text ) noexcept {
		if( text == "with" )
			return answer_t::with;

		if( text == "without" )
			return answer_t::without;

		return answer_t::unavailable;
	}

	launch_choice_t choose_at_boot( const std::string& folder, bool test_mode, const std::string& test_answer,
	                                ask_fn_t ask ) {
		launch_choice_t choice{ };

		// the restart's file says itself whether the game has them; one too
		// old to use is the core's to throw away, and this start goes without.
		if( exists( folder + "/" + file_name ) ) {
			choice.m_restart = true;
			choice.m_why     = "a restart never asks";
			return choice;
		}

		// is there anything to ask about?
		if( !ran_with_instant( folder ) ) {
			choice.m_why = "the last game ran without them";
			return choice;
		}

		choice.m_asked = true;

		// a test run may bring its answer along.
		const answer_t tested = test_mode ? parse_answer( test_answer ) : answer_t::unavailable;
		if( tested != answer_t::unavailable ) {
			choice.m_instant = tested == answer_t::with;
			choice.m_why     = "the test's answer";
			return choice;
		}

		// ask the player.
		const answer_t answer = ask ? ask( ) : answer_t::unavailable;
		choice.m_instant      = answer == answer_t::with;
		choice.m_why          = answer == answer_t::unavailable
		                            ? "no dialog could be shown here, so the game starts without them"
		                            : "the player's answer";

		return choice;
	}
}
