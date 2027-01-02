#include "chamber_run.h"

#include "boards/boards.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "recorded_partner/recorded_partner.h"
#include "run/timer.h"

#include <utility>

namespace p2sr::takeover {
	using ghost::demo_state_t;
	using recorded_partner::RecordedPartner;
	using recorded_partner::run_files_t;

	namespace {
		// another number when another run may be the one to play.
		std::uint32_t run_revision( const Client& client ) {
			const boards::Boards& boards = client.get< boards::Boards >( );

			return client.get< timer::Timer >( ).revision( ) + boards.revision( ) + boards.runs_revision( ) +
			       client.get< RecordedPartner >( ).runs_read( );
		}

		// the WR's demo. the ghost has a download of its own, which a map that isn't loaded leaves alone.
		demo_state_t record_demo( boards::Boards& boards, const char* map, run_files_t& files ) {
			char               file[ max_store_path ]{ };
			const demo_state_t state = ghost::demo_state( boards.partner_demo(
			    map, timer::comparison_t::world_record, robot_t::none, file, sizeof( file ), &files.m_ticks ) );

			files.m_path = file;

			return state;
		}

		// both robots' demos of the WR, the player's own first.
		demo_state_t both_demos( boards::Boards& boards, const char* map, std::int32_t slot, run_files_t& files ) {
			// both are asked for at once, so they download side by side.
			constexpr auto record = timer::comparison_t::world_record;
			char           paths[ 2 ][ max_store_path ]{ };

			const demo_state_t blue = ghost::demo_state(
			    boards.partner_demo( map, record, robot_t::blue, paths[ 0 ], sizeof( paths[ 0 ] ), &files.m_ticks ) );
			const demo_state_t orange = ghost::demo_state(
			    boards.partner_demo( map, record, robot_t::orange, paths[ 1 ], sizeof( paths[ 1 ] ), nullptr ) );

			files.m_path  = paths[ slot ];
			files.m_other = paths[ 1 - slot ];

			return blue == demo_state_t::ready ? orange : blue;
		}

		demo_state_t run_demo( const Client& client, const char* map, const robots_t& robots, run_files_t& files ) {
			boards::Boards& boards = client.get< boards::Boards >( );

			if( !cm::coop_map( map ) )
				return record_demo( boards, map, files );

			// the boards fetch one run's two demos at a time, and a partner still waits for its own.
			if( client.get< RecordedPartner >( ).fetching( ) )
				return demo_state_t::downloading;

			return both_demos( boards, map, robots.m_slot, files );
		}
	}

	bool ChamberRun::follow( const Client& client, const std::string& map, const robots_t& robots ) {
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
		const std::uint32_t revision = run_revision( client );
		const bool          same     = is( map, robots );

		if( same && revision == m_revision )
			return changed;

		// the same demo is another run on another map, or for the other robot.
		if( !same )
			m_path.clear( );

		m_map      = map;
		m_robots   = robots;
		m_revision = revision;

		return ask( client ) || changed;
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

	bool ChamberRun::ask( const Client& client ) {
		m_demo_state = demo_state_t::unknown;

		if( m_map.empty( ) )
			return none( not_a_chamber );

		run_file_t file{ };
		file.m_map               = m_map;
		file.m_robots            = m_robots;
		file.m_user_data         = client.user_data( );
		file.m_files.m_game_root = Client::game_root( );

		m_demo_state = run_demo( client, m_map.c_str( ), m_robots, file.m_files );

		switch( m_demo_state ) {
		case demo_state_t::ready:
			break;
		case demo_state_t::downloading:
			return none( "The run's demo is downloading: try again in a moment." );
		case demo_state_t::failed:
			return none( "The run's demo couldn't be downloaded." );
		case demo_state_t::no_demo:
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
