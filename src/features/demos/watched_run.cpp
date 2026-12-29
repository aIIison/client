#include "watched_run.h"

#include "boards/board_runs.h"
#include "boards/boards.h"
#include "callback.h"
#include "client.h"
#include "client/part_callbacks.h"
#include "cm_maps.h"
#include "console.h"
#include "demo_files/demo_positions.h"
#include "demos.h"
#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <string_view>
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

		return forward_slashes( path + length + 1 );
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
		else if( demo_ticks > 0 )
			run.m_ticks = demo_ticks;

		return run;
	}

	// -- the splits a demo carries --

	namespace {
		// a split's fields after its timer: its index, the run's time, the segment and the name, which may hold
		// spaces.
		bool read_split( std::string_view fields, std::int32_t& ticks, std::string& name ) {
			const std::string index{ next_word( fields ) };
			const std::string time{ next_word( fields ) };
			const std::string segment{ next_word( fields ) };

			std::int32_t ignored{ };
			if( !parse_whole( index.c_str( ), ignored ) || !parse_whole( time.c_str( ), ticks ) ||
			    !parse_whole( segment.c_str( ), ignored ) )
				return false;

			// the name is the rest.
			fields.remove_prefix( std::min( fields.find_first_not_of( ' ' ), fields.size( ) ) );
			name = fields;

			return !name.empty( );
		}
	}

	std::size_t recorded_splits( const stamp::report_t& report, split_t* splits, std::size_t capacity ) {
		if( !splits || capacity == 0 )
			return 0;

		std::size_t count = 0;

		for( const stamp::entry_t& entry : report.m_entries ) {
			// "<event> <yyyy-mm-dd hh:mm:ss.mmm> UTC <fields>" (stamp::timer_text).
			const std::size_t utc = entry.m_value.find( " UTC " );

			if( entry.m_type != stamp::message_timer || utc == std::string::npos )
				continue;

			// a start's fields, and a split's, begin with the timer.
			std::string_view fields{ entry.m_value };
			fields.remove_prefix( utc + 5 );

			if( next_word( fields ) != "cm" )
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

	WatchedRun::WatchedRun( ) : SelfAdding{ "watched_run", stage_t::timer } {
		needs< timer::Timer >( );
	}

	WatchedRun::~WatchedRun( ) {
		remove( );
	}

	// read from the file, never stored.
	void WatchedRun::install( ) {
		watched_run_sources_t sources{ };
		sources.m_context = &client( );

		// the timer that shows it, and the files it is read with.
		sources.m_timer     = &get< timer::Timer >( );
		sources.m_store     = &store( );
		sources.m_folder    = get< Demos >( ).folder( );
		sources.m_user_data = client( ).user_data( );
		sources.m_game_root = &Client::game_root;

		// a board run's time is the board's.
		sources.m_board_run = component_callback< &boards::Boards::watched_run >;

		install( sources );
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

		sdk::demoheader_t header{ };
		const std::string name = index_name( path, m_sources.m_folder.c_str( ) );
		const bool        read = read_header( path, header );

		// a demo from outside the demo folder: its time and segments if the boards have it.
		std::int32_t final_ticks = no_time;

		m_segments.clear( );

		if( read && name.empty( ) && m_sources.m_board_run )
			final_ticks = m_sources.m_board_run( m_sources.m_context, path, m_segments );

		const bool board_run = final_ticks != no_time;

		// one of the player's own demos: the index has the whole name of its map. the header has only the file's, and a
		// workshop map's file can be called like a chamber.
		const demo_t own   = indexed_demo( name );
		const bool   known = own.m_file[ 0 ] != '\0';

		// another demo plays: whatever was watched ends.
		if( !read || !challenge_mode_demo( known ? own.m_map : header.mapname, name, board_run ) ) {
			m_sources.m_timer->stop_watching( );
			return false;
		}

		// its attempt's time, from the index too.
		if( known )
			final_ticks = own.m_ticks;

		const bool reset = known && reset_demo( own );

		// what the worker reads it with.
		const cm_map_t* chamber = find_cm_map( header.mapname );
		const bool      coop    = chamber && chamber->m_mode == cm_mode_t::coop;

		m_game_root = m_sources.m_game_root ? m_sources.m_game_root( ) : std::string{ };
		m_coop      = board_run && coop;

		// the time runs from the first frame the timer follows, start_tick into the demo; the splits follow once
		// read.
		m_shift = start_tick > 0 ? start_tick : 0;
		m_run   = run_times( final_ticks, header.playback_ticks, reset );
		m_run.m_offset += m_shift;

		if( !m_sources.m_timer->watch( header.mapname, member_callback< &WatchedRun::poll >, this ) )
			return false;

		m_sources.m_timer->set_watched_run( m_run );

		m_path = path;
		m_map  = header.mapname;
		start_reading( );

		return true;
	}

	// what the demo index has for one of the player's demos; an empty one when it doesn't know the demo.
	demo_t WatchedRun::indexed_demo( const std::string& name ) const {
		if( name.empty( ) || !m_sources.m_store )
			return { };

		for( const demo_t& demo : stored_demos( *m_sources.m_store ) ) {
			if( name == demo.m_file )
				return demo;
		}

		return { };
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

	std::string WatchedRun::status( ) const {
		const bool        reading = m_reading && !m_done.load( std::memory_order_acquire );
		const char* const found   = m_status[ 0 ] ? m_status : "no demo watched";

		return std::string{ "watched demo's splits: " } + ( reading ? "reading the watched demo" : found );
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

		const std::string splits = display::count_text( found.m_count, "split", "splits" );
		const char*       except = run.m_unjudged.empty( ) ? "" : "; can't judge ";
		copy_text( m_status, m_map + ": " + splits + " from the demo" + except + run.m_unjudged );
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
			                                                          { m_segments.data( ), m_segments.size( ) },
			                                                          own.data( ), own.size( ), count );

			if( status != boards::run_status_t::ready )
				count = 0;
		}

		if( count == 0 )
			return;

		std::copy_n( own.begin( ), count, m_splits.begin( ) );
		found.m_count = count;

		const std::string splits = display::count_text( count, "split", "splits" );
		copy_text( m_status, m_map + ": " + splits + " from the " + ( stamped ? "client's stamps" : "board's segments" ) );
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
