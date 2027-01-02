#include "demo_stamps.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "coop/coop_link.h"
#include "fullgame/fullgame.h"
#include "text.h"

// the fullgame run a demo is of: its id, rules, save, visits and splits so far in every file of it, and where it is.
namespace p2sr::demos {
	namespace {
		// the host knows whether it sent the run, the guest whether it came with an id.
		stamp::pairing_t pairing_of( const fullgame::Timer& timer, const game_state_t& game, bool sent ) noexcept {
			if( game.m_coop_role == coop_role_t::none || game.m_splitscreen )
				return stamp::pairing_t::alone;

			if( game.m_coop_role == coop_role_t::host )
				return sent ? stamp::pairing_t::sent : stamp::pairing_t::not_sent;

			if( !timer.following( ) )
				return stamp::pairing_t::no_run;

			return timer.host_gave_id( ) ? stamp::pairing_t::received : stamp::pairing_t::own_id;
		}
	}

	stamp_run_t DemoStamps::run_now( ) const {
		const fullgame::Timer& timer = get< fullgame::Timer >( );
		const game_state_t&    game  = client( ).game_state( );
		const bool             sent  = get< coop::Link >( ).sent_run( timer.run_id( ) );

		stamp_run_t run{ };
		run.m_id    = timer.run_id( );
		run.m_waits = timer.waiting( );
		run.m_ticks = timer.ticks( );
		run.m_rules = timer.rules( );
		run.m_side  = { game.m_coop_role, pairing_of( timer, game, sent ), timer.earlier_id( ) };

		// a chamber in challenge mode needs no run.
		run.m_unknown = game.m_coop_role == coop_role_t::guest && !game.m_challenge_mode;

		return run;
	}

	// this file has the run, or what waits for it has.
	bool DemoStamps::run_written( ) const noexcept {
		return m_id_written || m_held.holds( m_run_id );
	}

	// -- what a file says of the run --

	// which run it is, what it is timed by, whose recording this is and every visit so far.
	void DemoStamps::write_run( const stamp_run_t& run ) {
		m_run_told       = run;
		m_visits_written = 0;
		m_run_id         = stamp::run_id( run.m_id, m_run_category );
		m_id_written     = write( m_run_id, stream_t::run );

		write( stamp::run_rules( run.m_id, fullgame::rules_text( run.m_rules ) ), stream_t::run );
		write( stamp::run_side( run.m_id, run.m_side ), stream_t::run );
		write_visits( run );
	}

	// the visits this file doesn't have yet.
	void DemoStamps::write_visits( const stamp_run_t& run ) {
		const fullgame::run_history_t& history = get< fullgame::Timer >( ).history( );

		for( const stamp::MessageWriter& message : stamp::run_visits( run.m_id, history, m_visits_written ) )
			write( message, stream_t::run );

		m_visits_written = history.m_visits.size( );
	}

	void DemoStamps::write_run_state( const stamp_run_t& run, stamp::run_state_t state, std::int32_t ticks ) {
		const fullgame::run_history_t&          history = get< fullgame::Timer >( ).history( );
		const std::vector< fullgame::visit_t >& visits  = history.m_visits;

		stamp::run_place_t place{ };
		place.m_state  = state;
		place.m_visits = static_cast< std::uint32_t >( visits.size( ) );
		place.m_ticks  = ticks;
		place.m_map    = m_map;
		place.m_why    = history.m_over;

		// a map's end finishes a run only once the next one loads.
		if( state == stamp::run_state_t::finished && !visits.empty( ) )
			place.m_map = visits.back( ).m_map;

		write( stamp::run_state( run.m_id, place ), stream_t::run );
	}

	// -- the run, from its start to its end --

	void DemoStamps::start_run( const char* category ) {
		copy_text( m_run_category, category );
		write_run( run_now( ) );
	}

	// a save start: which, its ticks and the save's hash, here and in every later file of the run.
	void DemoStamps::run_save_start( ) {
		const fullgame::Timer&          timer  = get< fullgame::Timer >( );
		const fullgame::start_choice_t& choice = timer.start_choice( );
		m_has_run_save                         = timer.category( ).m_start_choice && choice.m_save;

		if( !m_has_run_save )
			return;

		const std::string     file = std::string{ choice.m_save } + ".sav";
		const blake3_digest_t hash = SaveRedirect::loaded_save( ).hash_of( Client::run_saves_folder( ) + "/" + file );

		m_run_save = stamp::run_save( choice.m_id, fullgame::start_ticks( timer.category( ), choice ), file.c_str( ), hash );
		write( m_run_save, stream_t::run );
	}

	// a further file of the run going, once its level is known.
	void DemoStamps::run_so_far( ) {
		const stamp_run_t run = run_now( );

		if( !m_fullgame.m_running ) {
			if( run.m_unknown )
				write( stamp::run_side( { }, { coop_role_t::guest, stamp::pairing_t::no_run } ), stream_t::run );

			return;
		}

		if( run_written( ) )
			return;

		// a level that isn't the run's says only that.
		if( run.m_waits ) {
			write_run_state( run, stamp::run_state_t::waits, run.m_ticks );
			return;
		}

		write_run( run );

		if( m_has_run_save )
			write( m_run_save, stream_t::run );

		write_splits( m_fullgame, false );
		write_run_state( run, stamp::run_state_t::goes_on, run.m_ticks );
	}

	// what can change of the run in the middle of a file: the host's id comes late, the guest is sent the run, a setting
	// changes the rules, or challenge mode comes on.
	void DemoStamps::follow_run( ) {
		if( !m_fullgame.m_running || !m_id_written )
			return;

		const stamp_run_t run = run_now( );

		if( run.m_id != m_run_told.m_id ) {
			write_run( run );
			return;
		}

		if( !( run.m_rules == m_run_told.m_rules ) )
			write( stamp::run_rules( run.m_id, fullgame::rules_text( run.m_rules ) ), stream_t::run );

		if( !( run.m_side == m_run_told.m_side ) )
			write( stamp::run_side( run.m_id, run.m_side ), stream_t::run );

		if( run.m_waits && !m_run_told.m_waits ) {
			write_visits( run );
			write_run_state( run, stamp::run_state_t::waits, run.m_ticks );
		}

		m_run_told = run;
	}

	// the file is over: the visit that ended with it, and where the run is.
	void DemoStamps::close_run( ) {
		if( !m_fullgame.m_running || !m_id_written )
			return;

		const stamp_run_t run = run_now( );

		write_visits( run );
		write_run_state( run, run.m_waits ? stamp::run_state_t::waits : stamp::run_state_t::goes_on, run.m_ticks );
	}

	// the file with the end is one of the run's, whichever level it is of.
	void DemoStamps::end_run( bool finished, std::int32_t ticks ) {
		stamp_run_t run      = run_now( );
		const bool  same_run = run.m_id == m_run_told.m_id;

		// between two levels the game knows of no partner.
		if( same_run && !m_in_level )
			run.m_side = m_run_told.m_side;

		if( same_run && run_written( ) )
			write_visits( run );
		else
			write_run( run );

		write_run_state( run, finished ? stamp::run_state_t::finished : stamp::run_state_t::reset, ticks );
	}
}
