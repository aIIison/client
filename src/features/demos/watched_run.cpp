#include "watched_run.h"

#include "boards/board_runs.h"
#include "callback.h"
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

// finds out the run a played demo holds: its time from the demo index or the board, and its splits from the file.
namespace p2sr::demos {
	// -- which demos, and their times --

	std::string index_name( const char* path, const char* folder ) {
		const std::size_t length = folder ? std::strlen( folder ) : 0;

		if( !path || length == 0 || !starts_without_case( path, folder, length ) )
			return { };

		// the folder's name has to end there.
		if( path[ length ] != '/' && path[ length ] != '\\' )
			return { };

		std::string name{ path + length + 1 };
		std::replace( name.begin( ), name.end( ), '\\', '/' );

		return name;
	}

	bool challenge_mode_demo( const char* map, const std::string& index_name, bool board_run ) noexcept {
		if( !map || !find_cm_map( map ) )
			return false;

		return index_name.empty( ) ? board_run : index_name.find( '/' ) == std::string::npos;
	}

	timer::watched_run_t run_times( std::int32_t final_ticks, std::int32_t demo_ticks, bool reset ) noexcept {
		timer::watched_run_t run{ };
		run.m_ticks = no_time;

		if( reset )
			return run;

		// a demo ends with its run, so the run's time at its first tick is about the difference, until the read
		// places the run to the tick (a single player demo by its own timer).
		if( final_ticks != no_time && final_ticks > 0 ) {
			run.m_ticks  = final_ticks;
			run.m_offset = demo_ticks > 0 ? final_ticks - demo_ticks : 0;
		}
		else if( demo_ticks > 0 ) {
			run.m_ticks = demo_ticks;
		}

		return run;
	}

	// -- the splits a demo carries --

	namespace {
		// a split's fields after its timer: its index, the run's time, the segment and the name, which may hold
		// spaces.
		bool read_split( std::istringstream& fields, std::int32_t& ticks, std::string& name ) {
			std::int32_t index{ }, segment{ };

			if( !( fields >> index >> ticks >> segment ) )
				return false;

			return std::getline( fields >> std::ws, name ) && !name.empty( );
		}
	}

	std::size_t recorded_splits( const stamp::report_t& report, split_t* splits, std::size_t capacity ) {
		if( !splits || capacity == 0 )
			return 0;

		std::size_t count = 0;

		for( const stamp::entry_t& entry : report.m_entries ) {
			// "<event> <yyyy-mm-dd hh:mm:ss.mmm> UTC <fields>" (stamp::timer_text)
			const std::size_t utc = entry.m_value.find( " UTC " );

			if( entry.m_type != stamp::message_timer || utc == std::string::npos )
				continue;

			// a start's fields, and a split's, begin with the timer.
			std::istringstream fields{ entry.m_value.substr( utc + 5 ) };
			std::string        timer;

			if( !( fields >> timer ) || timer != "cm" )
				continue;

			// a new run (a restart in the same demo) begins the splits again.
			if( starts_with( entry.m_value, "start " ) ) {
				count = 0;
				continue;
			}

			std::int32_t ticks{ };
			std::string  name;

			if( !starts_with( entry.m_value, "split " ) || !read_split( fields, ticks, name ) || count >= capacity )
				continue;

			copy_text( splits[ count ].m_name, name );
			splits[ count ].m_ticks = ticks;
			++count;
		}

		return count;
	}

	// -- starting and stopping --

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

	// -- watching a demo --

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

		// a demo from outside the demo folder: its time and segments if the boards have it.
		std::int32_t final_ticks = no_time;

		m_segments.clear( );

		if( read && name.empty( ) && m_sources.m_board_run )
			final_ticks = m_sources.m_board_run( m_sources.m_context, path, m_segments );

		const bool board_run = final_ticks != no_time;

		// another demo plays: whatever was watched ends.
		if( !read || !challenge_mode_demo( header.m_map, name, board_run ) ) {
			m_sources.m_timer->stop_watching( );
			return false;
		}

		// one of the player's own demos: its attempt's time, from the index.
		const bool reset = !name.empty( ) && reset_demo( name.c_str( ) );

		if( !name.empty( ) && !reset && m_sources.m_store )
			final_ticks = indexed_time( header.m_map, name );

		// what the worker reads it with.
		const cm_map_t* chamber = find_cm_map( header.m_map );
		const bool      coop    = chamber && chamber->m_mode == cm_mode_t::coop;

		m_game_root = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_coop      = board_run && coop;

		// the time runs from the first frame the timer follows, start_tick into the demo; the splits follow once
		// read.
		m_shift = start_tick > 0 ? start_tick : 0;
		m_run   = run_times( final_ticks, header.m_ticks, reset );
		m_run.m_offset += m_shift;

		if( !m_sources.m_timer->watch( header.m_map, member_callback< &WatchedRun::poll >, this ) )
			return false;

		m_sources.m_timer->set_watched_run( m_run );

		m_path = path;
		m_map  = header.m_map;
		start_reading( );

