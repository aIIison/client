#include "replay_report.h"

#include "report.h"

namespace p2sr::recorded_partner {
	namespace {
		using doings_t = Replay::doings_t;

		// a state of one switch for each robot.
		void report_switch( Report& report, const char* name, bool blue, bool orange ) {
			report.state( name, blue || orange ? "on" : "off" );
			report.value( "blue", blue );
			report.value( "orange", orange );
		}
	}

	Replay::doings_t Replay::doings( ) const noexcept {
		doings_t doings{ };
		if( !started( ) )
			return doings;

		doings.m_timing    = m_exact ? "exact" : "adaptive";
		doings.m_undamaged = m_damage != 0;
		doings.m_recovers  = recovers( );
		doings.m_goes_back = m_recovery.m_redo_until >= whole_tick( );

		// only with the run's own data, and where the game lets itself be told.
		doings.m_carried  = m_sources.m_move && !m_demo.m_held.empty( );
		doings.m_released = m_sources.m_move && !m_demo.m_drops.empty( );
		doings.m_falling  = m_sources.m_move && !m_demo.m_falls.empty( );
		doings.m_outcomes = m_sources.m_run && !m_demo.m_outcomes.empty( );

		doings.m_keeps_clear = m_gives_way;
		doings.m_own_view    = m_own_view;

		return doings;
	}

	void report_replays( Report& report, const Replay* blue, const Replay* orange ) {
		const doings_t first  = blue ? blue->doings( ) : doings_t{ };
		const doings_t second = orange ? orange->doings( ) : doings_t{ };
		const bool     plays  = ( blue && blue->started( ) ) || ( orange && orange->started( ) );

		report.state( "recorded_partner_timing", plays ? "on" : "off" );
		report.value( "blue", first.m_timing );
		report.value( "orange", second.m_timing );

		report_switch( report, "replay_damage_protection", first.m_undamaged, second.m_undamaged );
		report_switch( report, "replay_outcome_correction", first.m_outcomes, second.m_outcomes );

		report_switch( report, "partner_recovery", first.m_recovers, second.m_recovers );
		report.value( "goes_back", first.m_goes_back || second.m_goes_back );

		// a run's robot stands where the run had it on each tick; these say what moves it, or turns it, besides.
		report_switch( report, "replay_player_correction", first.m_keeps_clear && blue, second.m_keeps_clear && orange );
		report.value( "blue_own_view", first.m_own_view );
		report.value( "orange_own_view", second.m_own_view );

		const bool carried  = first.m_carried || second.m_carried;
		const bool released = first.m_released || second.m_released;
		const bool falling  = first.m_falling || second.m_falling;

		report.state( "replay_object_paths", carried || released || falling ? "on" : "off" );
		report.value( "carried", carried );
		report.value( "released", released );
		report.value( "falling", falling );
	}
}
