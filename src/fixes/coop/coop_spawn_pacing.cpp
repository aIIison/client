#include "coop_spawn.h"

#include <cstdio>

// the coop spawn fix without the game: when the partner respawns, which commands run, and when to hold.
namespace p2sr {

	bool format_spawn_schedule( const spawn_schedule_t& schedule, char* buffer, std::size_t size ) noexcept {
		const int written = std::snprintf( buffer, size, "schedule %d %d", schedule.m_first_command,
		                                   schedule.m_start_tick );

		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	// -- the host, without the game --

	spawn_simulate_t paced_simulate( std::int32_t due, std::int32_t waiting ) noexcept {
		const std::int32_t run = due < waiting ? due : waiting;
		if( run == waiting )
			return { };

		if( run <= 0 )
			return { true, 0 };

		// PhysicsSimulate runs the oldest and keeps the newest simTicksThisFrame - 1 for the next tick.
		return { false, waiting - run + 1 };
	}

	void SpawnPacer::reset( ) noexcept {
		const bool followed = m_stop || pacing( );
		*this               = SpawnPacer{ };
		m_stop              = followed;
	}

	void SpawnPacer::stop( ) noexcept {
		if( m_phase == phase_t::none )
			return;

		m_phase = phase_t::none;
		m_stop  = true;
	}

	bool SpawnPacer::tick( std::int32_t tick, std::uint8_t life_state, std::int32_t& next_think ) noexcept {
		if( life_state == sdk::LIFE_ALIVE ) {
			m_held_think = 0;
			return false;
		}

		// dead: the think that respawns the partner waits for the server's clock instead of the partner's
		// own.
		m_drop_tick_base = 0;

		if( next_think > 0 )
			m_held_think = next_think;

		next_think = -1;

		// is it time?
		const std::int32_t due = tick + spawn_lead_ticks;
		if( !m_held_think || m_held_think > due )
			return false;

		m_held_think   = 0;
		m_think_tick   = due;
		m_respawn_tick = tick;

		return true;
	}

	void SpawnPacer::thought( std::uint8_t life_state, std::int32_t& next_think ) noexcept {
		// respawned: the drop's commands run on consecutive ticks from here.
		if( life_state == sdk::LIFE_ALIVE ) {
			m_drop_tick_base = m_think_tick;
			return;
		}

		// still dead.
		if( next_think > 0 ) {
			m_held_think = next_think;
			next_think   = -1;
		}
	}

	bool SpawnPacer::announce( std::int32_t tick, std::uint8_t life_state ) noexcept {
		// the start tick: pace the drop, or let go when the respawn didn't come.
		if( m_phase == phase_t::hold && tick >= m_schedule.m_start_tick ) {
			if( life_state == sdk::LIFE_ALIVE )
				m_phase = phase_t::run;
			else
				stop( );
		}

		// the drop is long over.
		if( m_phase == phase_t::run && tick >= m_schedule.m_start_tick + spawn_pace_ticks )
			m_phase = phase_t::none;

		// a new schedule needs a held think that will respawn the partner. every command they haven't run
		// yet waits for it.
		if( m_phase != phase_t::none || !m_held_think )
			return false;

		if( life_state != sdk::LIFE_RESPAWNABLE || m_last_command <= 0 )
			return false;

		// orange has to hear of it early enough.
		const std::int32_t start = m_held_think - spawn_lead_ticks;
		if( start - tick < spawn_announce_ticks )
			return false;

		m_schedule.m_first_command = m_last_command + 1;
		m_schedule.m_start_tick    = start;

		return true;
	}

	void SpawnPacer::sent( bool sent ) noexcept {
		if( !sent )
			return;

		m_phase = phase_t::hold;
		m_paced = 0;
	}

	spawn_simulate_t SpawnPacer::simulate( std::int32_t tick, std::int32_t waiting, bool simulating ) noexcept {
		if( m_phase == phase_t::none )
			return { };

		// paused, the game runs commands as they come, and the partner's too.
		if( !simulating ) {
			stop( );
			return { };
		}

		// before the start tick none may run, then one a tick.
		const std::int32_t due = m_phase == phase_t::hold ? 0 : tick - m_schedule.m_start_tick + 1 - m_paced;
		return paced_simulate( due, waiting );
	}

	bool SpawnPacer::command( bool simulating, std::int32_t& tick_base, bool& game_paused ) const noexcept {
		if( !m_drop_tick_base )
			return true;

		// paused, the game runs commands as they come, with no time passing: they'd use up ticks of the
		// drop without moving the partner.
		if( !simulating )
			return false;

		tick_base = m_drop_tick_base;

		// commands that came during a pause set this, and then this one would run with no time either.
		game_paused = false;
		return true;
	}

	bool SpawnPacer::ran( std::int32_t tick, std::int32_t command_number, bool grounded,
	                      std::int32_t tick_base ) noexcept {
		m_last_command = command_number;

		if( m_phase == phase_t::run )
			++m_paced;

		if( !m_drop_tick_base )
			return false;

		// until the partner lands, the drop's clock carries on from the command that ran.
		if( !grounded ) {
			m_drop_tick_base = tick_base;
			return false;
		}

		// landed.
		m_drop_tick_base = 0;
		m_drop_ticks     = tick - m_respawn_tick;

		return true;
	}

	bool SpawnPacer::take_stop( ) noexcept {
		const bool stop = m_stop;
		m_stop          = false;

		return stop;
	}

	// -- the hold, without the game --

	spawn_hold_step_t spawn_hold_step( bool waiting, float latency, bool paused, bool holding, std::int32_t noticed,
	                                   float seconds ) noexcept {
		// holding: until orange has its update, or for too long. a player may unpause too.
		if( holding ) {
			if( !paused )
				return spawn_hold_step_t::release;

			return !waiting || seconds >= spawn_hold_seconds ? spawn_hold_step_t::resume : spawn_hold_step_t::none;
		}

		// announced: hold a few frames later, unless it isn't needed any more.
		if( noticed >= 0 ) {
			if( !waiting || paused )
				return spawn_hold_step_t::release;

			return noticed >= spawn_hold_notice_frames ? spawn_hold_step_t::hold : spawn_hold_step_t::none;
		}

		// neither: is one needed?
		return waiting && !paused && latency > spawn_hold_latency ? spawn_hold_step_t::notice : spawn_hold_step_t::none;
	}

	// -- orange's client, without the game --

	std::int32_t scheduled_command( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept {
		const std::int32_t paced = server_tick < schedule.m_start_tick ? 0 : server_tick - schedule.m_start_tick + 1;
		return schedule.m_first_command - 1 + paced;
	}

	bool schedule_over( const spawn_schedule_t& schedule, std::int32_t server_tick ) noexcept {
		return server_tick >= schedule.m_start_tick + spawn_pace_ticks;
	}

	bool correct_acknowledged( const spawn_schedule_t& schedule, std::int32_t server_tick, std::int32_t last_ack,
	                           std::int32_t& ack ) noexcept {
		if( schedule_over( schedule, server_tick ) )
			return false;

		// commands that came late run as soon as they come. then the host has run them all, and the
		// acknowledgement is right.
		std::int32_t ran = scheduled_command( schedule, server_tick );
		if( ran >= ack )
			return false;

		// it can't go back behind the snapshot before.
		if( ran < last_ack )
			ran = last_ack;

		if( ran == ack )
			return false;

		ack = ran;
		return true;
	}

}
