#pragma once

#include <string>
#include <vector>

// letting go of every held '+' button once a demo stops playing (#334). A
// demo keeps the console commands its recording ran, key binds' "+moveleft"
// and "-moveleft" among them, and runs them again as it plays; leaving it
// between the two left the button down in the next map
// (docs/re/demo_playback.md). "-moveleft" with no key number lets go of the
// button whichever keys hold it.
namespace p2sr {
	class HeldButtons {
	public:
		// one console command or variable, with its FCVAR flags; '+' and '-'
		// twins are paired by finish(). A cheat '-' is left out: without
		// sv_cheats on it would only print a refusal.
		void add_name( const char* name, int flags );

		// keeps "-name" for every "+name" whose "-name" was added too, sorted
		// and once each, and forgets the names. Call once after the names.
		void finish( );

		bool ready( ) const noexcept {
			return m_ready;
		}

		// the release lines ("-moveleft"), after finish().
		const std::vector< std::string >& releases( ) const noexcept {
			return m_releases;
		}

	private:
		std::vector< std::string > m_presses;   // names after a '+'
		std::vector< std::string > m_releases;  // names after a '-', then the lines
		bool                       m_ready{ };
	};
}
