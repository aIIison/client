#include "load_trace.h"

#include <cstdio>
#include <cstring>

namespace p2sr {

	void LoadTrace::mark( double now, std::int32_t tick ) noexcept {
		begin( now, true );
		m_current.m_start_tick = tick;
	}

	void LoadTrace::begin( double now, bool marked ) noexcept {
		m_current          = load_record_t{ };
		m_current.m_marked = marked;
		m_start            = now;
		m_loading          = true;
		m_cm_pending       = true;
	}

	void LoadTrace::level_end( double now, std::int32_t tick ) noexcept {
		// a level that shuts down without a mark starts the load itself: an elevator, a changelevel
		// trigger, the game's own restart.
		if( !m_loading )
			begin( now, false );

		// only the first shutdown counts.
		if( m_current.m_level_end_ms >= 0 )
			return;

		m_current.m_level_end_ms   = now - m_start;
		m_current.m_level_end_tick = tick;

		// no frame loaded before the shutdown, so the load begins here.
		if( m_current.m_marked && m_current.m_load_tick < 0 )
			m_current.m_load_tick = tick;
	}

	void LoadTrace::map_loaded( double now, const char* map, std::int32_t tick ) noexcept {
		// the first map from the menu has neither a mark nor an old level, so its load starts here.
		if( !m_loading )
			begin( now, false );

		std::snprintf( m_current.m_map, sizeof( m_current.m_map ), "%s", map ? map : "" );
		m_current.m_map_loaded_ms   = now - m_start;
		m_current.m_map_loaded_tick = tick;
	}

	void LoadTrace::level_start( double now, std::int32_t tick ) noexcept {
		if( !m_loading )
			return;

		m_current.m_level_start_ms   = now - m_start;
		m_current.m_level_start_tick = tick;

		// the load is over: keep it in place of the oldest.
		m_records[ m_count % max_records ] = m_current;
		++m_count;
		m_loading = false;
	}

	void LoadTrace::cm_timer_start( std::int32_t tick ) noexcept {
		if( !m_cm_pending )
			return;

		m_cm_pending = false;

		// it can come before level_start or after it.
		if( m_loading )
			m_current.m_cm_start_tick = tick;
		else if( m_count )
			m_records[ ( m_count - 1 ) % max_records ].m_cm_start_tick = tick;
	}

	void LoadTrace::frame( std::int32_t tick, bool loading ) noexcept {
		if( !m_loading )
			return;

		++m_current.m_frames;

		// the first loading frame after a mark, unless the old level shut down before one.
		if( loading && m_current.m_marked && m_current.m_load_tick < 0 && m_current.m_level_end_ms < 0 )
			m_current.m_load_tick = tick;
	}

	const load_record_t& LoadTrace::record( std::size_t index ) const noexcept {
		const std::size_t first = m_count - count( );
		return m_records[ ( first + index ) % max_records ];
	}

	void LoadTrace::clear( ) noexcept {
		m_count   = 0;
		m_loading = false;
	}

	void format_load_record( const load_record_t& record, std::size_t number, char* out, std::size_t size ) noexcept {
		if( !out || !size )
			return;

		// times to a tenth of a millisecond, and the ticks for checking the fullgame timer.
		std::snprintf( out, size,
		               "load %u %s: total %.1f ms, level_end %.1f, map_loaded %.1f, frames %u, ticks %d %d, cm_start "
		               "%d, old level ticks %d %d, load began at %d%s",
		               static_cast< unsigned >( number ), record.m_map[ 0 ] ? record.m_map : "?",
		               record.m_level_start_ms, record.m_level_end_ms, record.m_map_loaded_ms, record.m_frames,
		               static_cast< int >( record.m_map_loaded_tick ), static_cast< int >( record.m_level_start_tick ),
		               static_cast< int >( record.m_cm_start_tick ), static_cast< int >( record.m_start_tick ),
		               static_cast< int >( record.m_level_end_tick ), static_cast< int >( record.m_load_tick ),
		               record.m_marked ? "" : ", unmarked" );
	}

}
