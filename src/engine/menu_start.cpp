#include "menu_start.h"

namespace p2sr {

	bool MenuStart::queue( const char* name ) {
		if( !name || !name[ 0 ] )
			return false;

		m_name        = name;
		m_pending     = true;
		m_frames      = 0;
		m_menu_frames = 0;

		return true;
	}

	menu_step_t MenuStart::frame( bool at_menu ) noexcept {
		if( !m_pending )
			return menu_step_t::wait;

		m_menu_frames = at_menu ? m_menu_frames + 1 : 0;
		if( m_menu_frames >= 2 ) {
			m_pending = false;
			return menu_step_t::start;
		}

		if( ++m_frames >= max_wait_frames ) {
			m_pending = false;
			return menu_step_t::expired;
		}

		return menu_step_t::wait;
	}

	void MenuStart::clear( ) noexcept {
		m_pending     = false;
		m_frames      = 0;
		m_menu_frames = 0;
	}

}