		return true;
	}

	// the time the demo index has for one of the player's demos; no_time without one.
	std::int32_t WatchedRun::indexed_time( const char* map, const std::string& name ) const {
		std::vector< demo_t > found( 64 );
		std::size_t           count = m_sources.m_store->demos( map, found.data( ), found.size( ) );

		// a full list may not be all of them.
		while( count == found.size( ) ) {
			found.resize( found.size( ) * 2 );
			count = m_sources.m_store->demos( map, found.data( ), found.size( ) );
		}

		for( std::size_t index = 0; index < count; ++index ) {
			if( name == found[ index ].m_file && found[ index ].m_ticks > 0 )
				return found[ index ].m_ticks;
		}

		return no_time;
	}

	void WatchedRun::start_reading( ) {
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
	}

	// the timer asks on its own frames.
	bool WatchedRun::poll( timer::watched_run_t& run ) {
		if( !m_reading || !m_done.load( std::memory_order_acquire ) )
			return false;

		// it was read: the timer gets it, once.
		if( m_thread.joinable( ) )
			m_thread.join( );

		m_reading = false;
		run       = m_run;

		if( console_details( ) ) {
			char final_time[ 16 ];
			timer::format_time( run.m_ticks, final_time, sizeof( final_time ),
			                    m_sources.m_timer->interval_per_tick( ) );
			console_detail(
			    "[p2sr] demo: %s shows its run: %u splits, final %s, the run %d ticks in at the demo's start (%s)\n",
			    m_map.c_str( ), static_cast< unsigned >( run.m_split_count ), final_time,
			    static_cast< int >( run.m_offset ), m_status );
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

	// -- the worker --

	void WatchedRun::read( ) {
		found_t found;

		try {
			replay( found );
			take_recorded( found );

			if( m_coop )
				find_coop_start( );
		} catch( const std::exception& ) {
			found.m_count = 0;
		}

		// the splits count from the run's start, so many ticks into the demo: the time follows it from there.
		if( !m_coop && found.m_placed )
			m_run.m_offset = m_shift - found.m_start;

		m_run.m_splits      = m_splits.data( );
		m_run.m_split_count = found.m_count;
		m_done.store( true, std::memory_order_release );
	}

	// the splits from where the player was on each tick, through the chamber's split triggers. it also places the run
	// in the demo: by its own timer in single player, else by its time.
	void WatchedRun::replay( found_t& found ) {
		boards::demo_replay_t demo{ };
		demo.m_path        = m_path.c_str( );
		demo.m_user_data   = m_sources.m_user_data.c_str( );
		demo.m_map         = m_map.c_str( );
		demo.m_game_root   = m_game_root.empty( ) ? nullptr : m_game_root.c_str( );
		demo.m_final_ticks = m_run.m_ticks;
		demo.m_splits      = m_splits.data( );
		demo.m_capacity    = m_splits.size( );

		boards::replayed_run_t     run;
		const boards::run_status_t status = boards::replay_demo( demo, run );

		found.m_count  = run.m_count;
		found.m_start  = run.m_start;
		found.m_placed = status != boards::run_status_t::unreadable;

		if( status != boards::run_status_t::ready )
			found.m_count = 0;

		const char* plural = found.m_count == 1 ? "" : "s";
		const char* except = run.m_unjudged.empty( ) ? "" : "; can't judge ";
		std::snprintf( m_status, sizeof( m_status ), "%s: %u split%s from the demo%s%s", m_map.c_str( ),
		               static_cast< unsigned >( found.m_count ), plural, except, run.m_unjudged.c_str( ) );
	}

	// the splits somebody recorded are the run's own, whatever the split set: they win over the replay's. most
	// chambers' sets split on entities, which a replay from positions can't judge.
	void WatchedRun::take_recorded( found_t& found ) {
		std::array< split_t, max_store_splits > own{ };
		std::size_t                             count{ };

		// the client's own.
		stamp::report_t report;

		if( stamp::read_file( m_path, report ) )
			count = recorded_splits( report, own.data( ), own.size( ) );

		const bool stamped = count > 0;

		// else a board run's segments: the boards read them from the demo's SAR data as it was recorded, entity rules
		// too.
		if( !stamped && !m_segments.empty( ) ) {
			const boards::run_status_t status = boards::board_splits( m_sources.m_user_data.c_str( ), m_map.c_str( ),
			                                                          m_segments.data( ), m_segments.size( ),
			                                                          own.data( ), own.size( ), count );

			if( status != boards::run_status_t::ready )
				count = 0;
		}

		if( count == 0 )
			return;

		std::copy_n( own.begin( ), count, m_splits.begin( ) );
		found.m_count = count;

		const char* plural = count == 1 ? "" : "s";
		const char* source = stamped ? "client's stamps" : "board's segments";
		std::snprintf( m_status, sizeof( m_status ), "%s: %u split%s from the %s", m_map.c_str( ),
		               static_cast< unsigned >( count ), plural, source );
	}

	// a coop demo starts long before its run and ends with it, and the partner's has the same server ticks: they say
	// where the run started.
	void WatchedRun::find_coop_start( ) {
		std::vector< server_tick_t > ticks;
		read_server_ticks_file( m_path, ticks );

		if( !ticks.empty( ) )
			m_run.m_start_tick = ticks.back( ).m_server - m_run.m_ticks;
	}
}
