#include "console.h"
#include "takeover.h"

#include <algorithm>
#include <cstdio>

// a takeover's retries: the savestate at the lead-in they go on from, and how they went.
namespace p2sr::takeover {
	// -- keeping the lead-in --

	void Takeover::keep_lead_in( ) {
		void* context = m_sources.m_replay.m_context;

		if( m_savestate != savestate_t::none || m_refused || !m_sources.m_can_keep( context ) )
			return;

		// one of the player's is on its way: the next frame asks again.
		if( !m_sources.m_keep( context ) )
			return;

		m_savestate    = savestate_t::asked;
		m_kept_target  = m_target;
		m_kept_lead_in = m_lead_in;
	}

	void Takeover::kept( bool worked, const char* why ) {
		// the level or the lead-in went meanwhile.
		if( m_savestate != savestate_t::asked || !plays( ) ) {
			forget_lead_in( );
			return;
		}

		if( worked ) {
			m_savestate = savestate_t::kept;
			m_replay.save_clock( m_kept_clock );
			m_other.save_clock( m_kept_other );
			console_detail( "[p2sr] takeover: a retry starts %d ticks before the point\n", m_target - m_tick );

			return;
		}

		// said once: the retries play the run again.
		m_savestate = savestate_t::none;
		m_refused   = true;

		char text[ 256 ];
		std::snprintf( text, sizeof( text ), "Retries play the run again here: %s", why );
		m_sources.m_toast( m_sources.m_replay.m_context, text );
		console_detail( "[p2sr] %s\n", text );
	}

	// one still on its way finds nothing to load, and one being made is dropped as it comes (kept).
	void Takeover::forget_lead_in( ) {
		m_savestate = savestate_t::none;
		m_sources.m_drop( m_sources.m_replay.m_context );
	}

	// -- going back to it --

	bool Takeover::retry( ) {
		// one is on its way.
		if( m_phase == phase_t::loading )
			return true;

		const bool started = m_phase == phase_t::playing || m_phase == phase_t::yours;

		if( !started || m_savestate != savestate_t::kept )
			return false;

		// another point or lead-in was chosen since? then the level loads, and that one is kept.
		aim_at_point( );

		if( m_target != m_kept_target || m_lead_in != m_kept_lead_in )
			return false;

		if( !m_sources.m_load( m_sources.m_replay.m_context ) )
			return false;

		m_phase = phase_t::loading;
		return true;
	}

	bool Takeover::resume_run( ) {
		return m_replay.resume( m_kept_clock ) && ( !m_run->robots( ).m_both || m_other.resume( m_kept_other ) );
	}

	void Takeover::loaded( bool worked, const char* why ) {
		// the takeover or the level ended meanwhile.
		if( m_phase != phase_t::loading )
			return;

		if( !worked || !resume_run( ) ) {
			console_detail( "[p2sr] takeover: %s, so the chamber loads\n", worked ? "the run can't go on" : why );
			forget_lead_in( );
			restart_chamber( );

			return;
		}

		// cut to the lead-in: the picture comes in softly.
		m_sources.m_fade_in( m_sources.m_replay.m_context );

		// a coop run's lead-in may start before its robots are dropped in.
		m_alive  = false;
		m_picked = false;
		m_phase  = phase_t::playing;
	}

	// -- how they went --

	void Takeover::count_try( ) {
		// another point starts over.
		if( m_target != m_tried_target ) {
			m_tried_target = m_target;
			m_tries        = 0;
			m_best_gap     = no_time;
		}

		++m_tries;
	}

	// our time and the run's start together, so the gap is what the player won or lost since the point.
	void Takeover::on_timer_finish( const timer_finish_event_t& event ) {
		if( m_phase != phase_t::yours || event.m_timer != timer_kind_t::challenge_mode )
			return;

		const std::int32_t gap = event.m_ticks - m_run->timeline( ).m_ticks;
		m_best_gap             = m_best_gap == no_time ? gap : std::min( m_best_gap, gap );
	}
}
