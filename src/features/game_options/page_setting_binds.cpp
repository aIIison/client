// a Settings row's bind on the Controls page: cleared, or a key pressed for it.
#include "game_options_screen.h"

#include "settings/setting_binds.h"
#include "text.h"

#include <cstring>

namespace p2sr::game_options {
	// -- the Settings rows' binds --

	bool GameOptionsScreen::clear_setting_bind( const char* command ) {
		const bool done = m_model.clear_command( command );
		if( done )
			publish( );

		return done;
	}

	bool GameOptionsScreen::press_value( settings::bind_kind_t kind, const settings::value_pair_t& pair,
	                                     bool pressed ) {
		const bool done = m_model.press_value( kind, pair, pressed );
		if( done )
			publish( );

		return done;
	}

	bool GameOptionsScreen::capture_setting_bind( const char* command ) {
		// a Settings row's bind, or a custom action's row, which may be new since the rows were made.
		settings::bind_kind_t kind{ };
		std::string           setting;
		if( !settings::parse_setting_bind( command, kind, setting ) ) {
			m_model.refresh( );
			if( m_model.find( command ) < GameOptionsModel::custom_action_base )
				return false;
		}

		// set first: the page's opened event takes it, whenever it comes; a Controls page that shows
		// already takes it now.
		copy_text( m_pending_bind, command );
		if( page_showing( page_t::controls ) && m_page == static_cast< std::int32_t >( page_t::controls ) ) {
			take_pending_bind( );
			publish( );

			return true;
		}

		if( open( page_t::controls ) )
			return true;

		m_pending_bind[ 0 ] = '\0';
		return false;
	}
}
