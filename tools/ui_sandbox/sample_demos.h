#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"

#include <string>

// ui_sandbox --demos: the Demos screen over a throwaway store and demos folder (in a temp folder, deleted on exit)
// with a dozen demos of a few chambers, PBs among them and one whose file is gone, and those of a full game run. Play
// says what the game would do; Delete and Open folder are real, in the temp folder.
namespace p2sr::sandbox {
	class SampleDemos {
	public:
		SampleDemos( Client& client, tests::FakeGame& game );
		~SampleDemos( );
		SampleDemos( const SampleDemos& )            = delete;
		SampleDemos& operator=( const SampleDemos& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

		// the screen's frame, as the game sends it at the menu: the backdrop
		// fades and the card's verification lines are read. says what the game was asked to play.
		void frame( );

	private:
		// start's steps.
		void record_samples( );
		bool install_screen( );

		Client&          m_client;
		tests::FakeGame& m_game;
		std::string      m_folder;  // the user data
	};
}
