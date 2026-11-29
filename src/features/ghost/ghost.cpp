#include "ghost/ghost.h"

#include "files.h"
#include "text.h"
#include "timer/timer.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <system_error>

namespace p2sr::ghost {
	Ghost::~Ghost( ) {
		remove( );
	}

	bool Ghost::install( const ghost_sources_t& sources ) {
		if( m_installed || !sources.m_events || !sources.m_user_data )
			return false;

		// both buffers up front: recording and replay never allocate.
		try {
			m_record.reserve( max_samples );
			m_ghost.reserve( max_samples );
		} catch( const std::bad_alloc& ) {
			m_record = { };
			m_ghost  = { };
			return false;
		}

		m_sources             = sources;
		m_user_data           = sources.m_user_data;
		m_sources.m_user_data = m_user_data.c_str( );
		m_stop                = false;
		try {
			m_worker = std::thread( [ this ] {
				work( );
			} );
		} catch( const std::system_error& ) {
			return false;
		}

		Events& events = *sources.m_events;
		m_installed    = true;
		const bool ok  = events.add_listener< map_loaded_event_t >( &on_map_loaded, this ) && events.add_listener< cm_timer_start_event_t >( &on_start, this ) &&
		                events.add_listener< cm_timer_stop_event_t >( &on_stop, this ) && events.add_listener< restart_event_t >( &on_restart, this ) &&
		                events.add_listener< level_end_event_t >( &on_level_end, this ) && events.add_listener< mode_changed_event_t >( &on_mode_changed, this ) &&
		                events.add_listener< frame_event_t >( &on_frame, this );
		if( !ok ) {
			remove( );
			return false;
		}
		return true;
	}

	void Ghost::remove( ) {
		if( !m_installed )
			return;

		m_sources.m_events->remove_listeners( this );
		// queued writes still land: a PB set just before quitting keeps its ghost.
		{
			std::lock_guard lock{ m_mutex };
			m_stop = true;
		}
		m_wake.notify_all( );
		if( m_worker.joinable( ) )
			m_worker.join( );

		m_installed   = false;
		m_recording   = false;
		m_ghost_ready = false;
		m_record.clear( );
		m_ghost.clear( );
		m_jobs.clear( );
	}

	void Ghost::post( job_t&& job ) {
		{
			std::lock_guard lock{ m_mutex };
			m_jobs.push_back( std::move( job ) );
		}
		m_wake.notify_one( );
	}

	// the file worker: one job at a time, in the order they were posted.
	void Ghost::work( ) {
		for( ;; ) {
			job_t job;
			{
				std::unique_lock lock{ m_mutex };
				m_wake.wait( lock, [ this ] {
					return m_stop || !m_jobs.empty( );
				} );
				if( m_jobs.empty( ) )
					return;
				job = std::move( m_jobs.front( ) );
				m_jobs.pop_front( );
				m_busy = true;
			}

			if( job.m_write ) {
				std::error_code error;
				std::filesystem::create_directories( std::filesystem::u8path( job.m_path ).parent_path( ), error );
				if( !write_file( job.m_path, write_ghost( job.m_header, job.m_samples.data( ), job.m_samples.size( ) ) ) )
					job.m_error = "the ghost couldn't be written to " + job.m_path;
				std::lock_guard lock{ m_mutex };
				if( !job.m_error.empty( ) )
					copy_text( m_problem, job.m_error.c_str( ) );
			} else {
				// no file is no ghost yet, not a problem.
				std::string     bytes;
				std::error_code missing;
				const bool      exists = std::filesystem::exists( std::filesystem::u8path( job.m_path ), missing );
				if( exists && read_file( job.m_path, bytes ) ) {
					const std::string map = job.m_header.m_map;
					if( !read_ghost( bytes, job.m_header, job.m_samples, job.m_error ) )
						job.m_error = job.m_path + ": " + job.m_error + "; it is ignored";
					else if( map != job.m_header.m_map )
						job.m_error = job.m_path + ": the ghost is for " + job.m_header.m_map + "; it is ignored";
				} else if( exists ) {
					job.m_error = job.m_path + " can't be read; it is ignored";
				}
				std::lock_guard lock{ m_mutex };
				m_loaded = std::move( job );
				m_load_done.store( true, std::memory_order_release );
			}

			{
				std::lock_guard lock{ m_mutex };
				m_busy = false;
			}
			m_idle.notify_all( );
		}
	}

