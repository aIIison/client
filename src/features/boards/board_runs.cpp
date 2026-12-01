#include "board_runs.h"

#include "boards.h"
#include "cm_maps.h"
#include "demos/demo_positions.h"
#include "text.h"
#include "ticks.h"
#include "timer/timer.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <new>
#include <system_error>
#include <vector>

namespace p2sr::boards {
	void format_run_status( run_status_t status, std::size_t split_count, char* buffer, std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return;

		switch( status ) {
		case run_status_t::ready:
			std::snprintf( buffer, size, split_count == 1 ? "%u split from the run's demo" : "%u splits from the run's demo", static_cast< unsigned >( split_count ) );
			return;
		case run_status_t::downloading:
			copy_text( buffer, size, "Downloading the run's demo" );
			return;
		case run_status_t::reading:
			copy_text( buffer, size, "Working out the run's splits from its demo" );
			return;
		case run_status_t::no_demo:
			copy_text( buffer, size, "Final time only: the board has no demo of this run" );
			return;
		case run_status_t::offline:
			copy_text( buffer, size, "Final time only: the demo couldn't be downloaded, the boards are offline" );
			return;
		case run_status_t::download_failed:
			copy_text( buffer, size, "Final time only: the board didn't send the run's demo" );
			return;
		case run_status_t::unreadable:
			copy_text( buffer, size, "Final time only: the run's demo couldn't be read" );
			return;
		case run_status_t::no_triggers:
			copy_text( buffer, size, "Final time only: this chamber has no split triggers" );
			return;
		case run_status_t::not_replayable:
			copy_text( buffer, size, "Final time only: this chamber's split triggers can't be replayed from a demo" );
			return;
		default:
			copy_text( buffer, size, "Loading the run's splits" );
			return;
		}
	}

	// ---- the cache ------------------------------------------------------------

