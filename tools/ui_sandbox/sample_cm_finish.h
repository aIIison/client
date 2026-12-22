#pragma once

#include "challenge_mode/cm_finish_screen.h"
#include "events.h"
#include "game_state.h"
#include "sample_cm.h"
#include "ui.h"

#include <array>
#include <string>

// ui_sandbox --cm-finish
// [pb|wr|friends|splits|splits-best|splits-wr|splits-run|splits-pick|
// browse|slower|noboard|cheated|unguarded|guest|partner]:
// the run-finished screen (#326, #1078) over a finished Portal Gun, with the sample chambers' times and boards. pb (the
// default) is a new PB with two new golds and the boards known. wr and friends set the opening view. splits shows the
// run breakdown against the PB, the timer's Compare against; splits-best, splits-wr and splits-run start it at that
// comparison instead (the WR lacks one split; no board run is chosen), and splits-pick picks
// Best segments on the tab after it opened at the PB (#1211). browse selects Smooth Jazz while keeping
// the Portal Gun result. slower finishes behind the PB.
// noboard has no board data, and the board column
// says why; cheated is a faster run that isn't saved; unguarded is the
// same where the game's upload couldn't be blocked; guest is a coop guest's
// Doors; partner is the host's Doors with a recorded partner that waited
// 12 s (#974). Every button says what the game would do; a closed panel opens
// again after a moment.
namespace p2sr::sandbox {
	class SampleCmFinish {
	public:
		explicit SampleCmFinish( Ui& ui );
		~SampleCmFinish( );
		SampleCmFinish( const SampleCmFinish& )            = delete;
		SampleCmFinish& operator=( const SampleCmFinish& ) = delete;

		bool start( const std::string& state );

		// once per frame: a closed panel opens again after about a second.
		void frame( );

	private:
		static bool say( void* context, const char* text );

		// each comparison's splits and final time, in comparison_t order.
		struct compare_t {
			std::array< split_t, max_store_splits > m_splits{ };
			std::size_t                             m_count{ };
			std::int32_t                            m_final{ no_time };
		};

		static std::size_t comparison( void* context, timer::comparison_t comparison, split_t* splits,
		                               std::size_t capacity, std::int32_t& final_ticks );
		void               build_comparisons( const cm::finish_input_t& input );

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
