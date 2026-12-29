#pragma once

#include "events.h"
#include "game_state.h"
#include "run/run_mode.h"
#include "screen_input.h"
#include "text.h"
#include "ui.h"
#include "ui_bind.h"

#include <cstdint>
#include <cstring>

// what the feature screens that open over the menu share: the run badge
// they show in a corner, and opening and closing the UI screen while
// watching frames.
namespace p2sr {

	// what a click on any screen's run badge opens: the pre-run check.
	// the client sets it at startup and clears it at shutdown; null
	// does nothing.
	struct badge_click_t {
		bool ( *m_open )( void* context );
		void* m_context;

		// a screen's restart button beside the badge: start the game
		// again without instant savestates, or with them. null does nothing.
		bool ( *m_restart )( void* context, bool instant ){ };
	};

	inline badge_click_t g_badge_click{ };

	// the run badge in a screen's corner (the theme's p2sr-run-badge template), whose click opens
	// g_badge_click, and its offer to restart the game (p2sr-game-restart).
	struct screen_badge_t {
		char         m_text[ 40 ]{ };
		char         m_level[ 12 ]{ "legal" };
		std::int32_t m_restart{ };  // run_mode::restart_offer_t: 0 none, 1 for runs, 2 with instant savestates

		bool bind( Ui& ui, ui_model_t model ) {
			model_binder_t bind{ ui, model, this };
			bind.value( "badge", m_text );
			bind.value( "badge_level", m_level );
			bind.event< &screen_badge_t::open_check >( "check" );
			bind.value( "restart_offer", m_restart );
			bind.event< &screen_badge_t::restart_game >( "game_restart" );

			return bind.m_bound;
		}

		void open_check( ) {
			if( g_badge_click.m_open )
				g_badge_click.m_open( g_badge_click.m_context );
		}

		void restart_game( ) {
			const bool instant = m_restart == static_cast< std::int32_t >( run_mode::restart_offer_t::with_instant );
			if( m_restart != 0 && g_badge_click.m_restart )
				g_badge_click.m_restart( g_badge_click.m_context, instant );
		}

		// true when the badge changed and the model needs publishing.
		bool set( const run_mode::badge_t& badge ) noexcept {
			const char*        level   = run_mode::level_class( badge.m_level );
			const std::int32_t restart = static_cast< std::int32_t >( badge.m_restart );
			if( !badge.m_text )
				return false;

			const bool same_badge = std::strcmp( level, m_level ) == 0 && std::strcmp( badge.m_text, m_text ) == 0;
			if( same_badge && restart == m_restart )
				return false;

			copy_text( m_text, badge.m_text );
			copy_text( m_level, level );
			m_restart = restart;

			return true;
		}
	};

	// the badge of a screen whose starts are all in practice says so whatever the mode is now; the setup's other reasons
	// stay for its check.
	inline run_mode::badge_t practice_badge( run_mode::badge_t badge ) noexcept {
		badge.m_level = run_mode::badge_level_t::practice;
		badge.m_text  = "Practice";
		badge.m_reasons |= run_mode::reason_bit( run_mode::reason_t::practice );

		return badge;
	}

	// how far Page Up and Page Down move the selection in a list of runs or maps.
	inline constexpr std::int32_t page_rows{ 8 };

	// the keys that act while a search field has the focus: its letters and caret keys are its own.
	inline bool acts_in_search( std::int32_t key ) noexcept {
		switch( key ) {
		case ui_key::up:
		case ui_key::down:
		case ui_key::page_up:
		case ui_key::page_down:
		case ui_key::enter:
		case ui_key::numpad_enter:
		case ui_key::escape:
			return true;
		default:
			return false;
		}
	}

	// a map is running and loaded: the game has taken over from the menus.
	inline bool map_started( const frame_event_t& event ) noexcept {
		return event.m_state->m_map[ 0 ] != '\0' && !event.m_state->m_loading;
	}

	// whether a screen has to close: over a paused map once that or its pause ended, at the menu once a map took over.
	inline bool screen_overtaken( const frame_event_t& event, bool over_map, bool paused ) noexcept {
		if( over_map )
			return !paused || !map_started( event );

		return map_started( event );
	}

	// shows the UI screen and watches frames while it is open, so on_frame
	// can close it; whether it is open now.
	inline bool show_screen( Ui& ui, Events* events, const char* id, void ( *on_frame )( void*, const frame_event_t& ),
	                         void* context ) {
		const bool open = ui.open( id ) || ui.showing( id );
		if( open && events )
			events->add_listener< frame_event_t >( on_frame, context );

		return open;
	}

	// stops watching frames and closes the UI screen when ui is given.
	inline void hide_screen( Ui* ui, Events* events, const char* id, void ( *on_frame )( void*, const frame_event_t& ),
	                         void* context ) {
		if( events )
			events->remove_listener< frame_event_t >( on_frame, context );

		if( ui )
			ui->close( id );
	}

}