	const cached_run_t* RunCache::find( const run_key_t& key ) const noexcept {
		for( const cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) )
				return &run;
		}

		return nullptr;
	}

	cached_run_t& RunCache::take( const run_key_t& key ) noexcept {
		cached_run_t* oldest = &m_runs[ 0 ];
		for( cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) ) {
				run.m_used = ++m_clock;
				return run;
			}
			if( run.m_used < oldest->m_used )
				oldest = &run;
		}

		oldest->m_key    = key;
		oldest->m_status = run_status_t::unknown;
		oldest->m_count  = 0;
		oldest->m_used   = ++m_clock;
		return *oldest;
	}

	void RunCache::forget( const run_key_t& key ) noexcept {
		for( cached_run_t& run : m_runs ) {
			if( run.m_used != 0 && same_run( run.m_key, key ) )
				run.m_used = 0;
		}
	}

	void RunCache::clear( ) noexcept {
		for( cached_run_t& run : m_runs )
			run.m_used = 0;
	}

	// ---- reading a demo -------------------------------------------------------

	run_status_t replay_demo( const char* path, const char* user_data, const char* map, split_t* splits, std::size_t capacity, std::size_t& count ) {
		count = 0;
		if( !path || !user_data || !map || !splits )
			return run_status_t::unreadable;

		triggers::trigger_set_t set;
		std::string             error;
		if( !triggers::load_for_map( user_data, map, set, error ) )
			return run_status_t::no_triggers;

		std::vector< demos::demo_position_t > positions;
		if( !demos::read_positions_file( path, positions ) || positions.empty( ) )
			return run_status_t::unreadable;

		// the demo holds the eye; the triggers match the feet.
		std::vector< triggers::replay_point_t > points( positions.size( ) );
		for( std::size_t index = 0; index < positions.size( ); ++index ) {
			points[ index ].m_tick         = positions[ index ].m_tick;
			points[ index ].m_position     = positions[ index ].m_eye;
			points[ index ].m_position.m_z = positions[ index ].m_eye.m_z - demos::standing_eye_height;
		}

		count = triggers::replay_splits( set, timer::cm_category, points.data( ), points.size( ), splits, capacity );
		return count > 0 ? run_status_t::ready : run_status_t::not_replayable;
	}

	// ---- the worker -----------------------------------------------------------

	RunReader::~RunReader( ) {
		stop( );
	}

	bool RunReader::start( const char* user_data ) {
		stop( );
		if( !user_data || !user_data[ 0 ] )
			return false;

		m_user_data = user_data;
		return true;
	}

	void RunReader::stop( ) {
		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}
		m_wake.notify_all( );
		if( m_worker.joinable( ) )
			m_worker.join( );

		for( job_t& job : m_jobs ) {
			job.m_state = slot_t::free;
			job.m_path.clear( );
		}
		m_pending = 0;
		m_user_data.clear( );
	}

	bool RunReader::read( const run_key_t& key, std::string& path ) {
		if( m_user_data.empty( ) )
			return false;

		// the thread starts with the first demo, so a client that never
		// compares against a board run has none.
		if( !m_worker.joinable( ) ) {
			m_stop = false;
			try {
				m_worker = std::thread( [ this ] {
					work( );
				} );
			} catch( const std::system_error& ) {
				return false;
			}
		}

		{
			const std::lock_guard lock{ m_mutex };
			job_t*                free = nullptr;
			for( job_t& job : m_jobs ) {
				if( job.m_state == slot_t::free ) {
					free = &job;
					break;
				}
			}
			if( !free )
				return false;

			free->m_key = key;
			free->m_path.swap( path );
			free->m_state = slot_t::queued;
			free->m_order = ++m_order;
		}
		++m_pending;
		m_wake.notify_one( );
		return true;
	}

	bool RunReader::take( RunCache& cache ) {
		if( m_pending == 0 )
			return false;

		std::unique_lock lock{ m_mutex, std::try_to_lock };
		if( !lock.owns_lock( ) )
			return false;

		job_t* done = nullptr;
		for( job_t& job : m_jobs ) {
			if( job.m_state == slot_t::done && ( !done || job.m_order < done->m_order ) )
				done = &job;
		}
		if( !done )
			return false;

		cached_run_t& run = cache.take( done->m_key );
		run.m_status      = done->m_status;
		run.m_count       = done->m_count;
		for( std::size_t index = 0; index < done->m_count; ++index )
			run.m_splits[ index ] = done->m_splits[ index ];
		done->m_state = slot_t::free;
		done->m_path.clear( );
		--m_pending;
		return true;
	}

	// ---- the boards' board runs ------------------------------------------------

	namespace {
		// a board entry's run: the demo Watch would play of it, or none.
		run_key_t entry_key( std::size_t index, const leaderboard::board_entry_t& entry, leaderboard::source_t source ) noexcept {
			const leaderboard::runner_t* runner = demo_runner( entry );
			return { static_cast< std::int32_t >( index ), runner ? demo_id( *runner, source ) : 0, source };
		}

		// runs without a demo share their key, so their row tells them apart.
		bool same_row( const run_key_t& key, const board_row_t& row, const run_key_t& other, const board_row_t& other_row ) noexcept {
			return same_run( key, other ) && ( key.m_demo != 0 || ( std::strcmp( row.m_name, other_row.m_name ) == 0 && std::strcmp( row.m_time, other_row.m_time ) == 0 ) );
		}
	}

	bool Boards::compared_run( std::size_t index, timer::comparison_t comparison, run_key_t& key, board_row_t& row, std::int32_t& ticks ) {
		const map_board_t& board = m_boards[ index ];
		if( comparison == timer::comparison_t::world_record ) {
			if( !board.m_known || board.m_entries.empty( ) )
				return false;

			const leaderboard::board_entry_t& first = board.m_entries.front( );
			key                                     = entry_key( index, first, board.m_source );
			row                                     = entry_row( first, 0 );
			ticks                                   = ticks_from_centiseconds( first.m_score, default_interval_per_tick );
			return true;
		}

		const chosen_run_t& chosen = m_chosen[ index ];
		if( comparison != timer::comparison_t::board_run || !chosen.m_set )
			return false;

		key   = chosen.m_key;
		row   = chosen.m_row;
		ticks = chosen.m_ticks;
		return true;
	}

	// a run's splits as far as they got; the first ask starts on them.
	const cached_run_t* Boards::known_run( const run_key_t& key ) {
		if( !m_runs.find( key ) )
			fetch_run( key );

		return m_runs.find( key );
	}

	// one run demo downloads at a time: a newer pick replaces one still out.
	void Boards::fetch_run( const run_key_t& key ) {
		cached_run_t& run = m_runs.take( key );
		if( run.m_status != run_status_t::unknown )
			return;

		++m_revision;
		Leaderboard* source = m_sources.m_leaderboard;
		if( key.m_demo == 0 ) {
			run.m_status = run_status_t::no_demo;
			return;
		}
		if( !source || !m_sources.m_user_data ) {
			run.m_status = run_status_t::download_failed;
			return;
		}

		if( m_run_download != invalid_board_request ) {
			source->cancel( m_run_download );
			m_runs.forget( m_run_download_key );
		}
		// taken again: forgetting the replaced run may have freed this entry.
		m_run_download              = source->request_demo( key.m_demo, key.m_source );
		m_run_download_key          = key;
		m_runs.take( key ).m_status = m_run_download != invalid_board_request ? run_status_t::downloading : run_status_t::download_failed;
	}

	void Boards::finish_run_download( board_result_t& result ) {
		m_run_download = invalid_board_request;
		if( result.m_status == board_status_t::cancelled )
			return;

		++m_revision;
		cached_run_t& run = m_runs.take( m_run_download_key );
		if( result.m_status != board_status_t::ok || result.m_demo_path.empty( ) )
			run.m_status = result.m_status == board_status_t::offline ? run_status_t::offline : run_status_t::download_failed;
		else
			run.m_status = m_reader.read( m_run_download_key, result.m_demo_path ) ? run_status_t::reading : run_status_t::unreadable;
	}

	bool Boards::compare( const char* map, std::int32_t row ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( board && !board->m_known )
			ask( static_cast< std::size_t >( board - m_boards.data( ) ), false );
		if( !board || !board->m_known || row < 0 )
			return false;

		std::array< board_row_t, max_panel_rows > rows{ };
		const std::size_t                         count = build_rows( board->m_entries.data( ), board->m_entries.size( ), m_profile, rows.data( ), rows.size( ) );
		if( static_cast< std::size_t >( row ) >= count )
			return false;

		const std::size_t                 index  = static_cast< std::size_t >( board - m_boards.data( ) );
		const board_row_t&                picked = rows[ static_cast< std::size_t >( row ) ];
		const leaderboard::board_entry_t& entry  = board->m_entries[ static_cast< std::size_t >( picked.m_entry ) ];
		chosen_run_t&                     chosen = m_chosen[ index ];
		chosen.m_key                             = entry_key( index, entry, board->m_source );
		chosen.m_row                             = picked;
		chosen.m_ticks                           = ticks_from_centiseconds( entry.m_score, default_interval_per_tick );
		chosen.m_set                             = true;

		// a download that failed is tried again when the run is picked again.
		const cached_run_t* known = m_runs.find( chosen.m_key );
		if( known && ( known->m_status == run_status_t::offline || known->m_status == run_status_t::download_failed ) )
			m_runs.forget( chosen.m_key );
		fetch_run( chosen.m_key );
		++m_revision;
		return true;
	}

	std::size_t Boards::board_run( const char* map, timer::comparison_t comparison, std::int32_t& ticks, split_t* splits, std::size_t capacity ) {
		ticks              = no_time;
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board )
			return 0;

		const std::size_t index = static_cast< std::size_t >( board - m_boards.data( ) );
		run_key_t         key{ };
		board_row_t       row{ };
		if( !compared_run( index, comparison, key, row, ticks ) ) {
			// the WR's board isn't known yet: ask, so the next attempt has it.
			if( comparison == timer::comparison_t::world_record )
				ask( index, false );
			return 0;
		}

		const cached_run_t* run = known_run( key );
		if( !run || run->m_status != run_status_t::ready || !splits )
			return 0;

		const std::size_t count = run->m_count < capacity ? run->m_count : capacity;
		for( std::size_t split = 0; split < count; ++split )
			splits[ split ] = run->m_splits[ split ];
		return count;
	}

	bool Boards::board_run_status( const char* map, timer::comparison_t comparison, char* line, std::size_t size ) {
		map_board_t* board = m_enabled ? find_board( map ) : nullptr;
		if( !board || !line || size == 0 )
			return false;

		run_key_t    key{ };
		board_row_t  row{ };
		std::int32_t ticks{ };
		if( !compared_run( static_cast< std::size_t >( board - m_boards.data( ) ), comparison, key, row, ticks ) )
			return false;

		const cached_run_t* run = known_run( key );
		char                note[ 96 ];
		format_run_status( run ? run->m_status : run_status_t::unknown, run ? run->m_count : 0, note, sizeof( note ) );
		std::snprintf( line, size, "%s %s (#%s): %s", row.m_name, row.m_time, row.m_rank, note );
		for( std::size_t split = 0; run && run->m_status == run_status_t::ready && split < run->m_count; ++split ) {
			char       time[ 16 ];
			const auto used = std::strlen( line );
			timer::format_time( run->m_splits[ split ].m_ticks, time, sizeof( time ) );
			std::snprintf( line + used, size - used, "%s%s %s", split == 0 ? "; " : ", ", run->m_splits[ split ].m_name, time );
		}

		return true;
	}

	// the panel's compare line, and the compared row.
	void Boards::compare_panel( std::size_t index, timer::comparison_t comparison, board_panel_t& panel ) {
		// not comparing against a board run: what Compare does.
		run_key_t    key{ };
		board_row_t  row{ };
		std::int32_t ticks{ };
		if( !compared_run( index, comparison, key, row, ticks ) ) {
			copy_text( panel.m_compare, "Compare against this run: your splits measure against it" );
			copy_text( panel.m_compare_note, "Its splits come from its demo" );
			return;
		}

		const cached_run_t* run = known_run( key );
		panel.m_comparing       = true;
		std::snprintf( panel.m_compare, sizeof( panel.m_compare ), "Your splits compare against %s \xC2\xB7 %s (#%s)", row.m_name, row.m_time, row.m_rank );
		format_run_status( run ? run->m_status : run_status_t::unknown, run ? run->m_count : 0, panel.m_compare_note, sizeof( panel.m_compare_note ) );

		const map_board_t& board = m_boards[ index ];
		for( std::size_t shown = 0; shown < panel.m_count; ++shown ) {
			board_row_t&      candidate = panel.m_rows[ shown ];
			const std::size_t entry     = static_cast< std::size_t >( candidate.m_entry );
			if( entry < board.m_entries.size( ) )
				candidate.m_compared = same_row( key, row, entry_key( index, board.m_entries[ entry ], board.m_source ), candidate );
		}
	}

	// one demo at a time, oldest first; the queue's lock is never held
	// while a file is read.
	void RunReader::work( ) {
		for( ;; ) {
			job_t* job = nullptr;
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] {
					if( m_stop )
						return true;
					for( const job_t& queued : m_jobs ) {
						if( queued.m_state == slot_t::queued )
							return true;
					}
					return false;
				} );
				if( m_stop )
					return;

				for( job_t& queued : m_jobs ) {
					if( queued.m_state == slot_t::queued && ( !job || queued.m_order < job->m_order ) )
						job = &queued;
				}
				job->m_state = slot_t::working;
			}

			const std::int32_t map = job->m_key.m_map;
			std::size_t        count{ };
			run_status_t       status = run_status_t::unreadable;
			// a demo too big to hold is one that can't be read.
			try {
				if( map >= 0 && static_cast< std::size_t >( map ) < cm_map_count )
					status = replay_demo( job->m_path.c_str( ), m_user_data.c_str( ), cm_maps[ map ].m_file, job->m_splits.data( ), job->m_splits.size( ), count );
			} catch( const std::bad_alloc& ) {
				status = run_status_t::unreadable;
				count  = 0;
			}

			const std::lock_guard lock{ m_mutex };
			job->m_status = status;
			job->m_count  = count;
			job->m_state  = slot_t::done;
		}
	}
}
