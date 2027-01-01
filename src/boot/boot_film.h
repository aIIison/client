#pragma once

#include "update_check/release_check.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <string>

// the startup film over this start, and the updates: one that waits goes in before anything else, and one that came out
// since the last start goes in while the film plays. either way the new p2sr then has to run in place of this one.
namespace p2sr::boot {
	// what this start runs from.
	struct folders_t {
		std::string m_client;  // the one p2sr is in
		std::string m_data;    // the user data folder of this run; empty when there is none
		std::string m_game;
	};

	// whether start_film has one to start: not where it can't play, and not when one plays already.
	bool film_starts( const folders_t& folders, bool test_mode );

	// covers the start with the film. asks: it has the question about instant savestates in it (os/splash.h). false where
	// it can't play, and when one plays already.
	bool start_film( const folders_t& folders, bool test_mode, bool asks = false );

	// swaps a staged update in. true when it did, with its version.
	bool install_staged( const std::string& client_folder, const update_check::package_kind_t& package,
	                     std::string& version );

	// an update that goes in behind the film: the newest release is asked for while the start goes on. whatever takes too
	// long is left to the core's own check, which runs while the player plays.
	class FilmUpdate {
	public:
		// asks at once, on a thread of its own. film: whether one plays or will; without one nobody is asked.
		FilmUpdate( const folders_t& folders, const update_check::package_kind_t& package, bool test_mode, bool film );
		~FilmUpdate( );
		FilmUpdate( const FilmUpdate& )            = delete;
		FilmUpdate& operator=( const FilmUpdate& ) = delete;

		// waits for the answer, until a second after the question, and swaps a newer release in, with a line on the film that
		// says so. true when it did, with its version. film: whether it plays. no request goes on after this.
		bool install( bool film, std::string& version );

	private:
		const folders_t                     m_folders;
		const update_check::package_kind_t& m_package;

		// the request.
		update_check::choices_t        m_choices;
		std::string                    m_test_origin;
		std::array< std::uint8_t, 32 > m_test_key{ };
		std::atomic_bool               m_cancel{ };
		update_check::check_options_t  m_options;

		// what it brought.
		update_check::release_t m_release;
		std::string             m_problem;

		// its thread uses the members above, so it goes first.
		std::chrono::steady_clock::time_point m_deadline;
		std::future< bool >                   m_answer;
	};
}
