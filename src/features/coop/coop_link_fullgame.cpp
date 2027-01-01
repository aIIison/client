#include "coop_link.h"
#include "text.h"

#include <cstddef>
#include <cstdint>

// the coop link's fullgame half: the host's run as it sends it, and the guest's timer following it.
namespace p2sr::coop {
	// what can't go out now waits for the guest: on_frame tries again.
	void Link::host_fullgame_flush( ) {
		m_host_fullgame.m_waiting = !host_fullgame_send_all( );
	}

	// a guest known only mid-run gets the start, every split and the latest level. false while something waits.
	bool Link::host_fullgame_send_all( ) {
		const fullgame::Timer* timer = m_sources.m_fullgame;
		host_fullgame_t&       host  = m_host_fullgame;

		// is there a run to tell about?
		if( !timer || ( !host.m_running && !host.m_end.m_set ) )
			return true;

		// and a guest to tell?
		if( !linked( coop_role_t::host ) )
			return false;

		// the start goes first.
		if( !host.m_start_sent && !host_fullgame_send_start( *timer ) )
			return false;

		// then its mark.
		if( timer->reconnected( ) && !host.m_reconnected_sent ) {
			host.m_reconnected_sent = host_send( fullgame_line( sync_kind_t::fullgame_reconnected ) );
			if( !host.m_reconnected_sent )
				return false;
		}

		// then every split it hasn't had.
		for( ; host.m_splits_sent < timer->split_count( ); ++host.m_splits_sent ) {
			const timer::live_split_t& split = timer->splits( )[ host.m_splits_sent ];

			sync_line_t line = fullgame_line( sync_kind_t::fullgame_split );
			line.m_index     = static_cast< std::int32_t >( host.m_splits_sent );
			line.m_ticks     = split.m_split.m_ticks;
			copy_text( line.m_name, split.m_split.m_name );

			if( !host_send( line ) )
				return false;
		}

		// the level line first: a client without resume lines counts from it.
		const bool level_sent = host_fullgame_send( sync_kind_t::fullgame_level, host.m_level ) &&
		                        host_fullgame_send( sync_kind_t::fullgame_resume, host.m_resume );

		// the end comes after all of it.
		return level_sent && host_fullgame_send_stop( );
	}

	// a line of the run the host is in.
	sync_line_t Link::fullgame_line( sync_kind_t kind ) const {
		sync_line_t line{ };
		line.m_kind    = kind;
		line.m_session = m_sources.m_session;
		line.m_attempt = m_host_fullgame.m_attempt;

		return line;
	}

	bool Link::host_fullgame_send_start( const fullgame::Timer& timer ) {
		// the id goes before it: the guest's run starts with it.
		if( !m_host_fullgame.m_id_sent ) {
			sync_line_t id = fullgame_line( sync_kind_t::fullgame_id );
			id.m_run_id    = timer.run_id( );

			m_host_fullgame.m_id_sent = host_send( id );
			if( !m_host_fullgame.m_id_sent )
				return false;
		}

		sync_line_t line = fullgame_line( sync_kind_t::fullgame_start );
		line.m_tick      = m_host_fullgame.m_start_tick;
		copy_text( line.m_name, timer.category( ).m_id );

		m_host_fullgame.m_start_sent = host_send( line );

		if( !m_host_fullgame.m_start_sent )
			return false;

		m_host_fullgame.m_guest_follows = true;
		m_sent_run                      = timer.run_id( );

		return true;
	}

	// the run's time and splits now, at tick on map: the next level or resume line.
	void Link::host_fullgame_level( std::int32_t tick, const char* map, host_level_t& level ) {
		const fullgame::Timer* timer = m_sources.m_fullgame;

		// only a host with a run going has a level to send.
		if( m_role != coop_role_t::host || !m_host_fullgame.m_running )
			return;

		if( !timer || timer->state( ) != timer::timer_state_t::running )
			return;

		// a map that isn't the run's is none of the guest's business: its time stands still meanwhile.
		if( timer->waiting( ) )
			return;

		// where the run stands on this map.
		level.m_set    = true;
		level.m_sent   = false;
		level.m_splits = static_cast< std::int32_t >( timer->split_count( ) );
		level.m_ticks  = timer->ticks( );
		level.m_tick   = tick;
		copy_text( level.m_map, map );

		host_fullgame_flush( );
	}

