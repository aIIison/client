#pragma once

#include "challenge_mode/cm_finish_screen.h"
#include "events.h"
#include "game_state.h"
#include "sample_cm.h"
#include "ui.h"

#include <array>
#include <string>

// ui_sandbox --cm-finish: the run-finished screen over a finished chamber, with the sample chambers' times and
// boards. every button says what the game would do; a closed panel opens again after a moment.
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

		static bool say( void* context, const char* text );

		// the steps of start.
		void                 make_attempt( const std::string& state, attempt_t& attempt );
		cm::finish_actions_t make_actions( );
		setting_id_t         add_compare_setting( );
		bool                 install_screen( const std::string& state );
		bool                 open_at( const std::string& state );

		// each comparison's splits and final time, in comparison_t order.
		struct compare_t {
			std::array< split_t, max_store_splits > m_splits{ };
			std::size_t                             m_count{ };
			std::int32_t                            m_final{ no_time };
		};

		std::size_t comparison( timer::comparison_t comparison, split_t* splits, std::size_t capacity,
		                        std::int32_t& final_ticks ) const;
		void        build_comparisons( const cm::finish_input_t& input );

		Config                                           m_config;
		Ui&                                              m_ui;
		Events                                           m_events;
		game_state_t                                     m_state{ };
		SampleChambers                                   m_chambers;
		cm::CmFinishScreen                               m_screen;
		cm::finish_view_t                                m_view{ };
		bool                                             m_can_watch{ };  // a coop guest's demo isn't shown as recorded
		int                                              m_closed_frames{ };
		std::array< compare_t, timer::comparison_count > m_compares{ };
	};
}
