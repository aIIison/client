#pragma once

#include "events.h"
#include "game_state.h"
#include "run_mode/run_mode.h"
#include "text.h"
#include "ui.h"

#include <cstring>

// what the feature screens that open over the menu share: the run badge
// they show in a corner, and opening and closing the UI screen while
// watching frames.
namespace p2sr {

	// what a click on any screen's run badge opens: the pre-run check
	// (#611). the client sets it at startup and clears it at shutdown; null
	// does nothing.
	struct badge_click_t {
		bool ( *m_open )( void* context );
		void* m_context;
	};

	inline badge_click_t g_badge_click{ };

	// the run badge in a screen's corner (the theme's p2sr-run-badge
	// template): its text and its level's class, bound to the model's
	// "badge" and "badge_level", and the model's "check" event, which opens
	// g_badge_click.
	struct screen_badge_t {
		char m_text[ 40 ]{ };
		char m_level[ 12 ]{ "legal" };

		bool bind( Ui& ui, ui_model_t model ) {
			const ui_event_fn_t check = []( void*, const char* const*, std::size_t ) {
				if( g_badge_click.m_open )
					g_badge_click.m_open( g_badge_click.m_context );
			};
			return ui.bind_text( model, "badge", m_text, sizeof( m_text ) ) && ui.bind_text( model, "badge_level", m_level, sizeof( m_level ) ) &&
			       ui.bind_event( model, "check", check, nullptr );
		}

		// true when the badge changed and the model needs publishing.
		bool set( const run_mode::badge_t& badge ) noexcept {
			const char* level = run_mode::level_class( badge.m_level );
			if( !badge.m_text || ( std::strcmp( level, m_level ) == 0 && std::strcmp( badge.m_text, m_text ) == 0 ) )
				return false;

			copy_text( m_text, badge.m_text );
			copy_text( m_level, level );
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
