#include "console.h"

#include <cmath>

// the console's height: the drag on its bottom edge and the setting it is saved in.
namespace p2sr::console {
	void Console::resize_press( float y, float screen, float dp ) {
		if( !( screen > 0.0f ) || !( dp > 0.0f ) )
			return;

		const std::lock_guard lock{ m_mutex };

		// the edge where it shows, held where the mouse took it.
		const float edge = console_height_pixels( m_live_height, screen, dp );
		m_resizing       = true;
		m_resize_screen  = screen;
		m_resize_dp      = dp;
		m_resize_grab    = y - edge;
		m_live_height    = console_height_percent( edge, screen, dp );

		// nothing else is held or open meanwhile.
		m_drag = drag_t::none;
		m_menu = false;
		++m_state_revision;
	}

	void Console::resize_move( float y ) {
		const std::lock_guard lock{ m_mutex };
		if( !m_resizing )
			return;

		m_live_height = console_height_percent( y - m_resize_grab, m_resize_screen, m_resize_dp );
		m_height_pending.store( true, std::memory_order_release );
	}

	void Console::resize_release( ) {
		const std::lock_guard lock{ m_mutex };
		if( !m_resizing )
			return;

		m_resizing    = false;
		m_height_save = true;
		m_height_pending.store( true, std::memory_order_release );
	}

	void Console::resize_reset( ) {
		const std::lock_guard lock{ m_mutex };
		m_resizing     = false;
		m_live_height  = static_cast< float >( default_height );
		m_height_reset = true;
		m_height_pending.store( true, std::memory_order_release );
	}

	// the frame's part: the drag, saved when it ends, and the setting, which the Settings screen may
	// change while the console is open.
	void Console::refresh_height( ) {
		// what the drag did since the last frame.
		height_drag_t drag{ };
		{
			const std::lock_guard lock{ m_mutex };
			drag.m_height   = m_live_height;
			drag.m_resizing = m_resizing;
			drag.m_save     = m_height_save;
			drag.m_reset    = m_height_reset;
			m_height_save   = false;
			m_height_reset  = false;
		}

		// did anything change?
		const float height = stored_height( drag );
		if( height == m_height && drag.m_resizing == m_resizing_shown )
			return;

		m_height         = height;
		m_resizing_shown = drag.m_resizing;
		if( m_sources.m_ui && m_model != invalid_model ) {
			m_sources.m_ui->dirty( m_model, "height" );
			m_sources.m_ui->dirty( m_model, "resizing" );
		}
	}

	// saves what the drag asks for; the height to show, the setting's when that changed.
	float Console::stored_height( const height_drag_t& drag ) {
		if( !m_sources.m_config || m_height_setting == invalid_setting )
			return drag.m_height;

		Config& config = *m_sources.m_config;
		if( drag.m_reset )
			config.set_integer( m_height_setting, default_height );
		else if( drag.m_save )
			config.set_integer( m_height_setting, static_cast< std::int32_t >( std::lround( drag.m_height ) ) );

		// the drag's own height stays shown, not the whole percent saved.
		const std::int32_t stored = config.integer( m_height_setting );
		if( drag.m_save && !drag.m_reset )
			m_height_stored = stored;

		if( stored == m_height_stored )
			return drag.m_height;

		// changed elsewhere: it shows, unless the edge is held.
		m_height_stored = stored;
		if( drag.m_resizing )
			return drag.m_height;

		const std::lock_guard lock{ m_mutex };
		m_live_height = static_cast< float >( stored );

		return m_live_height;
	}
}
