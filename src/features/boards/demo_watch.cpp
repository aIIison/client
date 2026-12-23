#include "demo_watch.h"

#include <cstdio>
#include <utility>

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

		m_list  = paths;
		m_title = title ? title : "";

		if( !play_from( 0 ) ) {
			m_list.clear( );
			return false;
		}

		listen( );
		return true;
	}

	bool DemoWatch::play_from( std::size_t index ) {
		for( ; index < m_list.size( ); ++index ) {
			if( !play_at( index ) )
				continue;

			m_index = index;
			m_ends  = demo_ends( );

			return true;
		}

		return false;
	}

	bool DemoWatch::play_at( std::size_t index ) {
		char title[ 160 ];
		std::snprintf( title, sizeof( title ), "%s %zu/%zu", m_title.c_str( ), index + 1, m_list.size( ) );

		return m_sources.m_play( m_sources.m_context, m_list[ index ].c_str( ), title );
	}

	bool DemoWatch::jump( std::size_t index ) {
		if( !m_waiting || index >= m_list.size( ) || !play_at( index ) )
			return false;

		m_jump = index;
		m_ends = demo_ends( );
		keep( );

		return true;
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
		m_jump  = no_jump;
	}

	// back once the demo played and the game is at its menu; a demo that
	// never starts, or a game that goes elsewhere, ends the wait. the
	// screen comes back a frame after the game reached its menu: the main
	// menu opens on that first frame, and a screen opened before it would
	// end up under it, hidden but still open, so its menu entry did
	// nothing. a list's demo that played to its stop frame starts
	// the next one instead; any other stop (stopdemo, a disconnect from the
	// pause menu or the console, a map, quit) ends the list.
	// the demo's own tick can't tell: a coop level's demo ends paused, its
	// tick short of its length. a jump's demo (jump( )) takes over once the
	// one before is gone: its stop is neither an end nor leaving, and the
	// wait starts anew for the demo picked.
	void DemoWatch::on_frame( void* context, const frame_event_t& event ) {
		auto*               watch = static_cast< DemoWatch* >( context );
		const game_state_t& state = *event.m_state;

		if( watch->m_jump != no_jump ) {
			if( state.m_demo_playback && !state.m_loading )
				return;

			watch->m_index = std::exchange( watch->m_jump, no_jump );
			watch->keep( );
		}

		if( state.m_demo_playback ) {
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

		const bool ended = at_menu && menu_before && watch->m_played;
		if( ended && watch->m_index + 1 < watch->m_list.size( ) && watch->m_sources.m_demo_ends &&
		    watch->m_sources.m_demo_ends( watch->m_sources.m_context ) != watch->m_ends &&
		    watch->play_from( watch->m_index + 1 ) ) {
			watch->keep( );
			return;
		}

		if( ended || ++watch->m_idle_frames > start_frames ) {
			watch->cancel( );

			if( at_menu && watch->m_sources.m_back )
				watch->m_sources.m_back( watch->m_sources.m_context );
		}
	}
}