	// a finished load becomes the ghost on the game thread, unless a newer
	// load or a new PB made it stale. copying into the reserved buffer never
	// allocates.
	void Ghost::take_loaded( ) {
		std::lock_guard lock{ m_mutex };
		m_load_done.store( false, std::memory_order_relaxed );
		if( m_loaded.m_path.empty( ) || m_loaded.m_serial != m_load_serial.load( std::memory_order_relaxed ) )
			return;

		if( !m_loaded.m_error.empty( ) )
			copy_text( m_problem, m_loaded.m_error.c_str( ) );
		else if( !m_loaded.m_samples.empty( ) && m_loaded.m_samples.size( ) <= m_ghost.capacity( ) ) {
			m_ghost.assign( m_loaded.m_samples.begin( ), m_loaded.m_samples.end( ) );
			m_ghost_header = m_loaded.m_header;
			m_ghost_ready  = true;
			m_cursor       = 0;
		}
		m_loaded = { };
	}

	void Ghost::flush( ) {
		{
			std::unique_lock lock{ m_mutex };
			m_idle.wait( lock, [ this ] {
				return m_jobs.empty( ) && !m_busy;
			} );
		}
		if( m_load_done.load( std::memory_order_acquire ) )
			take_loaded( );
	}

	void Ghost::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		copy_text( ghost->m_map, event.m_map );
		ghost->m_recording   = false;
		ghost->m_ghost_ready = false;
		ghost->m_ghost.clear( );

