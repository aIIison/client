#include "progress_reset.h"

#include "match_lobby_state.h"
#include "report.h"

#include <algorithm>
#include <cmath>

// the coop progress reset: the commands, the wait for them to arrive, and the pass around both.
namespace p2sr::coop_lobby {
	namespace {
		// what this player's progress says after a reset.
		reset_mark_t mark_of( coop_progress_t progress ) noexcept {
			switch( progress ) {
			case coop_progress_t::kept:
				return reset_mark_t::kept;

			case coop_progress_t::cleared:
				return reset_mark_t::reset;

			default:
				return reset_mark_t::unconfirmed;
			}
		}
	}

	const char* reset_status_text( bool resetting, reset_mark_t you, reset_mark_t partner, bool guest ) noexcept {
		if( resetting )
			return "Resetting: the run's first map loads";

		if( you == reset_mark_t::kept )
			return guest ? "Your progress still shows completed maps. Ask the host to reset again"
			             : "Progress still shows completed maps. Reset again before starting a run";

		if( you == reset_mark_t::unconfirmed )
			return "Couldn't confirm your progress reset. Check it before starting a run";

		if( you == reset_mark_t::reset && partner == reset_mark_t::reset )
			return guest ? "Reset by the host, for both of you" : "Reset for both of you";

		if( you == reset_mark_t::reset && partner == reset_mark_t::unconfirmed )
			return "Yours is reset. Ask your partner to check their progress before starting";

		if( you == reset_mark_t::reset )
			return "Yours is reset, your partner's isn't: reset again with them in the lobby";

		if( guest )
			return "Not reset: the host resets progress for both of you";

		return "Not reset since the last run: online runs start from reset progress";
	}

	const char* reset_notice( reset_mark_t partner, bool online ) noexcept {
		switch( partner ) {
		case reset_mark_t::reset:
			return online ? "Coop progress reset for both of you" : "Coop progress reset for both players";

		case reset_mark_t::unconfirmed:
			return "Your progress is reset. Couldn't confirm your partner's progress";

		default:
			return "Your coop progress is reset. Reset again once your partner is in, for both of you";
		}
	}

	// -- the reset --

	reset_result_t reset_progress( const reset_calls_t& calls, LastReset& last ) {
		// the game's own commands.
		for( const char* command : reset_progress_commands ) {
			if( !calls.m_command || !calls.m_command( calls.m_context, command ) )
				return reset_result_t::refused;
		}

		last.sent( );

		// the server's global states; all of them, or the dialogue is kept.
		return last.clear_globals( calls ) ? reset_result_t::done : reset_result_t::dialogue_kept;
	}

	void ResetWait::begin( ) noexcept {
		// one count for every wait of this game, never 0: a late answer to an older reset never confirms
		// this one.
		static std::uint32_t last_request{ };
		if( ++last_request == 0 )
			last_request = 1;

		m_request      = last_request;
		m_elapsed      = 0.0f;
		m_commands_ran = false;
		m_sent         = false;
		m_confirmed    = false;
		m_progress     = coop_progress_t::unknown;
	}

