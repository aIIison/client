#pragma once

#include "feature.h"

namespace p2sr::practice {
	// the rows of the practice tools (practice.h), which ask them each time they are used. only the savestates have more
	// to them: instant restarts and the takeover save and load the game the same way.
	class Savestates : public Feature< Savestates > {
	public:
		Savestates( );

		// the engine's memory has to be in their arena from its first allocation, so their hooks go in here, before the
		// game is loaded, or not at all: only in a start that asked for them (Practice mode's restart, or the boot
		// step's question after one).
		void        install( ) override;
		std::string status( ) const override;
		const char* waits_for( ) const override;

		// before the client starts: this start asks for them.
		void ask_for( bool asked ) noexcept {
			m_asked = asked;
		}

		// this start has their hooks: never legal.
		bool in_this_game( ) const noexcept {
			return m_in_this_game;
		}

		// why there are none now; null while there are.
		const char* instant_problem( ) const;

		// after any one, the player's or a level's start; loaded: the game is another moment's now.
		void savestate_ran( bool loaded ) const;

	private:
		bool        m_asked{ };
		bool        m_in_this_game{ };
		std::string m_start_problem;  // why this start hasn't the ones it asked for; empty otherwise
	};

	// bookmarks.
	class Teleports : public Feature< Teleports > {
	public:
		Teleports( );
	};

	class Noclip : public Feature< Noclip > {
	public:
		Noclip( );
	};

	class Timescale : public Feature< Timescale > {
	public:
		Timescale( );
	};
}
