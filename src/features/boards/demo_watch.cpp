#include "demo_watch.h"

#include "callback.h"
#include "display_format.h"

#include <cstdio>
#include <utility>

// watching a demo, or a list of them, until the screen comes back.
namespace p2sr::boards {
	const char* play_problem_text( play_problem_fn_t problem, void* context ) {
		const char* const why = problem ? problem( context ) : nullptr;
		return why ? why : "The demo couldn't play";
	}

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

		// the first demo that plays starts the list.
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
		char place[ 24 ];
		display::format_count( index + 1, m_list.size( ), place, sizeof( place ) );

		char title[ 160 ];
		std::snprintf( title, sizeof( title ), "%s %s", m_title.c_str( ), place );

		return m_sources.m_play( m_sources.m_context, m_list[ index ].c_str( ), title );
	}

	bool DemoWatch::jump( std::size_t index ) {
		if( !m_waiting || index >= m_list.size( ) || !play_at( index ) )
			return false;

		// the frames take it from here, once the demo before it is gone.
		m_jump = index;
		m_ends = demo_ends( );
		keep( );

		return true;
	}

	void DemoWatch::listen( ) {
		if( !m_sources.m_events )
			return;

		if( !m_sources.m_events->add_listener< frame_event_t >( member_callback< &DemoWatch::on_frame >, this ) )
			return;

		m_waiting = true;
		keep( );
	}

	void DemoWatch::keep( ) noexcept {
		m_played      = false;
		m_at_menu     = false;
		m_idle_frames = 0;
	}

	void DemoWatch::cancel( ) {
		if( m_waiting && m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &DemoWatch::on_frame >, this );

		m_waiting = false;
		m_list.clear( );
		m_index = 0;
		m_jump  = no_jump;
	}

	// starts the list's next demo, when this one played to its stop frame. any other stop (stopdemo, a disconnect, a
	// map, quit) is the player leaving. the demo's own tick can't tell: a coop level's demo ends paused, its tick
	// short of its length.
	bool DemoWatch::next_in_list( ) {
		if( m_index + 1 >= m_list.size( ) || !m_sources.m_demo_ends )
			return false;

		return demo_ends( ) != m_ends && play_from( m_index + 1 );
	}

	void DemoWatch::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;

		// a demo jumped to takes over once the one before is gone, and the wait
		// starts anew.
		if( m_jump != no_jump ) {
			if( state.m_demo_playback && !state.m_loading )
				return;

			m_index = std::exchange( m_jump, no_jump );
			keep( );
		}

		// it plays.
		if( state.m_demo_playback ) {
			m_played      = true;
			m_idle_frames = 0;
			m_at_menu     = false;

			return;
		}

		if( state.m_loading ) {
			m_at_menu = false;
			return;
		}

		// has it ended? the main menu opens on the game's first frame there, and
		// a screen opened before it would sit under it, so wait for the second.
		const bool at_menu     = state.m_map[ 0 ] == '\0';
		const bool menu_before = std::exchange( m_at_menu, at_menu );
		const bool ended       = at_menu && menu_before && m_played;

		if( ended && next_in_list( ) ) {
			keep( );
			return;
		}

		// a demo that never starts, or a game that goes elsewhere, ends the wait too.
		if( !ended && ++m_idle_frames <= start_frames )
			return;

		cancel( );

		if( at_menu && m_sources.m_back )
			m_sources.m_back( m_sources.m_context );
	}
}
