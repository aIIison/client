#pragma once

// the crosshair in a game made here.

#include "bridge/engine_bridge.h"
#include "config.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "hud/crosshair.h"
#include "private_member.h"
#include "settings/open_settings.h"
#include "world/world_draw.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr::tests {
	using crosshair::Crosshair;
	using crosshair::quickhud_state_t;

	// -- what Settings and the crosshair show --

	inline char ( settings::SettingsScreen::*g_preview )[ 64 ]{ };
	inline std::int32_t settings::SettingsScreen::* g_preview_width{ };

	using picture_row_t = Crosshair::picture_row_view_t;

	inline std::array< picture_row_t, ( crosshair::max_picture_layers + 2 ) * crosshair::split_slots > Crosshair::* g_picture_rows{ };
	inline std::size_t Crosshair::* g_picture_row_count{ };

	template struct private_member_t< g_preview, &settings::SettingsScreen::m_preview >;
	template struct private_member_t< g_preview_width, &settings::SettingsScreen::m_preview_width >;
	template struct private_member_t< g_picture_rows, &Crosshair::m_rows >;
	template struct private_member_t< g_picture_row_count, &Crosshair::m_row_count >;

	struct crosshair_rig_t {
		TestClient    m_client;
		FakeDisplay   m_display{ m_client.client( ) };
		FakeGame&     m_game{ m_client.game( ) };
		game_state_t& m_state{ m_game.m_state };
		Config&       m_config{ m_client.config( ) };
		WorldDraw&    m_draw{ m_client.client( ).game( ).world_draw( ) };
		Crosshair&    m_crosshair{ m_client.get< Crosshair >( ) };

		crosshair_rig_t( ) {
			set_window_height( 1080.0f );
		}

		// with both rows off.
		bool install( ) {
			switch_rows( false, false );
			return m_client.start< Crosshair, crosshair::CustomQuickhud >( );
		}

		// the client's own styles, which most tests are about; the game's are the default.
		bool install_own_styles( ) {
			return install( ) && m_config.set_text( m_config.find( crosshair::style_setting ), "classic" ) &&
			       m_config.set_text( m_config.find( crosshair::quickhud_style_setting ), "brackets" );
		}

		// the two rows in Settings.
		void switch_rows( bool crosshair, bool indicator ) {
			feature_values_t& rows = m_client.client( ).features( );

			rows[ static_cast< std::size_t >( Crosshair::which( ) ) ]                 = crosshair;
			rows[ static_cast< std::size_t >( crosshair::CustomQuickhud::which( ) ) ] = indicator;
			m_client.client( ).apply_enabled_state( );
		}

		void set_window_height( float height ) {
			m_game.m_view = { { }, height * 16.0f / 9.0f, height };
		}

		void frame( ) {
			m_client.frame( );
		}

		// the preview's source, as Settings shows it, and how wide it is there.
		std::string preview( ) const {
			return m_client.get< settings::OpenSettings >( ).screen( ).*g_preview;
		}

		std::int32_t preview_width( ) const {
			return m_client.get< settings::OpenSettings >( ).screen( ).*g_preview_width;
		}

		// the pictures that the HUD's document draws now.
		std::vector< picture_row_t > picture_rows( ) const {
			const auto& rows = m_crosshair.*g_picture_rows;
			return { rows.begin( ), rows.begin( ) + static_cast< std::ptrdiff_t >( m_crosshair.*g_picture_row_count ) };
		}
	};
}