	// false while the line waits to go out.
	bool Link::host_fullgame_send( sync_kind_t kind, host_level_t& level ) {
		host_fullgame_t& host = m_host_fullgame;

		// nothing to send, or sent already.
		if( !level.m_set || level.m_sent )
			return true;

		// its splits have to go out first.
		if( static_cast< std::size_t >( level.m_splits ) > host.m_splits_sent )
			return false;

		// the level as a line.
		sync_line_t line = fullgame_line( kind );
		line.m_splits    = level.m_splits;
		line.m_ticks     = level.m_ticks;
		line.m_tick      = level.m_tick;
		copy_text( line.m_map, level.m_map );

		level.m_sent = host_send( line );

		return level.m_sent;
	}

	void Link::host_fullgame_stop( std::int32_t ticks, bool finished ) {
		host_fullgame_t& host = m_host_fullgame;

		// is there a run to stop?
		if( !host.m_running )
			return;

		// a guest without the start has nothing to stop.
		host.m_running        = false;
		host.m_end.m_set      = host.m_guest_follows;
		host.m_end.m_ticks    = ticks;
		host.m_end.m_finished = finished;

		host_fullgame_flush( );
	}

	// false while it waits to go out.
	bool Link::host_fullgame_send_stop( ) {
		host_end_t& end = m_host_fullgame.m_end;
		if( !end.m_set )
			return true;

		sync_line_t line = fullgame_line( sync_kind_t::fullgame_stop );
		line.m_ticks     = end.m_ticks;
		line.m_finished  = end.m_finished;
		line.m_splits    = static_cast< std::int32_t >( m_host_fullgame.m_splits_sent );
		end.m_set        = !host_send( line );

		return !end.m_set;
	}

	bool Link::guest_fullgame_receive( const sync_line_t& line ) {
		if( !m_sources.m_fullgame )
			return false;

		// a new host session or run starts over. a run spans levels, so only an older run's lines are
		// stale.
		guest_fullgame_t& run   = m_guest_fullgame;
		const bool        known = run.m_known && line.m_session == run.m_session;
		if( !known || line.m_attempt > run.m_attempt ) {
			run           = { };
			run.m_known   = true;
			run.m_session = line.m_session;
			run.m_attempt = line.m_attempt;
		}
		else if( line.m_attempt < run.m_attempt ) {
			++m_dropped;
			return false;
		}

		// note what the line says.
		switch( line.m_kind ) {
		case sync_kind_t::fullgame_id:
			run.m_id = line.m_run_id;

			// it came after the start it belongs to.
			if( run.m_start_applied )
				m_sources.m_fullgame->follow_id( run.m_id );

			break;

		case sync_kind_t::fullgame_start:
			run.m_start      = true;
			run.m_start_tick = line.m_tick;
			copy_text( run.m_category, line.m_name );
			break;

		case sync_kind_t::fullgame_reconnected:
			run.m_reconnected = true;
			break;

		case sync_kind_t::fullgame_split: {
			guest_split_t& split = run.m_splits[ static_cast< std::size_t >( line.m_index ) ];
			split.m_received     = true;
			split.m_ticks        = line.m_ticks;
			copy_text( split.m_name, line.m_name );
			break;
		}

		case sync_kind_t::fullgame_level:
		case sync_kind_t::fullgame_resume:
			if( guest_level_stale( line ) ) {
				++m_dropped;
				return false;
			}

			guest_take_level( line );
			break;

		case sync_kind_t::fullgame_stop:
			run.m_stop          = true;
			run.m_stop_ticks    = line.m_ticks;
			run.m_stop_finished = line.m_finished;
			run.m_stop_splits   = line.m_splits;
			break;

		default:
			return false;
		}

		// the timer takes what it can now.
		++m_lines;
		guest_fullgame_advance( );

		return true;
	}

	// only the latest level counts: after more splits, or later in the same split. a resume line has
	// its level line's time.
	bool Link::guest_level_stale( const sync_line_t& line ) const {
		const guest_fullgame_t& run = m_guest_fullgame;
		if( static_cast< std::size_t >( line.m_splits ) < run.m_applied )
			return true;

		if( !run.m_level )
			return false;

		if( line.m_splits != run.m_level_splits )
			return line.m_splits < run.m_level_splits;

		return line.m_ticks < run.m_level_ticks;
	}

