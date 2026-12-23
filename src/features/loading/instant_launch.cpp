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

		if( instant )
			return write_file( path, "the last game ran with instant savestates: the next start asks (#1218)\n" );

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
		// the restart's file says itself whether the game has them; one too
		// old to use is the core's to throw away, and this start goes without.
		if( exists( folder + "/" + file_name ) )
			return { false, false, true, "a restart never asks" };

		if( !ran_with_instant( folder ) )
			return { false, false, false, "the last game ran without them" };

		const answer_t tested = test_mode ? parse_answer( test_answer ) : answer_t::unavailable;
		if( tested != answer_t::unavailable )
			return { tested == answer_t::with, true, false, "the test's answer" };

		const answer_t answer = ask ? ask( ) : answer_t::unavailable;
		if( answer == answer_t::unavailable )
			return { false, true, false, "no dialog could be shown here, so the game starts without them" };

		return { answer == answer_t::with, true, false, "the player's answer" };
	}
}
