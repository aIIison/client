#include "hide_workshop.h"

#include "abi.h"
#include "console.h"
#include "engine_signatures.h"
#include "frontend_signatures.h"
#include "game_state.h"
#include "interface_factory.h"
#include "module.h"
#include "vmt.h"

#include <cstring>

namespace p2sr {

	namespace {

		// the menu is rebuilt when it reopens, so the tree is checked again
		// now and then; about once a second at 60 fps, and only outside a level.
		constexpr std::uint32_t check_interval_frames{ 60 };

		// the deepest the GameUI tree goes is a handful of levels; the walk
		// keeps its stack on the stack.
		constexpr std::size_t max_panels{ 512 };

		using vpanel_t            = std::uintptr_t;
		using get_panel_fn_t      = vpanel_t( P2SR_THISCALL* )( void* self, int type );
		using set_visible_fn_t    = void( P2SR_THISCALL* )( void* self, vpanel_t panel, bool visible );
		using is_visible_fn_t     = bool( P2SR_THISCALL* )( void* self, vpanel_t panel );
		using child_count_fn_t    = int( P2SR_THISCALL* )( void* self, vpanel_t panel );
		using child_fn_t          = vpanel_t( P2SR_THISCALL* )( void* self, vpanel_t panel, int index );
		using name_fn_t           = const char*(P2SR_THISCALL*)( void* self, vpanel_t panel );
		using create_interface_fn = void*(P2SR_CDECL*)( const char* name, int* code );

		void* create( const char* module_name, const char* version ) noexcept {
			if( !module_name || !version )
				return nullptr;
			const Module module{ module_name };
			const auto   factory = module ? module.export_function< create_interface_fn >( "CreateInterface" ) : nullptr;
			return factory ? factory( version, nullptr ) : nullptr;
		}

	}

	bool HideWorkshop::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.panel_interface && names.engine_vgui_get_panel_slot && names.panel_get_name_slot;
	}

	bool HideWorkshop::is_workshop_panel( const char* name ) noexcept {
		if( !name )
			return false;
		for( const char* candidate : panel_names ) {
			if( std::strcmp( name, candidate ) == 0 )
				return true;
		}
		return false;
	}

	HideWorkshop::~HideWorkshop( ) {
		remove( );
	}

	bool HideWorkshop::install( Events& events ) {
		if( !supported( ) )
			return false;
		remove( );
		m_events      = &events;
		m_connected   = false;
		m_unavailable = false;
		m_frames      = 0;
		m_hidden      = 0;
		events.add_listener< frame_event_t >( &on_frame, this );
		return true;
	}

	void HideWorkshop::remove( ) {
		if( m_events )
			m_events->remove_listeners( this );
		m_events      = nullptr;
		m_panel       = nullptr;
		m_engine_vgui = nullptr;
		m_connected   = false;
	}

	bool HideWorkshop::connect( ) noexcept {
		const game::engine_signatures_t&   engine = game::portal2_engine_signatures( );
		const game::frontend_signatures_t& names  = game::portal2_frontend_signatures( );
		m_panel                                   = create( engine.vgui_module, names.panel_interface );
		m_engine_vgui                             = create( engine.engine_module, "VEngineVGui001" );
		return m_panel && m_engine_vgui;
	}

	// a depth-first walk of the GameUI tree with a fixed stack: no allocation.
	void HideWorkshop::hide_in_tree( ) noexcept {
		const game::frontend_signatures_t& names       = game::portal2_frontend_signatures( );
		const auto                         get_panel   = vfunc< get_panel_fn_t >( m_engine_vgui, static_cast< std::ptrdiff_t >( names.engine_vgui_get_panel_slot ) );
		const auto                         set_visible = vfunc< set_visible_fn_t >( m_panel, static_cast< std::ptrdiff_t >( names.panel_set_visible_slot ) );
		const auto                         is_visible  = vfunc< is_visible_fn_t >( m_panel, static_cast< std::ptrdiff_t >( names.panel_is_visible_slot ) );
		const auto                         child_count = vfunc< child_count_fn_t >( m_panel, static_cast< std::ptrdiff_t >( names.panel_get_child_count_slot ) );
		const auto                         child       = vfunc< child_fn_t >( m_panel, static_cast< std::ptrdiff_t >( names.panel_get_child_slot ) );
		const auto                         get_name    = vfunc< name_fn_t >( m_panel, static_cast< std::ptrdiff_t >( names.panel_get_name_slot ) );

		const vpanel_t root = get_panel( m_engine_vgui, names.gameui_panel_type );
		if( !root )
			return;

		vpanel_t    stack[ max_panels ];
		std::size_t depth = 0;
		stack[ depth++ ]  = root;
		std::size_t seen  = 0;
		while( depth > 0 && seen < max_panels * 8 ) {
			const vpanel_t panel = stack[ --depth ];
			++seen;
			const char* name = get_name( m_panel, panel );
			if( is_workshop_panel( name ) && is_visible( m_panel, panel ) ) {
				set_visible( m_panel, panel, false );
				++m_hidden;
				// rare: only when the menu was (re)built with the panel showing.
				console_print( "[p2sr] hide_workshop: hid %s\n", name );
				continue;
			}

			const int count = child_count( m_panel, panel );
			for( int index = 0; index < count && depth < max_panels; ++index ) {
				const vpanel_t next = child( m_panel, panel, index );
				if( next )
					stack[ depth++ ] = next;
			}
		}
	}

	void HideWorkshop::on_frame( void* context, const frame_event_t& event ) {
		auto* trim = static_cast< HideWorkshop* >( context );
		if( !trim->m_enabled || trim->m_unavailable )
			return;
		if( ++trim->m_frames % check_interval_frames != 0 )
			return;
		// the menu exists only outside a level.
		if( event.m_state && event.m_state->m_map[ 0 ] != '\0' )
			return;

		if( !trim->m_connected ) {
			trim->m_connected   = trim->connect( );
			trim->m_unavailable = !trim->m_connected;
			if( !trim->m_connected )
				return;
		}
		trim->hide_in_tree( );
	}

}