	// the link's line follows the commands' messages on the same ordered stream, so the partner's
	// answer means its progress is written.
	bool ResetWait::frame( const reset_wait_calls_t& calls, coop_partner_t partner, float frame_time ) {
		if( std::isfinite( frame_time ) && frame_time > 0.0f )
			m_elapsed += frame_time;

		// ask a partner on the client, and look for its answer.
		if( m_commands_ran && !m_sent && partner == coop_partner_t::p2sr && calls.m_send )
			m_sent = calls.m_send( calls.m_context, m_request );
		if( m_sent && !m_confirmed && calls.m_confirmed )
			m_confirmed = calls.m_confirmed( calls.m_context, m_request );

		// this may be the frame that queued the commands: the console runs them before the next one.
		m_commands_ran = true;

		// give the messages time to go out. an answer shows that they did.
		if( m_elapsed < send_seconds && !m_confirmed )
			return false;

		// is it known to have arrived here?
		const bool settled = m_elapsed >= settle_seconds;
		m_progress         = calls.m_progress ? calls.m_progress( calls.m_context ) : coop_progress_t::unknown;
		if( m_progress != coop_progress_t::cleared && !settled )
			return false;

		// and at the partner's?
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

	// -- what became of it --

	void LastReset::begin( std::uint64_t partner ) noexcept {
		*this        = LastReset{ };
		m_partner_id = partner;
	}

	void LastReset::sent( ) noexcept {
		m_own     = reset_mark_t::unconfirmed;
		m_partner = partner_reset_t::unknown;
	}

	bool LastReset::clear_globals( const reset_calls_t& calls ) {
		bool all = true;

		for( std::size_t index = 0; index < m_globals.size( ); ++index ) {
			global_reset_t& outcome = m_globals[ index ];

			if( !calls.m_set_global )
				outcome = global_reset_t::unavailable;
			else if( calls.m_set_global( calls.m_context, reset_progress_globals[ index ], 0 ) )
				outcome = global_reset_t::cleared;
			else
				outcome = global_reset_t::failed;

			all = all && outcome == global_reset_t::cleared;
		}

		return all;
	}

	void LastReset::waited( const ResetWait& wait, coop_partner_t partner ) noexcept {
		m_own = mark_of( wait.progress( ) );

		if( partner == coop_partner_t::splitscreen )
			m_partner = partner_reset_t::same_game;
		else if( wait.confirmed( ) )
			m_partner = partner_reset_t::answered;
		else if( wait.asked( ) )
			m_partner = partner_reset_t::no_answer;
		else if( partner != coop_partner_t::none )
			m_partner = partner_reset_t::not_asked;
		else if( m_partner_id == no_partner )
			m_partner = partner_reset_t::none;

		// one who left meanwhile stays unknown.
	}

	void LastReset::by_host( coop_progress_t progress, std::uint64_t host ) noexcept {
		begin( host );

		m_own     = mark_of( progress );
		m_partner = partner_reset_t::unknown;
	}

	void LastReset::level_loaded( std::uint64_t partner ) noexcept {
		if( m_level_loaded )
			begin( no_partner );

		m_level_loaded = true;

		// somebody else brings their own progress. is that known?
		const bool online     = m_partner != partner_reset_t::none && m_partner != partner_reset_t::same_game;
		const bool identified = m_partner_id != no_partner && m_partner_id != unknown_partner && partner != unknown_partner;

		if( online && !identified )
			m_partner = partner_reset_t::unknown;
		else if( m_partner_id != partner )
			m_partner = partner_reset_t::none;
	}

	void LastReset::report_progress( Report& report, bool guest ) const {
		static constexpr const char* marks[]{ "none", "reset", "unconfirmed", "kept" };
		static constexpr const char* partners[]{ "none", "unknown", "same_game", "answered", "no_answer", "not_asked" };

		// a guest that heard of no reset can't say there was none.
		const bool own_unknown     = guest && m_own == reset_mark_t::none;
		const bool partner_unknown = guest && m_partner == partner_reset_t::none;

		report.value( "own", own_unknown ? "unknown" : marks[ static_cast< std::size_t >( m_own ) ] );
		report.value( "partner", partner_unknown ? "unknown" : partners[ static_cast< std::size_t >( m_partner ) ] );
	}

	void LastReset::report_dialogue( Report& report, const char* name, bool guest ) const {
		static constexpr const char* outcomes[]{ "not_tried", "unavailable", "failed", "cleared" };

		const auto count = [ this ]( global_reset_t outcome ) {
			return static_cast< std::size_t >( std::count( m_globals.begin( ), m_globals.end( ), outcome ) );
		};

		// all of them, or some.
		const char* word = "kept";

		if( guest )
			word = "unknown";
		else if( count( global_reset_t::not_tried ) == m_globals.size( ) )
			word = "none";
		else if( count( global_reset_t::cleared ) == m_globals.size( ) )
			word = "reset";

		report.state( name, word );

		for( std::size_t index = 0; index < m_globals.size( ) && !guest; ++index )
			report.value( reset_progress_globals[ index ], outcomes[ static_cast< std::size_t >( m_globals[ index ] ) ] );
	}

	// -- the pass --

	bool ProgressReset::begin( std::uint64_t partner ) {
		if( active( ) || !m_actions.m_command || !m_actions.m_leave_map )
			return false;

		clear_marks( );
		m_last.begin( partner );
		m_phase         = reset_phase_t::loading;
		m_failure       = "";
		m_elapsed       = 0.0f;
		m_dialogue_kept = false;
		m_restarts      = false;

		return true;
	}

	bool ProgressReset::frame( const reset_frame_t& frame ) {
		switch( m_phase ) {
		case reset_phase_t::idle:
			return false;

		case reset_phase_t::loading:
			// a partner on another computer is in once its player is there; splitscreen's comes with the map.
			if( const bool partner_in = frame.m_partner_present || frame.m_partner == coop_partner_t::splitscreen;
			    frame.m_host_in_map && partner_in ) {
				// with a partner on another computer the run starts again with a reset of its own, if it can.
				const bool online = frame.m_partner != coop_partner_t::none &&
				                    frame.m_partner != coop_partner_t::splitscreen;

				m_restarts = online && m_actions.m_restart_run && m_actions.m_restart_run( m_actions.m_context );
				if( m_restarts ) {
					m_phase = reset_phase_t::idle;
					return true;
				}

				run( );
				return m_phase == reset_phase_t::idle;
			}

			// or it never comes.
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

	// the game's own commands, on this game's server: they reach every player in it.
	void ProgressReset::run( ) {
		reset_calls_t calls{ };
		calls.m_command    = m_actions.m_command;
		calls.m_set_global = m_actions.m_set_global;
		calls.m_context    = m_actions.m_context;

		const reset_result_t result = reset_progress( calls, m_last );
		if( result == reset_result_t::refused ) {
			fail( "The reset couldn't run: the game refused its command" );
			return;
		}

		// sending the commands alone confirms neither player's progress.
		m_dialogue_kept = result == reset_result_t::dialogue_kept;
		m_phase         = reset_phase_t::settling;
		m_wait.begin( );
	}

	// waits for the reset to arrive, then goes back to the menu.
	void ProgressReset::settle( const reset_frame_t& frame ) {
		reset_wait_calls_t calls{ };
		calls.m_progress  = m_actions.m_progress;
		calls.m_send      = m_actions.m_send;
		calls.m_confirmed = m_actions.m_confirmed;
		calls.m_context   = m_actions.m_context;

		// a server that is gone has nothing left to wait for.
		const coop_partner_t partner = frame.m_partner;
		const bool           arrived = m_wait.frame( calls, partner, frame.m_frame_time );
		if( frame.m_host_in_map && !arrived )
			return;

		// what is known of both players?
		m_last.waited( m_wait, partner );
		m_you = mark_of( m_wait.progress( ) );

		if( partner == coop_partner_t::splitscreen )
			m_partner = m_you;
		else if( m_wait.confirmed( ) )
			m_partner = reset_mark_t::reset;
		else if( partner != coop_partner_t::none )
			m_partner = reset_mark_t::unconfirmed;

		// the menu, so the next session reads the reset progress.
		m_phase   = reset_phase_t::leaving;
		m_elapsed = 0.0f;

		if( frame.m_host_in_map )
			m_actions.m_leave_map( m_actions.m_context );
	}

	void ProgressReset::report( Report& report, bool guest ) const {
		static constexpr const char* phases[]{ "idle", "loading", "settling", "leaving" };

		report.state( "coop_progress_reset", phases[ static_cast< std::size_t >( m_phase ) ] );
		m_last.report_progress( report, guest );
		report.value( "failed", m_failure[ 0 ] != '\0' );

		m_last.report_dialogue( report, "coop_dialogue_reset", guest );
	}

	void ProgressReset::reset_by_host( coop_progress_t progress, std::uint64_t host ) noexcept {
		m_last.by_host( progress, host );
		m_you     = mark_of( progress );
		m_partner = reset_mark_t::reset;
	}

	void ProgressReset::run_started( std::uint64_t partner ) noexcept {
		clear_marks( );
		m_last.level_loaded( partner );
	}

	void ProgressReset::run_goes_on( ) noexcept {
		clear_marks( );
		m_last.begin( no_partner );
	}

	void ProgressReset::clear_marks( ) noexcept {
		m_you     = reset_mark_t::none;
		m_partner = reset_mark_t::none;
	}

	void ProgressReset::fail( const char* why ) noexcept {
		m_phase   = reset_phase_t::idle;
		m_failure = why;
	}

}
