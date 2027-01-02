#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "../../tests/full_run_demos.h"
#include "client.h"
#include "practice/practice_screen.h"

#include <string>

// ui_sandbox --practice: the Practice screen, opened at a remembered map in chapter 3. Start says what the game
// would do.
namespace p2sr::sandbox {
	class SamplePractice {
	public:
		SamplePractice( Client& client, tests::FakeGame& game );
		~SamplePractice( );
		SamplePractice( const SamplePractice& )            = delete;
		SamplePractice& operator=( const SamplePractice& ) = delete;

		// badge: the --badge state the tag shows; partner: the partner's demo state, with " orange" when the player
		// plays orange, empty for none; takeover: the demo state of a run taken over, empty to start from the
		// beginning.
		bool start( const std::string& badge, const std::string& partner, const std::string& takeover );

		// the downloads go on, and what the screen started is said.
		void frame( );

	private:
		bool make_folder( );
		bool install( const std::string& state );
		void put_record( const std::string& state );
		void put_full_run( const std::string& state );
		void put_takeover( );

		Client&                   m_client;
		tests::FakeGame&          m_game;
		practice::PracticeScreen& m_screen;
		tests::full_run_demos_t   m_full_run;
		std::string               m_folder;  // the user data, removed at the end
		const char*               m_map{ };  // Fizzler Intro, or Doors with a partner
	};
}
