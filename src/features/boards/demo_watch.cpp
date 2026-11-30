#include "demo_watch.h"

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

		if( m_sources.m_events && m_sources.m_events->add_listener< frame_event_t >( &on_frame, this ) ) {
			m_waiting     = true;
			m_played      = false;
			m_idle_frames = 0;
		}

		return true;
	}

	void DemoWatch::cancel( ) {
		if( m_waiting && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( &on_frame, this );
		m_waiting = false;
	}

	// back once the demo played and the game is at its menu; a demo that
	// never starts, or a game that goes elsewhere, ends the wait.
	void DemoWatch::on_frame( void* context, const frame_event_t& event ) {
		auto*               watch = static_cast< DemoWatch* >( context );
		const game_state_t& state = *event.m_state;
		if( state.m_demo_playback ) {
			watch->m_played      = true;
			watch->m_idle_frames = 0;
			return;
		}
		if( state.m_loading )
			return;

		const bool at_menu = state.m_map[ 0 ] == '\0';
		if( ( at_menu && watch->m_played ) || ++watch->m_idle_frames > start_frames ) {
			watch->cancel( );
			if( at_menu && watch->m_sources.m_back )
				watch->m_sources.m_back( watch->m_sources.m_context );
		}
	}
}
