#include "recorded_partner.h"

#include "console.h"
#include "text.h"
#include "coop/robot_switch.h"
#include "server/entities.h"

#include <cstring>

// the partner of a full run (partner_session/): its runs come from the session level by level, no challenge mode timer
// tells when a level's run starts, and at a level's end the game has its robot back.
namespace p2sr::recorded_partner {
	// -- the runs --

	bool RecordedPartner::begin_full_run( robot_t partner ) {
		if( !m_installed || !m_enabled || partner == robot_t::none )
			return false;

		stop( );
		m_session   = true;
		m_full.m_on = true;
		m_robot     = partner;
		m_replay.set_recovers( true );

		return true;
	}

	void RecordedPartner::expect_level( const char* map ) {
		if( !m_full.m_on || !map )
			return;

		drop( );
		copy_text( m_map, sizeof( m_map ), map );
		m_replay.set_slot( robot_slot( m_robot ) );
		hold_run_start( starts_later );
	}

	bool RecordedPartner::play( replay_demo_t& demo ) {
		if( !m_full.m_on || !armed( ) )
			return false;

		m_replay.use( demo, robot_slot( m_robot ) );
		if( !m_replay.ready( ) )
			return false;

		run_taken( );

		// it was read only after the level's start, or even after the run's.
		const std::int32_t started = m_full.m_start.tick( );
		if( m_full.m_level_tick >= 0 )
			begin_level( started >= 0 ? started : m_full.m_level_tick );

		return true;
	}

	void RecordedPartner::play_without( const char* why ) {
		if( !m_full.m_on )
			return;

		say( why );
		drop( );
		unname( );
	}

	// -- a level --

	// a restart has the same run again. its robot stays the game's until the level starts, never placed across the load.
	void RecordedPartner::run_loads( ) {
		m_replay.release( );
		m_full.m_over       = false;
		m_full.m_ended      = false;
		m_full.m_held       = false;
		m_full.m_died       = false;
		m_full.m_level_tick = -1;
		m_full.m_start      = { };
	}

	void RecordedPartner::run_level_started( const level_start_event_t& event ) {
		m_session_started   = true;
		m_full.m_over       = false;
		m_full.m_ended      = false;
		m_full.m_held       = false;
		m_full.m_died       = false;
		m_full.m_level_tick = event.m_tick;

		// the player keeps their robot, also in a level without a partner.
		if( m_robot == robot_t::blue )
			m_sources.m_run( m_sources.m_context, coop::switch_command );

		// an instant restart can come back to after the run's start.
		const std::int32_t started = m_full.m_start.tick( );

		if( run_ready( ) )
			begin_level( started >= 0 ? started : event.m_tick );
	}

	// each frame: false while its robot is the game's.
	bool RecordedPartner::follows_level( const game_state_t& state ) {
		const bool waits = m_sources.m_run_start_waits && m_sources.m_run_start_waits( m_sources.m_context );

		const std::int32_t wanted  = run_ready( ) ? m_replay.demo( ).m_run_start : -1;
		const std::int32_t started = m_full.m_start.sees( waits, state.m_tick, wanted );

		if( m_full.m_over ) {
			watch_robot( );
			return false;
		}

		if( !m_replay.started( ) )
			return false;

		// ours can start later than the run's did: the partner's clock follows ours.
		if( started >= 0 ) {
			m_replay.timer_started( started );
			m_run_origin = started;
		}

		return !held( state );
	}

	// one held alone picks its run up afterwards. both are held only by an exit, and that hold ends before the level does.
	bool RecordedPartner::held( const game_state_t& state ) {
		if( !m_sources.m_held )
			return false;

		const std::int32_t partner = robot_slot( m_robot );
		const bool         held    = m_sources.m_held( m_sources.m_context, partner );

		if( held && m_sources.m_held( m_sources.m_context, 1 - partner ) ) {
			let_go( "the game holds both robots", state.m_tick );
			return true;
		}

		if( held != m_full.m_held )
			console_detail( "[p2sr] recorded_partner: the game %s its robot at server tick %d\n",
			                held ? "holds" : "no longer holds", state.m_tick );

		m_full.m_held = held;

		return held;
	}

	// -- the level's end --

	void RecordedPartner::let_go( const char* why, std::int32_t tick ) {
		if( m_full.m_over || !m_replay.started( ) )
			return;

		m_full.m_over = true;
		m_replay.release( );
		console_detail( "[p2sr] recorded_partner: %s is over at server tick %d (%s): its robot has its controls and its "
		                "damage back until the next level\n",
		                m_map, tick, why );
	}

	void RecordedPartner::on_transition( const coop_level_transition_event_t& event ) {
		if( m_full.m_on )
			let_go( "the level changes", event.m_tick );
	}

	// the log shows whether an end that blows the robots up got the partner's too.
	void RecordedPartner::watch_robot( ) {
		if( m_full.m_died || !m_sources.m_field )
			return;

		std::int64_t life{ sdk::LIFE_ALIVE };
		m_sources.m_field( m_sources.m_context, robot_slot( m_robot ) + 1, "m_lifeState", life );

		if( life == sdk::LIFE_ALIVE )
			return;

		m_full.m_died = true;
		console_detail( "[p2sr] recorded_partner: its robot died after the level's end\n" );
	}

	// a savestate loaded across the level's end: its robot goes back to the partner, or to the game. false when the
	// partner had it then and has it now.
	bool RecordedPartner::load_run_clock( const clock_save_t& save, bool same_map ) {
		// a wait that the load ended is no start.
		m_full.m_start.loaded( );

		if( !same_map || !run_ready( ) )
			return true;

		if( !save.m_kept ) {
			let_go( "the savestate is from after its end", -1 );
			return true;
		}

		if( !m_full.m_over )
			return false;

		m_full.m_over = false;
		m_full.m_died = false;

		if( m_replay.resume( save ) )
			m_rewound = true;

		return true;
	}
}
