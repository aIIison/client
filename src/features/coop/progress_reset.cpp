#include "progress_reset.h"

#include <cmath>

namespace p2sr::coop_lobby {

	const char* reset_status_text( bool resetting, reset_mark_t you, reset_mark_t partner, bool guest ) noexcept {
		if( resetting )
			return "Resetting: the run's first map loads, then the lobby comes back";
		if( you == reset_mark_t::reset && partner == reset_mark_t::reset )
			return guest ? "Reset by the host, for both of you" : "Reset for both of you";
		if( you == reset_mark_t::reset && partner == reset_mark_t::unconfirmed )
			return "Reset. Your partner's game got it too, but can't confirm it without the client";
		if( you == reset_mark_t::reset )
			return "Yours is reset. Reset again once your partner is in, for both of you";
		if( guest )
			return "Not reset: the host resets progress for both of you";

		return "Not reset since the last run: online runs start from reset progress";
	}

	const char* reset_notice( reset_mark_t partner, bool online ) noexcept {
		switch( partner ) {
		case reset_mark_t::reset:
			return online ? "Coop progress reset for both of you" : "Coop progress reset for both players";
		case reset_mark_t::unconfirmed:
			return "Coop progress reset. Your partner doesn't run the client: the game reset theirs too, but their "
			       "game can't confirm it";
		default:
			return "Your coop progress is reset. Reset again once your partner is in, for both of you";
		}
	}

	reset_result_t reset_progress( const reset_calls_t& calls ) {
		for( const char* command : reset_progress_commands ) {
			if( !calls.m_command || !calls.m_command( calls.m_context, command ) )
				return reset_result_t::refused;
		}
		bool cleared = calls.m_set_global != nullptr;
		for( const char* name : reset_progress_globals )
			cleared = calls.m_set_global && calls.m_set_global( calls.m_context, name, 0 ) && cleared;
		return cleared ? reset_result_t::done : reset_result_t::dialogue_kept;
	}

	void ResetWait::begin( ) noexcept {
		// one count for every wait of this game, never 0: a late answer to
		// an older reset, the lobby's or Restart's, never confirms this one.
		static std::uint32_t last_request{ };
		if( ++last_request == 0 )
			last_request = 1;

		m_request   = last_request;
		m_elapsed   = 0.0f;
		m_sent      = false;
		m_confirmed = false;
	}

	// the link's line follows the commands' messages on the same ordered
	// stream, so the partner's answer means its progress is written. without
	// a client partner nothing can answer.
	bool ResetWait::frame( const reset_wait_calls_t& calls, coop_partner_t partner, float frame_time ) {
		if( std::isfinite( frame_time ) && frame_time > 0.0f )
			m_elapsed += frame_time;
		if( !m_sent && partner == coop_partner_t::p2sr && calls.m_send )
			m_sent = calls.m_send( calls.m_context, m_request );
		if( m_sent && !m_confirmed && calls.m_confirmed )
			m_confirmed = calls.m_confirmed( calls.m_context, m_request );
		if( m_elapsed < send_seconds )
			return false;

		const bool settled = m_elapsed >= settle_seconds;
		const bool cleared = calls.m_progress && calls.m_progress( calls.m_context ) == coop_progress_t::cleared;
		if( !cleared && !settled )
			return false;

		switch( partner ) {
		case coop_partner_t::none:
		case coop_partner_t::splitscreen:
			return true;
		case coop_partner_t::stock:
			return settled;
		default:
			return m_confirmed || m_elapsed >= confirm_seconds;
		}
	}

	bool ProgressReset::begin( ) {
		if( active( ) || !m_actions.m_command || !m_actions.m_leave_map )
			return false;

		m_phase         = reset_phase_t::loading;
		m_failure       = "";
		m_elapsed       = 0.0f;
		m_dialogue_kept = false;
		return true;
	}

	bool ProgressReset::frame( const reset_frame_t& frame ) {
		switch( m_phase ) {
		case reset_phase_t::idle:
			return false;
		case reset_phase_t::loading:
			// a partner on another computer is in once its player is there;
			// splitscreen's is there with the map.
			if( frame.m_host_in_map && ( frame.m_partner_present || frame.m_partner == coop_partner_t::splitscreen ) ) {
				run( );
				return m_phase == reset_phase_t::idle;
			}
			m_elapsed += frame.m_frame_time;
			if( m_elapsed >= load_seconds ) {
				fail( "The reset couldn't run: the course didn't load for both of you" );
				return true;
			}
			return false;
		case reset_phase_t::settling:
			settle( frame );
			return false;
		case reset_phase_t::leaving:
			m_elapsed += frame.m_frame_time;
			if( !frame.m_at_menu && m_elapsed < leave_seconds )
				return false;
			m_phase = reset_phase_t::idle;
			return true;
		}
		return false;
	}

	// the game's own commands, on this game's server: they reach every
	// player in it; the dialogue flags are the server's own.
	void ProgressReset::run( ) {
		const reset_result_t result =
		    reset_progress( { m_actions.m_command, m_actions.m_set_global, m_actions.m_context } );
		if( result == reset_result_t::refused ) {
			fail( "The reset couldn't run: the game refused its command" );
			return;
		}
		m_dialogue_kept = result == reset_result_t::dialogue_kept;
		m_you           = reset_mark_t::reset;
		m_partner       = reset_mark_t::none;
		m_phase         = reset_phase_t::settling;
		m_wait.begin( );
	}

	void ProgressReset::settle( const reset_frame_t& frame ) {
		const coop_partner_t partner = frame.m_partner;
		const bool           arrived =
		    m_wait.frame( { m_actions.m_progress, m_actions.m_send, m_actions.m_confirmed, m_actions.m_context },
		                  partner, frame.m_frame_time );
		if( frame.m_host_in_map && !arrived )
			return;

		if( m_wait.confirmed( ) || partner == coop_partner_t::splitscreen )
			m_partner = reset_mark_t::reset;
		else if( partner != coop_partner_t::none )
			m_partner = reset_mark_t::unconfirmed;

		// the menu, so the next session reads the reset progress.
		m_phase   = reset_phase_t::leaving;
		m_elapsed = 0.0f;
		if( frame.m_host_in_map )
			m_actions.m_leave_map( m_actions.m_context );
	}

	void ProgressReset::reset_by_host( ) noexcept {
		m_you     = reset_mark_t::reset;
		m_partner = reset_mark_t::reset;
	}

	void ProgressReset::clear( ) noexcept {
		m_you     = reset_mark_t::none;
		m_partner = reset_mark_t::none;
	}

	void ProgressReset::fail( const char* why ) noexcept {
		m_phase   = reset_phase_t::idle;
		m_failure = why;
	}

}
