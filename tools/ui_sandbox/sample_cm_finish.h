#pragma once

#include "../../tests/fake_game/fake_friends.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "sample_cm.h"
#include "ui.h"

#include <string>

// ui_sandbox --cm-finish: the run-finished screen over a finished chamber, with the sample chambers' times and
// boards. Restart, Next and Leave say what the game would do; a closed panel opens again after a moment.
namespace p2sr::sandbox {
	class SampleCmFinish {
	public:
		SampleCmFinish( Client& client, tests::FakeGame& game );
		~SampleCmFinish( );
		SampleCmFinish( const SampleCmFinish& )            = delete;
		SampleCmFinish& operator=( const SampleCmFinish& ) = delete;

		// clang-format off
		// the states:
		//   pb (the default): a new PB with two new golds, boards known. wr, friends: that opening view.
		//   splits: the run breakdown against the PB. splits-best, splits-wr, splits-run: against that instead
		//     (the WR lacks one split; no board run is chosen). splits-pick: Best segments picked after opening.
		//   browse: Smooth Jazz selected, Portal Gun's result kept. slower: behind the PB.
		//   noboard: no board data, and the column says why. cheated: a faster run that isn't saved; unguarded:
		//     the same where the game's upload couldn't be blocked. practice: the attempt in practice mode.
		//   guest: a coop guest's Doors. partner: the host's Doors with a recorded partner that waited 12 s;
		//     partner-splits: the same on the Splits tab. coop: each player's splits against the PB's.
		// clang-format on
		bool start( const std::string& state );

		// once per frame: a closed panel opens again after about a second.
		void frame( );

	private:
		// the attempt's data, which the input points into.
		struct attempt_t {
			cm::finish_input_t   m_input{ };
			timer::live_split_t  m_splits[ 3 ]{ };
			timer::live_split_t  m_checkpoints[ 5 ]{ };
			timer::row_players_t m_players[ 5 ]{ };
			partner_sync::log_t  m_partner_log{ };
		};

		// the steps of start.
		void make_attempt( const std::string& state, attempt_t& attempt );
		void set_comparisons( const cm::finish_input_t& input );
		bool install_screen( const std::string& state );
		bool open_at( const std::string& state );

		SampleChambers      m_chambers;
		tests::FakeFriends  m_steam;
		Client&             m_client{ m_chambers.client( ) };
		game_state_t&       m_state{ m_chambers.state( ) };
		cm::CmFinishScreen& m_screen{ m_client.get< cm::CmFinishScreen >( ) };
		cm::finish_view_t   m_view{ };
		bool                m_can_watch{ };  // a coop guest's demo isn't shown as recorded
		int                 m_closed_frames{ };
	};
}
