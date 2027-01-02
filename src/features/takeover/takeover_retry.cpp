#include "takeover.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "demos/demos.h"
#include "fps/multicore.h"
#include "practice/practice_rows.h"
#include "recorded_partner/recorded_partner.h"
#include "savestates/savestates.h"
#include "ui.h"

#include <algorithm>
#include <cstdio>

// a takeover's retries: the savestate at the lead-in they go on from, and how they went.
namespace p2sr::takeover {
	// -- keeping the lead-in --

	void Takeover::keep_lead_in( ) {
		if( m_savestate != savestate_t::none || m_refused || !can_keep_lead_in( ) )
			return;

		// one of the player's is on its way: the next frame asks again.
		if( !request_lead_in( savestate_op_t::save ) )
			return;

		m_savestate    = savestate_t::asked;
		m_kept_target  = m_target;
		m_kept_lead_in = m_lead_in;
	}

	bool Takeover::can_keep_lead_in( ) const {
		// a demo that isn't ours goes on: every retry would cut its file.
		const bool other_demo = game( ).recording( ) && !get< demos::Demos >( ).recording( );

		return !other_demo && !get< practice::Savestates >( ).instant_problem( );
	}

	// made or loaded at the start of a later frame, as the player's own savestates. false when it can't be asked for now.
	bool Takeover::request_lead_in( savestate_op_t operation ) {
		const auto done = component_callback< &Takeover::lead_in_done >;

		if( !game( ).request_savestate( operation, savestates::lead_in_slot, done, &client( ) ) )
			return false;

		// a demo still being written would come back with every retry, over the file of its finish: a taken over
		// attempt has none. and the other robot lets go of what it holds as the player is back on their own.
		if( operation == savestate_op_t::save )
			get< demos::Demos >( ).stop_recording( );
		else
			get< coop::RobotSwitch >( ).level_restarts( );

		// the multicore fix leaves the render mode alone until it is done.
		get< Multicore >( ).hold( true );
		return true;
	}

	void Takeover::lead_in_done( const savestate_done_t& result ) {
		const bool load = result.m_op == savestate_op_t::load;

		get< practice::Savestates >( ).savestate_ran( load && result.m_worked );

		if( result.m_worked )
			console_detail( "[p2sr] takeover: the lead-in %s in %.0f ms (%u MB)\n", load ? "loaded" : "was kept",
			                result.m_ms, static_cast< unsigned >( result.m_bytes >> 20 ) );

		// the takeover hears of the level's end itself.
		if( result.m_level_gone )
			return;

		// the load let go of every held button, the partner view's too, and took the partner back.
		get< coop::RemoteView >( ).savestate_done( load, result.m_worked );
		get< recorded_partner::RecordedPartner >( )
		    .savestate_done( load, recorded_partner::lead_in_slot, result.m_worked );

		// the timer, the split triggers and the place on the route line go with it.
		practice::Practice& practice = get< practice::Practice >( );

		if( load && result.m_worked )
			practice.bring_back( m_lead_in_attempt );
		else if( result.m_worked )
			practice.keep_with_savestate( m_lead_in_attempt );

		// and the run follows.
		if( load )
			loaded( result.m_worked, result.m_error );
		else
			kept( result.m_worked, result.m_error );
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
		ui( ).toast( text );
		console_detail( "[p2sr] %s\n", text );
	}

	// one still on its way finds nothing to load, and one being made is dropped as it comes (kept).
	void Takeover::forget_lead_in( ) {
		m_savestate = savestate_t::none;
		savestates::drop( savestates::lead_in_slot );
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

		if( !request_lead_in( savestate_op_t::load ) )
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
		ui( ).fade_in_picture( );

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
