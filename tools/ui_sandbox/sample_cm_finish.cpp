#include "sample_cm_finish.h"

#include "run_mode/run_mode.h"
#include "text.h"

namespace p2sr::sandbox {
	namespace {
		// about a second at 60 fps.
		constexpr int reopen_frames = 60;
	}

	SampleCmFinish::SampleCmFinish( Ui& ui )
	    : m_ui( ui ) {
	}

	SampleCmFinish::~SampleCmFinish( ) {
		m_screen.remove( );
	}

	bool SampleCmFinish::say( void* context, const char* text ) {
		static_cast< SampleCmFinish* >( context )->m_ui.toast( text, toast_t::success );
		return true;
	}

	bool SampleCmFinish::start( const std::string& state ) {
		const bool guest = state == "guest";
		copy_text( m_state.m_map, guest ? "mp_coop_doors" : "sp_a1_intro3" );
		m_state.m_challenge_mode = true;

		// Portal Gun's splits, two of them new golds.
		timer::live_split_t splits[ 3 ]{ { { "Entry", 112 }, 112, no_time, 118, false }, { { "Button", 290 }, 178, no_time, 165, false }, { { "Exit", 520 }, 230, no_time, 236, false } };
		splits[ 0 ].m_new_gold = state.empty( ) || state == "pb";
		splits[ 2 ].m_new_gold = splits[ 0 ].m_new_gold;

		cm::finish_input_t input{ };
		input.m_map         = m_state.m_map;
		input.m_ticks       = 565;
		input.m_previous_pb = 600;
		input.m_splits      = splits;
		input.m_split_count = 3;
		input.m_sum_of_best = 530;
		input.m_check       = { false, true, false, 0 };
		input.m_saved       = true;
		input.m_guarded     = true;
		input.m_board_known = true;
		input.m_board       = { 500, 142 };
		input.m_coop_guest  = guest;
		if( state == "slower" ) {
			input.m_ticks       = 660;
			input.m_board_known = false;
		} else if( state == "cheated" || state == "unguarded" ) {
			input.m_ticks             = 480;
			input.m_saved             = false;
			input.m_guarded           = state == "cheated";
			input.m_check.m_not_legal = 1u << static_cast< std::uint32_t >( state == "cheated" ? run_mode::reason_t::cheats : run_mode::reason_t::fixes );
		}
		cm::build_finish( input, m_view );

		cm::finish_actions_t actions{ };
		actions.m_context = this;
		actions.m_restart = []( void* context ) {
			return say( context, "The chamber would restart now" );
		};
		actions.m_next = []( void* context, const char* ) {
			return say( context, "The next chamber would start now" );
		};
		actions.m_leave = []( void* context ) {
			return say( context, "The game would leave the chamber; the next chamber or the chamber list starts at the menu" );
		};
		actions.m_watch = []( void* context, const char* ) {
			return say( context, "This attempt's demo would play now" );
		};
		m_can_watch = !guest;
		return m_screen.install( { &m_ui, &m_events, actions } ) && m_screen.open( m_view, m_can_watch );
	}

	void SampleCmFinish::frame( ) {
		m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
		if( m_screen.showing( ) ) {
			m_closed_frames = 0;
			return;
		}
		if( ++m_closed_frames >= reopen_frames )
			m_screen.open( m_view, m_can_watch );
	}
}