		// the chamber's ghost loads on the worker; the newest request wins.
		job_t job;
		job.m_path = ghost_path( ghost->m_user_data.c_str( ), event.m_map, timer::cm_category );
		copy_text( job.m_header.m_map, event.m_map );
		job.m_serial = ghost->m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
		ghost->post( std::move( job ) );
	}

	void Ghost::on_start( void* context, const cm_timer_start_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		if( !ghost->m_enabled.load( std::memory_order_relaxed ) )
			return;

		ghost->m_record.clear( );
		ghost->m_recording  = true;
		ghost->m_start_tick = event.m_tick;
		ghost->m_practice   = ghost->m_practice_mode;
		ghost->m_cursor     = 0;
	}

	// the attempt ended: a finished PB becomes the ghost at once and is
	// written on the worker; anything else is dropped.
	void Ghost::on_stop( void* context, const cm_timer_stop_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		if( !ghost->m_recording )
			return;
		ghost->m_recording = false;

		// the timer's listener ran first: it holds this attempt's time and
		// still the PB from before it. an attempt that touched practice mode is
		// never a PB.
		const timer::Timer* timer = ghost->m_sources.m_timer;
		const bool          pb    = event.m_finished && !ghost->m_practice && timer && timer->state( ) == timer::timer_state_t::finished &&
		                timer->ticks( ) == event.m_ticks && ( timer->pb_ticks( ) == no_time || event.m_ticks < timer->pb_ticks( ) );
		if( !pb || ghost->m_record.empty( ) ) {
			ghost->m_record.clear( );
			return;
		}

		ghost_header_t header{ };
		header.m_source = ghost_source_t::attempt;
		copy_text( header.m_map, ghost->m_map );
		copy_text( header.m_category, timer::cm_category );
		header.m_interval_per_tick = ghost->m_interval;
		header.m_ticks             = event.m_ticks;

		// once per PB, not per frame: the write gets its own copy.
		job_t job;
		job.m_write  = true;
		job.m_path   = ghost_path( ghost->m_user_data.c_str( ), ghost->m_map, timer::cm_category );
		job.m_header = header;
		try {
			job.m_samples = ghost->m_record;
		} catch( const std::bad_alloc& ) {
			copy_text( ghost->m_problem, "the new PB's ghost couldn't be saved: out of memory" );
		}
		if( !job.m_samples.empty( ) )
			ghost->post( std::move( job ) );

		// both buffers are reserved to max_samples, so swapping keeps that.
		ghost->m_record.swap( ghost->m_ghost );
		ghost->m_record.clear( );
		ghost->m_ghost_header = header;
		ghost->m_ghost_ready  = true;
		ghost->m_cursor       = 0;
		// a load still on its way is older than this PB.
		ghost->m_load_serial.fetch_add( 1, std::memory_order_relaxed );
	}

	void Ghost::on_restart( void* context, const restart_event_t& ) {
		static_cast< Ghost* >( context )->m_recording = false;
	}

	void Ghost::on_level_end( void* context, const level_end_event_t& ) {
		static_cast< Ghost* >( context )->m_recording = false;
	}

	void Ghost::on_mode_changed( void* context, const mode_changed_event_t& event ) {
		auto* ghost            = static_cast< Ghost* >( context );
		ghost->m_practice_mode = event.m_mode == run_mode_t::practice;
		if( ghost->m_recording )
			ghost->m_practice = ghost->m_practice || ghost->m_practice_mode;
	}

	void Ghost::on_frame( void* context, const frame_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		// switched off: this branch is the whole cost.
		if( !ghost->m_enabled.load( std::memory_order_relaxed ) )
			return;
		if( ghost->m_load_done.load( std::memory_order_acquire ) )
			ghost->take_loaded( );
		ghost->frame( *event.m_state );
	}

	void Ghost::frame( const game_state_t& state ) {
		if( !m_recording )
			return;

		// one sample per tick of the local player; frames that repeat a tick
		// add nothing, frames that skip ticks just leave a gap.
		const std::int32_t tick = state.m_tick - m_start_tick;
		if( state.m_player.m_known && m_record.size( ) < max_samples && ( m_record.empty( ) || tick > m_record.back( ).m_tick ) ) {
			m_record.push_back( { tick, state.m_player.m_position, state.m_player.m_angles } );
			if( state.m_interval_per_tick > 0.0f )
				m_interval = state.m_interval_per_tick;
		}

		// the ghost runs in step with the attempt's tick, drawn only here.
		if( !m_ghost_ready || !m_sources.m_draw || std::strcmp( m_ghost_header.m_map, m_map ) != 0 )
			return;
		vector_t position{ }, angles{ };
		if( sample_at( m_ghost.data( ), m_ghost.size( ), static_cast< double >( tick ), m_cursor, position, angles ) ) {
			m_sources.m_draw( m_sources.m_draw_context, position, angles );
			++m_drawn;
		}
	}

	void Ghost::status( char* buffer, std::size_t size ) const noexcept {
		if( !buffer || size == 0 )
			return;

		char problem[ sizeof( m_problem ) ]{ };
		{
			std::lock_guard lock{ m_mutex };
			copy_text( problem, m_problem );
		}
		const char* drawing = m_sources.m_draw ? "" : "; it can't be drawn yet (world drawing comes with #91)";
		if( !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf( buffer, size, "off" );
		else if( problem[ 0 ] )
			std::snprintf( buffer, size, "%s%s", problem, drawing );
		else if( m_ghost_ready )
			std::snprintf( buffer, size, "PB ghost for %s, %u samples, %d ticks%s", m_ghost_header.m_map, static_cast< unsigned >( m_ghost.size( ) ),
			               static_cast< int >( m_ghost_header.m_ticks ), drawing );
		else
			std::snprintf( buffer, size, "no ghost for %s yet%s", m_map[ 0 ] ? m_map : "this map", drawing );
	}
}
