#pragma once

#include "client.h"
#include "fullgame/fullgame_hud.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "subtitles/subtitle_hud.h"
#include "subtitles/subtitles.h"
#include "takeover/takeover_hud.h"
#include "viewsnaps/viewsnap_hud.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the HUD, its elements and layout editor, and the custom crosshair.
	struct HudPart {
		explicit HudPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_hud( );
		void install_subtitles( );
		void enable_subtitles( bool enabled );
		void install_editor( );
		void install_crosshair( );
		void add_commands( );

		// -- the HUD --

		bool               start_hud( );
		hud::hud_sources_t hud_sources( );

		bool           pause_menu_up( );
		player_state_t demo_player( ) const;
		std::size_t    take_latencies( bool delay, bool render, latency_reading_t* out, std::size_t max );

		// -- the layout editor, from Settings, the pause menu or p2sr_hud_edit --

		// the screens that would cover the HUD close while it is open, and come back when it closes.
		bool open_hud_editor( );
		void edit_layout( std::int32_t );  // its row's button
		void open_crosshair_folder( std::int32_t );
		void close_covering_screens( );
		void hud_editor_closed( bool );

		// -- the custom crosshair --

		crosshair::crosshair_sources_t crosshair_sources( ) const;

		// the stock crosshair as the custom one leaves it: its dots and brackets hidden under the
		// custom ones, its size row in 1080p pixels with Scale with resolution.
		void update_stock_crosshair( );

		bool  held_portal_gun( std::int32_t slot, crosshair::quickhud_state_t& out ) const;
		float window_height( ) const;
		bool  game_draws_crosshair( std::int32_t slot ) const;
		bool  quickinfo_on( ) const;
		void  set_crosshair_preview( const char* picture );
		bool  settings_open( ) const;

		Client* m_client{ };

		hud::Hud               m_hud;
		bool                   m_pause_menu_up{ };
		fullgame::FullgameHud  m_fullgame_hud;
		viewsnaps::ViewsnapHud m_viewsnap_hud;
		takeover::TakeoverHud  m_takeover_hud;
		subtitles::SubtitleHud m_subtitle_hud;
		subtitles::Subtitles   m_subtitles;

		// the layout editor, and which screens it closed and brings back.
		hud::HudEditor m_hud_editor;
		bool           m_reopen_menu{ };
		bool           m_reopen_pause{ };
		bool           m_reopen_settings{ };
		bool           m_reopen_checklist{ };

		// the custom crosshair and portal indicator, in place of the stock parts fixes/ hides.
		crosshair::Crosshair m_crosshair;
	};

	// a callback that calls the HUD: hud_callback< &HudPart::open_hud_editor >.
	template < auto... path >
	inline constexpr auto hud_callback = member_callback< &Client::hud, path... >;

}
