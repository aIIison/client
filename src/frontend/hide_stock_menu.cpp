#include "hide_stock_menu.h"

#include "abi.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "game_state.h"
#include "vmt.h"

#include <cstring>

namespace p2sr {

	namespace {

		// until both panels exist (the GameUI tree is built after the first
		// frames), they are looked for about once a second at 60 fps.
		constexpr std::uint32_t find_interval_frames{ 60 };

		// the top two levels of vgui's tree are a few dozen panels; the walk
		// keeps its stack on the stack.
		constexpr std::size_t max_panels{ 128 };

		using vpanel_t         = std::uintptr_t;
		using get_panel_fn_t   = vpanel_t( P2SR_THISCALL* )( void* self, int type );
		using set_visible_fn_t = void( P2SR_THISCALL* )( void* self, vpanel_t panel, bool visible );
		using is_visible_fn_t  = bool( P2SR_THISCALL* )( void* self, vpanel_t panel );
		using child_count_fn_t = int( P2SR_THISCALL* )( void* self, vpanel_t panel );
		using child_fn_t       = vpanel_t( P2SR_THISCALL* )( void* self, vpanel_t panel, int index );
		using name_fn_t        = const char*(P2SR_THISCALL*)( void* self, vpanel_t panel );

		template < typename fn_t >
		fn_t panel_call( void* panel, std::size_t slot ) noexcept {
			return vfunc< fn_t >( panel, static_cast< std::ptrdiff_t >( slot ) );
		}

	}

	bool HideStockMenu::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.panel_interface && names.engine_vgui_get_panel_slot && names.panel_get_name_slot;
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
		events.add_listener< frame_event_t >( &on_frame, this );
		return true;
	}

	void HideStockMenu::remove( ) {
		// the panels aren't shown again here: at shutdown vgui may already be
		// gone. turning the row off (set_enabled) shows them on the next frame.
		if( m_events )
			m_events->remove_listeners( this );
		m_events      = nullptr;
		m_panel       = nullptr;
		m_engine_vgui = nullptr;
		m_connected   = false;
		m_hiding      = false;
		m_load_hidden = false;
		for( vpanel_t& panel : m_panels )
			panel = 0;
	}

	bool HideStockMenu::connect( ) noexcept {
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		m_panel                                   = frontend::create_interface( engine.vgui_module, names.panel_interface );
		m_engine_vgui                             = frontend::create_interface( engine.engine_module, frontend::engine_vgui_interface );
		return m_panel && m_engine_vgui;
	}

	// the panels by name in the top max_depth levels below the root, with a
	// fixed stack: no allocation. true once every one is found.
	bool HideStockMenu::find_panels( ) noexcept {
		const game::frontend_signatures_t& names       = game::portal2_frontend_signatures( );
		const auto                         get_panel   = panel_call< get_panel_fn_t >( m_engine_vgui, names.engine_vgui_get_panel_slot );
		const auto                         child_count = panel_call< child_count_fn_t >( m_panel, names.panel_get_child_count_slot );
		const auto                         child       = panel_call< child_fn_t >( m_panel, names.panel_get_child_slot );
		const auto                         get_name    = panel_call< name_fn_t >( m_panel, names.panel_get_name_slot );

		const vpanel_t root = get_panel( m_engine_vgui, names.gameui_panel_type );
		if( !root )
			return false;

		vpanel_t    stack[ max_panels ];
		int         depths[ max_panels ];
		std::size_t top = 0;
		stack[ top ]    = root;
		depths[ top++ ] = 0;
		while( top > 0 ) {
			--top;
			const vpanel_t panel = stack[ top ];
			const int      depth = depths[ top ];
			const char*    name  = get_name( m_panel, panel );
			for( std::size_t index = 0; index < panel_count; ++index ) {
				if( !m_panels[ index ] && name && std::strcmp( name, panel_names[ index ] ) == 0 )
					m_panels[ index ] = panel;
			}
			if( depth >= max_depth )
				continue;

			const int count = child_count( m_panel, panel );
			for( int index = 0; index < count && top < max_panels; ++index ) {
				const vpanel_t next = child( m_panel, panel, index );
				if( next ) {
					stack[ top ]    = next;
					depths[ top++ ] = depth + 1;
				}
			}
		}

		for( const vpanel_t panel : m_panels ) {
			if( !panel )
				return false;
		}
		return true;
	}

	void HideStockMenu::show( bool visible ) noexcept {
		if( !m_connected )
			return;
		const game::frontend_signatures_t& names       = game::portal2_frontend_signatures( );
		const auto                         set_visible = panel_call< set_visible_fn_t >( m_panel, names.panel_set_visible_slot );
		const auto                         is_visible  = panel_call< is_visible_fn_t >( m_panel, names.panel_is_visible_slot );
		for( const vpanel_t panel : m_panels ) {
			// the stock code shows its windows again as it opens them, so this checks every frame.
			if( panel && is_visible( m_panel, panel ) != visible )
				set_visible( m_panel, panel, visible );
		}
	}

	// connected, with both panels found. until they exist they are looked
	// for about once a second, or now when search_now.
	bool HideStockMenu::ready( bool search_now ) noexcept {
		if( m_unavailable )
			return false;
		if( !m_connected ) {
			m_connected   = connect( );
			m_unavailable = !m_connected;
			if( !m_connected )
				return false;
		}
		if( m_panels[ 0 ] && m_panels[ panel_count - 1 ] )
			return true;
		if( ( m_frames++ % find_interval_frames != 0 && !search_now ) || !find_panels( ) )
			return false;

		console_print( "[p2sr] hide_stock_menu: found the stock front end\n" );
		return true;
	}

	void HideStockMenu::load_started( bool client_screen ) noexcept {
		if( !m_events )
			return;

		m_load_hidden = client_screen;
		if( client_screen ) {
			if( ready( true ) ) {
				show( false );
				m_hiding = true;
			}
		} else if( m_hiding ) {
			// frames don't run during the load, so this is the only chance
			// to show the stock loading screen.
			show( true );
			m_hiding = false;
		}
	}

	void HideStockMenu::on_frame( void* context, const frame_event_t& event ) {
		auto* trim = static_cast< HideStockMenu* >( context );
		if( trim->m_unavailable )
			return;

		// a running map keeps the pause menu; a map that loads keeps the
		// stock loading screen, unless the client's own covers the load.
		const bool in_level = event.m_state && ( event.m_state->m_map[ 0 ] != '\0' || event.m_state->m_loading );
		const bool hide     = ( trim->m_enabled.load( std::memory_order_relaxed ) && !in_level ) || trim->m_load_hidden;
		if( !hide ) {
			if( trim->m_hiding ) {
				trim->show( true );
				trim->m_hiding = false;
			}
			return;
		}

		if( !trim->ready( false ) )
			return;

		trim->show( false );
		trim->m_hiding = true;
	}

}
