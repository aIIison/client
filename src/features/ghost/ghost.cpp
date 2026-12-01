#include "ghost/ghost.h"

#include "files.h"
#include "text.h"
#include "timer/timer.h"

#include <cmath>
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
		hide( );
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
			} else if( job.m_demo ) {
				std::vector< demos::demo_position_t > positions;
				if( !demos::read_positions_file( job.m_path, positions ) || demo_samples( positions.data( ), positions.size( ), job.m_samples ) == 0 )
					job.m_error = "your board run's demo couldn't be read for the ghost";
				std::lock_guard lock{ m_mutex };
				m_loaded = std::move( job );
				m_load_done.store( true, std::memory_order_release );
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

	// the chamber's ghost file loads on the worker; the newest request wins.
	void Ghost::load_file( ) {
		m_demo_path.clear( );
		job_t job;
		job.m_path = ghost_path( m_user_data.c_str( ), m_map, timer::cm_category );
		copy_text( job.m_header.m_map, m_map );
		job.m_serial = m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
		post( std::move( job ) );
	}

	// on the timer's PB or the board demo moving, between attempts: the
	// player's board run's demo when that run is the PB and has one (#360),
	// else the file's ghost. each loads once.
	void Ghost::pick_ghost( ) {
		const timer::Timer* timer = m_sources.m_timer;
		if( m_recording || !timer || std::strcmp( timer->map( ), m_map ) != 0 )
			return;

		char path[ 512 ]{ };
		if( timer->pb_from_board( ) && m_sources.m_board_demo && m_sources.m_board_demo( m_sources.m_context, m_map, path, sizeof( path ) ) ) {
			if( m_demo_path == path )
				return;

			m_demo_path = path;
			job_t job;
			job.m_demo            = true;
			job.m_path            = path;
			job.m_header.m_source = ghost_source_t::demo;
			job.m_header.m_ticks  = timer->pb_ticks( );
			copy_text( job.m_header.m_map, m_map );
			copy_text( job.m_header.m_category, timer::cm_category );
			job.m_serial = m_load_serial.fetch_add( 1, std::memory_order_relaxed ) + 1;
			post( std::move( job ) );
			return;
		}

		// the local PB is the PB again (or the board run has no demo).
		if( !m_demo_path.empty( ) && !timer->pb_from_board( ) )
			load_file( );
	}

	void Ghost::on_map_loaded( void* context, const map_loaded_event_t& event ) {
		auto* ghost = static_cast< Ghost* >( context );
		copy_text( ghost->m_map, event.m_map );
		ghost->m_recording   = false;
		ghost->m_ghost_ready = false;
		ghost->m_ghost.clear( );
		ghost->load_file( );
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
		// still the PB from before it. an attempt that doesn't count (practice
		// mode, or not legal at some point: #326) is never a PB. one that
		// beats the client's own PB keeps the file in step; it races as the
		// ghost unless the player's board run, still faster, is the ghost.
		const timer::Timer* timer = ghost->m_sources.m_timer;
		const bool          local = event.m_finished && !ghost->m_practice && timer && timer->state( ) == timer::timer_state_t::finished && timer->counts( ) &&
		                   timer->ticks( ) == event.m_ticks && ( timer->local_pb_ticks( ) == no_time || event.m_ticks < timer->local_pb_ticks( ) );
		const bool pb = local && ( ghost->m_demo_path.empty( ) || timer->pb_ticks( ) == no_time || event.m_ticks < timer->pb_ticks( ) );
		if( !local || ghost->m_record.empty( ) ) {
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
		if( !pb ) {
			ghost->m_record.clear( );
			return;
		}

		// both buffers are reserved to max_samples, so swapping keeps that.
		ghost->m_record.swap( ghost->m_ghost );
		ghost->m_record.clear( );
		ghost->m_ghost_header = header;
		ghost->m_ghost_ready  = true;
		ghost->m_cursor       = 0;
		ghost->m_demo_path.clear( );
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
		// switched off: this branch is the whole cost, after one frame that
		// takes a showing ghost away.
		if( !ghost->m_enabled.load( std::memory_order_relaxed ) ) {
			if( ghost->m_shown )
				ghost->hide( );
			return;
		}
		if( ghost->m_load_done.load( std::memory_order_acquire ) )
			ghost->take_loaded( );

		// which run races: worked out again only when the timer's PB or the
		// board demo moved.
		const std::uint32_t board_revision = ghost->m_sources.m_board_revision ? ghost->m_sources.m_board_revision( ghost->m_sources.m_context ) : 0;
		const std::uint32_t timer_revision = ghost->m_sources.m_timer ? ghost->m_sources.m_timer->revision( ) : 0;
		if( !ghost->m_recording && ( board_revision != ghost->m_board_revision || timer_revision != ghost->m_timer_revision ) ) {
			ghost->m_board_revision = board_revision;
			ghost->m_timer_revision = timer_revision;
			ghost->pick_ghost( );
		}
		ghost->frame( *event.m_state );
	}

	void Ghost::frame( const game_state_t& state ) {
		if( !m_recording ) {
			hide( );
			return;
		}

		// one sample per tick of the local player; frames that repeat a tick
		// add nothing, frames that skip ticks just leave a gap.
		const std::int32_t tick = state.m_tick - m_start_tick;
		if( state.m_player.m_known && m_record.size( ) < max_samples && ( m_record.empty( ) || tick > m_record.back( ).m_tick ) ) {
			m_record.push_back( { tick, state.m_player.m_position, state.m_player.m_angles } );
			if( state.m_interval_per_tick > 0.0f )
				m_interval = state.m_interval_per_tick;
		}

		// the ghost runs in step with the attempt's tick, drawn only here.
		if( !m_ghost_ready || !m_sources.m_draw || std::strcmp( m_ghost_header.m_map, m_map ) != 0 ) {
			hide( );
			return;
		}
		vector_t position{ }, angles{ };
		if( !sample_at( m_ghost.data( ), m_ghost.size( ), static_cast< double >( tick ), m_cursor, position, angles ) ) {
			hide( );
			return;
		}
		m_sources.m_draw->clear( draw_layer_t::ghost );
		draw_ghost( *m_sources.m_draw, position, angles );
		m_shown = true;
		++m_drawn;
	}

	// off, between attempts or on another map: the layer is cleared once.
	void Ghost::hide( ) noexcept {
		if( m_shown && m_sources.m_draw )
			m_sources.m_draw->clear( draw_layer_t::ghost );
		m_shown = false;
	}

	namespace {
		// the standing player's hull and eye height, in units.
		constexpr vector_t      player_size{ 32.0f, 32.0f, 72.0f };
		constexpr float         eye_height{ 64.0f };
		constexpr float         view_length{ 48.0f };
		constexpr std::uint32_t ghost_colour{ 0xFFFFA040u };  // orange
	}

	void draw_ghost( WorldDraw& draw, const vector_t& position, const vector_t& angles ) noexcept {
		constexpr float radians = 3.14159265f / 180.0f;
		const float     pitch = angles.m_x * radians, yaw = angles.m_y * radians;
		const vector_t  centre{ position.m_x, position.m_y, position.m_z + player_size.m_z / 2.0f };
		const vector_t  eye{ position.m_x, position.m_y, position.m_z + eye_height };
		const vector_t  ahead{ eye.m_x + view_length * std::cos( pitch ) * std::cos( yaw ), eye.m_y + view_length * std::cos( pitch ) * std::sin( yaw ),
                              eye.m_z - view_length * std::sin( pitch ) };
		draw.add_box( draw_layer_t::ghost, centre, player_size, angles.m_y, ghost_colour );
		draw.add_line( draw_layer_t::ghost, eye, ahead, ghost_colour );
	}

	void Ghost::status( char* buffer, std::size_t size ) const noexcept {
		if( !buffer || size == 0 )
			return;

		char problem[ sizeof( m_problem ) ]{ };
		{
			std::lock_guard lock{ m_mutex };
			copy_text( problem, m_problem );
		}
		const char* drawing = "";
		if( !m_sources.m_draw )
			drawing = "; not drawn: no UI";
		else if( m_shown )
			drawing = "; racing it now";
		if( !m_enabled.load( std::memory_order_relaxed ) )
			std::snprintf( buffer, size, "off" );
		else if( problem[ 0 ] )
			std::snprintf( buffer, size, "%s%s", problem, drawing );
		else if( m_ghost_ready )
			std::snprintf( buffer, size, "PB ghost for %s, %u samples, %d ticks%s%s", m_ghost_header.m_map, static_cast< unsigned >( m_ghost.size( ) ),
			               static_cast< int >( m_ghost_header.m_ticks ), m_ghost_header.m_source == ghost_source_t::demo ? ", from your board run's demo" : "", drawing );
		else
			std::snprintf( buffer, size, "no ghost for %s yet%s", m_map[ 0 ] ? m_map : "this map", drawing );
	}
}
