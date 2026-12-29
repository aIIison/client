#pragma once

#include "feature.h"

namespace p2sr::practice {
	// the rows of the practice tools (practice.h), which ask them each time they are used. only the savestates have more
	// to them: instant restarts and the takeover save and load the game the same way.
	class Savestates : public Feature< Savestates > {
	public:
		Savestates( );

		void        install( ) override;
		const char* waits_for( ) const override;

		// why there are none now; null while there are.
		const char* instant_problem( ) const;

		// after any one, the player's or a level's start; loaded: the game is another moment's now.
		void savestate_ran( bool loaded ) const;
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
