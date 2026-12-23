#include "watched_run.h"

#include "boards/board_runs.h"
#include "cm_maps.h"
#include "console.h"
#include "demo_files/demo_positions.h"
#include "demos.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <sstream>
#include <system_error>
#include <vector>

namespace p2sr::demos {
	std::string index_name( const char* path, const char* folder ) {
		const std::size_t length = folder ? std::strlen( folder ) : 0;

		if( !path || length == 0 || !starts_without_case( path, folder, length ) ||
		    ( path[ length ] != '/' && path[ length ] != '\\' ) )
			return { };

		std::string name{ path + length + 1 };
		std::replace( name.begin( ), name.end( ), '\\', '/' );

		return name;
	}

	bool challenge_mode_demo( const char* map, const std::string& index_name, bool board_run ) noexcept {
		return map && find_cm_map( map ) &&
		       ( index_name.empty( ) ? board_run : index_name.find( '/' ) == std::string::npos );
	}

	timer::watched_run_t run_times( std::int32_t final_ticks, std::int32_t demo_ticks, bool reset ) noexcept {
		timer::watched_run_t run{ 0, no_time, nullptr, 0 };

		if( reset )
			return run;

		if( final_ticks != no_time && final_ticks > 0 ) {
			run.m_ticks  = final_ticks;
			run.m_offset = demo_ticks > 0 ? final_ticks - demo_ticks : 0;
		} else if( demo_ticks > 0 ) {
			run.m_ticks = demo_ticks;
		}

		return run;
	}

	std::size_t recorded_splits( const stamp::report_t& report, split_t* splits, std::size_t capacity ) {
		if( !splits || capacity == 0 )
			return 0;

		// "<event> <yyyy-mm-dd hh:mm:ss.mmm> UTC <fields>" (stamp::timer_text):
		// a start's fields begin with the timer, a split's are the timer, its
		// index, the run's time, the segment and the name, which may hold spaces.
		std::size_t count = 0;

		for( const stamp::entry_t& entry : report.m_entries ) {
			const std::size_t utc = entry.m_value.find( " UTC " );

			if( entry.m_type != stamp::message_timer || utc == std::string::npos )
				continue;

			std::istringstream fields{ entry.m_value.substr( utc + 5 ) };
			std::string        timer, name;

			std::int32_t index{ }, ticks{ }, segment{ };

			if( !( fields >> timer ) || timer != "cm" )
				continue;

			// a new run (a restart in the same demo) begins the splits again.
			if( starts_with( entry.m_value, "start " ) )
				count = 0;
			else if( starts_with( entry.m_value, "split " ) && fields >> index >> ticks >> segment &&
			         std::getline( fields >> std::ws, name ) && !name.empty( ) && count < capacity ) {
				copy_text( splits[ count ].m_name, name );
				splits[ count ].m_ticks = ticks;
				++count;
			}
		}

		return count;
	}

	WatchedRun::~WatchedRun( ) {
		remove( );
	}

	bool WatchedRun::install( const watched_run_sources_t& sources ) {
		remove( );

		if( !sources.m_timer )
			return false;

		m_sources = sources;

		return true;
	}

	void WatchedRun::remove( ) {
		if( m_thread.joinable( ) )
			m_thread.join( );

		m_reading = false;

		// the timer mustn't ask a reader that is gone.
		if( m_sources.m_timer )
			m_sources.m_timer->stop_watching( );

		m_sources = { };
	}

	bool WatchedRun::watch( const char* path, std::int32_t start_tick ) {
		if( !m_sources.m_timer || !path )
			return false;

		// a read still running was the last demo's.
		if( m_thread.joinable( ) )
			m_thread.join( );

		m_reading = false;

		demo_header_t     header{ };
		const std::string name = index_name( path, m_sources.m_folder.c_str( ) );
		const bool        read = read_header( path, header );
		// a demo from outside the demo folder: its time and segments if the
		// boards have it.
		std::int32_t final_ticks = no_time;

		m_segments.clear( );

		if( read && name.empty( ) && m_sources.m_board_run )
			final_ticks = m_sources.m_board_run( m_sources.m_context, path, m_segments );

		// another demo plays: whatever was watched ends.
		if( !read || !challenge_mode_demo( header.m_map, name, final_ticks != no_time ) ) {
			m_sources.m_timer->stop_watching( );
			return false;
		}

		// one of the player's own demos: its attempt's time, from the index.
		const bool reset = !name.empty( ) && reset_demo( name.c_str( ) );

		if( !name.empty( ) && !reset && m_sources.m_store ) {
			std::vector< demo_t > found( 64 );
			std::size_t           count = m_sources.m_store->demos( header.m_map, found.data( ), found.size( ) );

			while( count == found.size( ) ) {
				found.resize( found.size( ) * 2 );
				count = m_sources.m_store->demos( header.m_map, found.data( ), found.size( ) );
			}

			for( std::size_t index = 0; index < count && final_ticks == no_time; ++index ) {
				if( name == found[ index ].m_file && found[ index ].m_ticks > 0 )
					final_ticks = found[ index ].m_ticks;
			}
		}

		const cm_map_t* chamber = find_cm_map( header.m_map );
		m_game_root             = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_coop = name.empty( ) && final_ticks != no_time && chamber && chamber->m_mode == cm_mode_t::coop;

		// the time runs from the first frame the timer follows, start_tick
		// into the demo; the splits follow once read.
		m_shift = start_tick > 0 ? start_tick : 0;
		m_run   = run_times( final_ticks, header.m_ticks, reset );
		m_run.m_offset += m_shift;

		if( !m_sources.m_timer->watch( header.m_map, &poll, this ) )
			return false;

		m_sources.m_timer->set_watched_run( m_run );

		m_path = path;
		m_map  = header.m_map;
		m_done.store( false, std::memory_order_relaxed );
		try {
			m_thread  = std::thread( &WatchedRun::read, this );
			m_reading = true;
		} catch( const std::system_error& ) {
			// no thread: the run shows without its splits.
			m_run.m_splits      = nullptr;
			m_run.m_split_count = 0;
			m_done.store( true, std::memory_order_release );
			m_reading = true;
		}

		return true;
	}

