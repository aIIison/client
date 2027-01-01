#include "chamber_run.h"

#include "takeover.h"

#include <utility>

namespace p2sr::takeover {
	bool ChamberRun::follow( const std::string& map, const robots_t& robots ) {
		bool changed{ };

		if( m_loader.done( ) ) {
			m_problem = m_loader.take( m_run );
			changed   = true;

			if( m_problem )
				none( m_problem );
		}

		if( m_loader.busy( ) )
			return changed;

		// is it the run asked for last?
		const std::uint32_t revision = m_sources->m_run_revision( m_sources->m_replay.m_context );
		const bool          same     = is( map, robots );

		if( same && revision == m_revision )
			return changed;

		// the same demo is another run on another map, or for the other robot.
		if( !same )
			m_path.clear( );

		m_map      = map;
		m_robots   = robots;
		m_revision = revision;

		return ask( ) || changed;
	}

	void ChamberRun::clear( ) {
		m_map.clear( );
		none( not_a_chamber );
	}

	void ChamberRun::give( recorded_partner::Replay& own, recorded_partner::Replay& other ) {
		own.use( m_run.m_demo, m_robots.m_slot );

		if( m_robots.m_both )
			other.use( m_run.m_other, 1 - m_robots.m_slot );
	}

	bool ChamberRun::ask( ) {
		m_demo_state = ghost::demo_state_t::unknown;

		if( m_map.empty( ) )
			return none( not_a_chamber );

		run_file_t file{ };
		file.m_map               = m_map;
		file.m_robots            = m_robots;
		file.m_user_data         = m_sources->m_user_data;
		file.m_files.m_game_root = m_sources->m_game_root( );

		m_demo_state = m_sources->m_run_demo( m_sources->m_replay.m_context, m_map.c_str( ), m_robots, file.m_files );

		switch( m_demo_state ) {
		case ghost::demo_state_t::ready:
			break;
		case ghost::demo_state_t::downloading:
			return none( "The run's demo is downloading: try again in a moment." );
		case ghost::demo_state_t::failed:
			return none( "The run's demo couldn't be downloaded." );
		case ghost::demo_state_t::no_demo:
			return none( m_robots.m_both ? "The world record doesn't have both robots' demos." : "The world record has no demo." );
		default:
			return none( "There is no run to take over from yet: the boards haven't given this chamber's world record." );
		}

		// the same demo is read once.
		if( file.m_files.m_path == m_path && !m_problem )
			return false;

		const std::string path = file.m_files.m_path;
		const bool        read = m_loader.start( std::move( file ) );

		none( read ? "The run's demo is being read." : "The run's demo can't be read." );
		m_path = path;
		return true;
	}

	bool ChamberRun::none( const char* why ) {
		m_problem = why;
		m_path.clear( );
		m_run = { };
		return true;
	}
}
