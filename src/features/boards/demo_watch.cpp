#include "demo_watch.h"

#include "demos/demos.h"

#include <algorithm>
#include <cstdio>

namespace p2sr::boards {
	DemoWatch::~DemoWatch( ) {
		remove( );
	}

	void DemoWatch::install( const sources_t& sources ) noexcept {
		cancel( );
		m_sources = sources;
	}

	void DemoWatch::remove( ) {
		cancel( );
		m_sources = { };
	}

	bool DemoWatch::play( const char* path, const char* title ) {
		cancel( );
		if( !path || !m_sources.m_play || !m_sources.m_play( m_sources.m_context, path, title ) )
			return false;

		listen( );
		return true;
	}

	bool DemoWatch::play_list( const std::vector< std::string >& paths, const char* title ) {
		cancel( );
		if( paths.empty( ) || !m_sources.m_play )
			return false;

		m_list    = paths;
		m_title   = title ? title : "";
		m_carried = 0;
		if( !play_from( 0 ) ) {
			m_list.clear( );
			return false;
		}

		listen( );
		return true;
	}

	bool DemoWatch::play_from( std::size_t index ) {
		for( ; index < m_list.size( ); ++index ) {
			char title[ 160 ];
			std::snprintf( title, sizeof( title ), "%s %zu/%zu", m_title.c_str( ), index + 1, m_list.size( ) );
			if( !m_sources.m_play( m_sources.m_context, m_list[ index ].c_str( ), title ) )
				continue;

			// its length, to tell its end from the player leaving it.
			m_index     = index;
			m_ticks     = demos::playback_ticks( m_list[ index ] );
			m_last_tick = 0;
			return true;
		}
		return false;
	}

	bool DemoWatch::listen( ) {
		if( !m_sources.m_events || !m_sources.m_events->add_listener< frame_event_t >( &on_frame, this ) )
			return false;

		m_waiting = true;
		keep( );
		return true;
	}

	void DemoWatch::keep( ) noexcept {
		m_played      = false;
		m_at_menu     = false;
		m_idle_frames = 0;
	}

	void DemoWatch::cancel( ) {
		if( m_waiting && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_waiting = false;
		m_list.clear( );
		m_index = 0;
	}

	std::int32_t DemoWatch::list_ticks( ) const noexcept {
		const std::int32_t tick = m_ticks > 0 ? std::min( m_last_tick, m_ticks ) : m_last_tick;
		return m_carried + std::max( tick, 0 );
	}

	// the demo's own tick against its length: game ticks seen miss a seek
	// ahead and a start skipped to (#1475). one that can't be told counts as
	// left: the list ends rather than skip on.
	bool DemoWatch::played_out( ) const noexcept {
		return m_ticks > 0 && m_sources.m_demo_tick && m_last_tick >= m_ticks - end_slack;
	}

	// back once the demo played and the game is at its menu; a demo that
	// never starts, or a game that goes elsewhere, ends the wait. the
	// screen comes back a frame after the game reached its menu: the main
	// menu opens on that first frame, and a screen opened before it would
	// end up under it, hidden but still open, so its menu entry did
	// nothing (#277). a list's demo that played to its end starts the next
	// one instead.
	void DemoWatch::on_frame( void* context, const frame_event_t& event ) {
		auto*               watch = static_cast< DemoWatch* >( context );
		const game_state_t& state = *event.m_state;
		if( state.m_demo_playback ) {
			if( watch->m_sources.m_demo_tick && !state.m_loading )
				watch->m_last_tick = watch->m_sources.m_demo_tick( watch->m_sources.m_context );
			watch->m_played      = true;
			watch->m_idle_frames = 0;
			watch->m_at_menu     = false;
			return;
		}
		if( state.m_loading ) {
			watch->m_at_menu = false;
			return;
		}

		const bool at_menu     = state.m_map[ 0 ] == '\0';
		const bool menu_before = watch->m_at_menu;
		watch->m_at_menu       = at_menu;
		const bool ended       = at_menu && menu_before && watch->m_played;
		if( ended && watch->m_index + 1 < watch->m_list.size( ) && watch->played_out( ) ) {
			const std::int32_t played = watch->m_ticks;
			if( watch->play_from( watch->m_index + 1 ) ) {
				watch->m_carried += played;
				watch->keep( );
				return;
			}
		}
		if( ended || ++watch->m_idle_frames > start_frames ) {
			watch->cancel( );
			if( at_menu && watch->m_sources.m_back )
				watch->m_sources.m_back( watch->m_sources.m_context );
		}
	}
}