	void WatchedRun::read( ) {
		std::size_t  count = 0;
		std::int32_t start{ };
		bool         placed{ };

		try {
			// the replay places the run in the demo: by its own timer in single
			// player, else by its time.
			std::vector< timer::path_point_t > path;
			std::string                        unjudged;
			const boards::run_status_t         status =
			    boards::replay_demo( m_path.c_str( ), m_sources.m_user_data.c_str( ), m_map.c_str( ), m_run.m_ticks,
			                         m_splits.data( ), m_splits.size( ), count, path, &start,
			                         m_game_root.empty( ) ? nullptr : m_game_root.c_str( ), &unjudged );
			placed = status != boards::run_status_t::unreadable;
			if( status != boards::run_status_t::ready )
				count = 0;
			std::snprintf( m_status, sizeof( m_status ), "%s: %u split%s from the demo%s%s", m_map.c_str( ),
			               static_cast< unsigned >( count ), count == 1 ? "" : "s",
			               unjudged.empty( ) ? "" : "; can't judge ", unjudged.c_str( ) );

			// the splits the client recorded are the run's own, whatever the
			// split set: they win over the replay's. a board run's segments
			// come next: the boards read them from the demo's SAR data as it
			// was recorded, entity rules too.
			std::array< split_t, max_store_splits > own{ };
			stamp::report_t                         report;
			std::size_t found = stamp::read_file( m_path, report ) ? recorded_splits( report, own.data( ), own.size( ) )
			                                                       : 0;
			const bool  stamped = found > 0;
			if( !stamped && !m_segments.empty( ) &&
			    boards::board_splits( m_sources.m_user_data.c_str( ), m_map.c_str( ), m_segments.data( ),
			                          m_segments.size( ), own.data( ), own.size( ),
			                          found ) != boards::run_status_t::ready )
				found = 0;
			if( found > 0 ) {
				std::copy_n( own.begin( ), found, m_splits.begin( ) );
				count = found;
				std::snprintf( m_status, sizeof( m_status ), "%s: %u split%s from the %s", m_map.c_str( ),
				               static_cast< unsigned >( found ), found == 1 ? "" : "s",
				               stamped ? "client's stamps" : "board's segments" );
			}

			// a coop demo starts long before its run and ends with it, and the
			// partner's has the same server ticks: they say where the run started.
			if( m_coop ) {
				std::vector< server_tick_t > ticks;
				read_server_ticks_file( m_path, ticks );
				if( !ticks.empty( ) )
					m_run.m_start_tick = ticks.back( ).m_server - m_run.m_ticks;
			}
		} catch( const std::exception& ) {
			count = 0;
		}

		// the splits count from the run's start, start ticks into the demo:
		// the time follows it from there.
		if( !m_coop && placed )
			m_run.m_offset = m_shift - start;

		m_run.m_splits      = m_splits.data( );
		m_run.m_split_count = count;
		m_done.store( true, std::memory_order_release );
	}

	bool WatchedRun::poll( void* context, timer::watched_run_t& run ) {
		auto* watched = static_cast< WatchedRun* >( context );

		if( !watched->m_reading || !watched->m_done.load( std::memory_order_acquire ) )
			return false;

		if( watched->m_thread.joinable( ) )
			watched->m_thread.join( );

		watched->m_reading = false;
		run                = watched->m_run;

		if( console_details( ) ) {
			char final_time[ 16 ];
			timer::format_time( run.m_ticks, final_time, sizeof( final_time ),
			                    watched->m_sources.m_timer->interval_per_tick( ) );
			console_detail(
			    "[p2sr] demo: %s shows its run: %u splits, final %s, the run %d ticks in at the demo's start (%s)\n",
			    watched->m_map.c_str( ), static_cast< unsigned >( run.m_split_count ), final_time,
			    static_cast< int >( run.m_offset ), watched->m_status );
		}

		return true;
	}

	void WatchedRun::flush( ) {
		if( m_thread.joinable( ) )
			m_thread.join( );
	}

	void WatchedRun::status( char* line, std::size_t size ) const {
		if( !line || size == 0 )
			return;

		if( m_reading && !m_done.load( std::memory_order_acquire ) )
			copy_text( line, size, "reading the watched demo" );
		else
			copy_text( line, size, m_status );
	}
}
