#pragma once

#include "events.h"
#include "game_state.h"
#include "text.h"
#include "ui.h"

#include <cstring>

// what the feature screens that open over the menu share: the run badge
// they show in a corner, and opening and closing the UI screen while
// watching frames.
namespace p2sr {

	// the tag in a screen's corner: the run badge's text and whether it says
	// legal, bound to the model's "badge" and "legal".
	struct screen_badge_t {
		char m_text[ 40 ]{ };
		bool m_legal{ true };

		bool bind( Ui& ui, ui_model_t model ) {
			return ui.bind_text( model, "badge", m_text, sizeof( m_text ) ) && ui.bind_toggle( model, "legal", &m_legal );
		}

		// true when the badge changed and the model needs publishing.
		bool set( const char* text, bool legal ) noexcept {
			if( !text || ( legal == m_legal && std::strcmp( text, m_text ) == 0 ) )
				return false;

			copy_text( m_text, text );
			m_legal = legal;
			return true;
		}
	};

	// a map is running and loaded: the game has taken over from the menus.
	inline bool map_started( const frame_event_t& event ) noexcept {
		return event.m_state->m_map[ 0 ] != '\0' && !event.m_state->m_loading;
	}

	// shows the UI screen and watches frames while it is open, so on_frame
	// can close it; whether it is open now.
	inline bool show_screen( Ui& ui, Events* events, const char* id, void ( *on_frame )( void*, const frame_event_t& ), void* context ) {
		const bool open = ui.open( id ) || ui.showing( id );
		if( open && events )
			events->add_listener< frame_event_t >( on_frame, context );

		return open;
	}

	// stops watching frames and closes the UI screen when ui is given.
	inline void hide_screen( Ui* ui, Events* events, const char* id, void ( *on_frame )( void*, const frame_event_t& ), void* context ) {
		if( events )
			events->remove_listener< frame_event_t >( on_frame, context );
		if( ui )
			ui->close( id );
	}

}
