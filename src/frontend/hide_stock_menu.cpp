#include "hide_stock_menu.h"

#include "callback.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "game_state.h"

#include <cstring>

namespace p2sr {

	namespace {

		// the top two levels of vgui's tree are a few dozen panels.
		constexpr std::size_t max_panels{ 128 };

	}

	bool HideStockMenu::supported( ) noexcept {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		return names.engine_vgui_get_panel_slot && names.panel_get_name_slot;
	}

	HideStockMenu::~HideStockMenu( ) {
		remove( );
	}

	bool HideStockMenu::install( Events& events ) {
		if( !supported( ) )
			return false;

		remove( );

		m_events      = &events;
		m_unavailable = false;
		m_frames      = 0;
		events.add_listener< frame_event_t >( member_callback< &HideStockMenu::on_frame >, this );

		return true;
	}

	void HideStockMenu::remove( ) {
		// the panels stay hidden: at shutdown vgui may be gone already. the row turned off shows them on
		// the next frame.
		if( m_events )
			m_events->remove_listeners( this );

		m_events      = nullptr;
		m_panel       = nullptr;
		m_engine_vgui = nullptr;
		m_connected   = false;
		m_hiding      = false;
		m_load_kept   = false;

		for( sdk::VPANEL& panel : m_panels )
			panel = 0;
	}

	bool HideStockMenu::connect( ) noexcept {
		const game::engine_signatures_t& names = game::portal2_engine_signatures( );
		m_panel                                = frontend::find_interface< sdk::IPanel >( names.vgui_module );
		m_engine_vgui                          = frontend::find_interface< sdk::IEngineVGui >( names.engine_module );

		return m_panel && m_engine_vgui;
	}

	bool HideStockMenu::find_panels( ) noexcept {
		// from vgui's root down.
		const sdk::VPANEL root = m_engine_vgui->GetPanel( sdk::IEngineVGui::panel_root );
		if( !root )
			return false;

		// the panels still to look at, and how deep each one is. there is no allocation.
		sdk::VPANEL stack[ max_panels ];
		int         depths[ max_panels ];
		std::size_t top = 0;
		stack[ top ]    = root;
		depths[ top++ ] = 0;

		while( top > 0 ) {
			// is the next one of ours?
			--top;
			const sdk::VPANEL panel = stack[ top ];
			const int         depth = depths[ top ];
			const char*       name  = m_panel->GetName( panel );

			for( std::size_t index = 0; index < panel_count; ++index ) {
				if( !m_panels[ index ] && name && std::strcmp( name, panel_names[ index ] ) == 0 )
					m_panels[ index ] = panel;
			}

			if( depth >= max_depth )
				continue;

			// then the ones below it, down to max_depth.
			const int count = m_panel->GetChildCount( panel );
			for( int index = 0; index < count && top < max_panels; ++index ) {
				const sdk::VPANEL next = m_panel->GetChild( panel, index );
				if( next ) {
					stack[ top ]    = next;
					depths[ top++ ] = depth + 1;
				}
			}
		}

		// did every one turn up?
		for( const sdk::VPANEL panel : m_panels ) {
			if( !panel )
				return false;
		}

		return true;
	}

	void HideStockMenu::show( bool visible ) noexcept {
		if( !m_connected )
			return;

		for( const sdk::VPANEL panel : m_panels ) {
			// the stock code shows its windows again as it opens them, so this checks every frame.
			if( panel && m_panel->IsVisible( panel ) != visible )
				m_panel->SetVisible( panel, visible );
		}
	}

	void HideStockMenu::load_started( bool client_screen ) noexcept {
		if( !m_events )
			return;

		// the client's screen draws over everything, so the panels can stay. hiding them as a load in a map
		// starts would stall the game in that load's first repaint.
		m_load_kept = client_screen;

		// the stock loading screen needs them, and no frame comes before the load ends.
		if( !client_screen && m_hiding ) {
			show( true );
			m_hiding = false;
		}
	}

	void HideStockMenu::on_frame( const frame_event_t& event ) {
		if( m_unavailable || m_load_kept )
			return;

		// a loading or running map keeps the stock loading screen and pause menu.
		const bool in_level = event.m_state && ( event.m_state->m_map[ 0 ] != '\0' || event.m_state->m_loading );
		const bool hide     = m_enabled.load( std::memory_order_relaxed ) && !in_level;

		if( !hide ) {
			if( m_hiding ) {
				show( true );
				m_hiding = false;
			}

			return;
		}

		// the game's interfaces: without them this stays off for good.
		if( !m_connected ) {
			m_connected   = connect( );
			m_unavailable = !m_connected;

			if( !m_connected )
				return;
		}

		// the panels, which the game builds only after its first frames.
		if( !m_panels[ 0 ] || !m_panels[ panel_count - 1 ] ) {
			if( m_frames++ % frontend::find_interval_frames != 0 || !find_panels( ) )
				return;

			console_detail( "[p2sr] hide_stock_menu: found the stock front end\n" );
		}

		show( false );
		m_hiding = true;
	}

}