	// replaces the level noted before.
	void Link::guest_take_level( const sync_line_t& line ) {
		guest_fullgame_t& run = m_guest_fullgame;
		run.m_level           = true;
		run.m_level_resume    = line.m_kind == sync_kind_t::fullgame_resume;
		run.m_level_applied   = false;
		run.m_level_splits    = line.m_splits;
		run.m_level_ticks     = line.m_ticks;
		run.m_level_tick      = line.m_tick;
		copy_text( run.m_level_map, line.m_map );
	}

	// gives the timer what came, in order.
	void Link::guest_fullgame_advance( ) {
		guest_fullgame_t& run   = m_guest_fullgame;
		fullgame::Timer&  timer = *m_sources.m_fullgame;
		if( !run.m_known )
			return;

		// the start.
		if( run.m_start && !run.m_start_applied ) {
			if( !timer.follow_start( run.m_category, run.m_start_tick, run.m_id ) )
				return;

			run.m_start_applied = true;
		}

		if( !run.m_start_applied )
			return;

		if( run.m_reconnected )
			timer.follow_reconnect( );

		// every split up to the first one missing.
		for( ; run.m_applied < run.m_splits.size( ); ++run.m_applied ) {
			const guest_split_t& split = run.m_splits[ run.m_applied ];
			if( !split.m_received )
				break;

			timer.follow_split( split.m_name, split.m_ticks );
		}

		// the level the run is in.
		if( run.m_level && !run.m_level_applied )
			guest_apply_level( );

		// the stop, once all its splits are in.
		const bool splits_done = run.m_applied >= static_cast< std::size_t >( run.m_stop_splits );
		if( run.m_stop && !run.m_stop_applied && splits_done ) {
			run.m_stop_applied = true;
			timer.follow_stop( run.m_stop_ticks, run.m_stop_finished,
			                   run.m_stop_finished ? "the coop host's finish" : "the coop host's reset" );
		}
	}

	// the latest level once the splits before it are in; an older one is over.
	void Link::guest_apply_level( ) {
		guest_fullgame_t& run    = m_guest_fullgame;
		fullgame::Timer&  timer  = *m_sources.m_fullgame;
		const auto        splits = static_cast< std::size_t >( run.m_level_splits );

		// its splits are still missing.
		if( splits > run.m_applied )
			return;

		// the run is past it already.
		run.m_level_applied = true;
		if( splits != run.m_applied )
			return;

		// the timer counts from it.
		if( run.m_level_resume )
			timer.follow_resume( run.m_level_ticks, run.m_level_tick, run.m_level_map );
		else
			timer.follow_level( run.m_level_ticks, run.m_level_tick, run.m_level_map );
	}

	void Link::fullgame_role_changed( ) {
		// the host is gone, or this player hosts now: a followed run gets no more lines, so it ends as a
		// reset.
		fullgame::Timer* timer = m_sources.m_fullgame;
		if( timer && timer->following( ) && timer->state( ) == timer::timer_state_t::running )
			timer->follow_stop( timer->ticks( ), false, "losing the coop host" );

		// at a map change the host's own client is off its server for a moment: its run goes on, and all of
		// it goes out again. a guest that has it already takes only what is new.
		const host_fullgame_t before   = m_host_fullgame;
		const bool            same_run = timer && before.m_attempt && timer->run_id( ) == before.m_id;
		const bool            goes_on  = same_run && timer->state( ) == timer::timer_state_t::running;
		m_host_fullgame                = { };
		m_host_fullgame.m_running      = before.m_running && goes_on;
		m_host_fullgame.m_start_tick   = before.m_start_tick;
		m_host_fullgame.m_id           = before.m_id;

		// a run that is over still owes the guest its end.
		if( same_run ) {
			m_host_fullgame.m_guest_follows = before.m_guest_follows;
			m_host_fullgame.m_end           = before.m_end;
			m_host_fullgame.m_waiting       = before.m_end.m_set;
		}

		// the host's run numbers keep counting up.
		m_host_fullgame.m_attempt = before.m_attempt;
		m_guest_fullgame          = { };
	}
}
