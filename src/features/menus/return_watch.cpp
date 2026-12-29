#include "return_watch.h"

#include "callback.h"
#include "game_state.h"
#include "screen_shared.h"

namespace p2sr {
	ReturnWatch::~ReturnWatch( ) {
		cancel( );
	}

	bool ReturnWatch::wait( Events* events, back_fn_t back, void* context ) {
		cancel( );

		if( !events || !events->add_listener< frame_event_t >( member_callback< &ReturnWatch::on_frame >, this ) )
			return false;

		m_events  = events;
		m_back    = back;
		m_context = context;
		m_at_menu = false;
		m_left    = false;

		return true;
	}

	void ReturnWatch::cancel( ) {
		if( m_events )
			m_events->remove_listener< frame_event_t >( member_callback< &ReturnWatch::on_frame >, this );

		m_events = nullptr;
	}

	void ReturnWatch::on_frame( const frame_event_t& event ) {
		const bool in_map  = map_started( event );
		const bool at_menu = !event.m_state->m_loading && event.m_state->m_map[ 0 ] == '\0';
		const bool ready   = at_menu && m_at_menu;
		const bool new_map = in_map && m_left;

		m_at_menu = at_menu;
		m_left    = m_left || !in_map;

		if( !ready && !new_map )
			return;

		// the wait is over.
		cancel( );

		if( ready )
			m_back( m_context );
	}
}
