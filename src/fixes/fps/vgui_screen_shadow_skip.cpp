#include "vgui_screen_shadow_skip.h"

#include "client/globals.h"

#include <cstring>

namespace p2sr {

	bool vgui_shadow_skip_map( const char* map ) noexcept {
		return map && ( std::strcmp( map, "mp_coop_lobby_3" ) == 0 || std::strcmp( map, "mp_coop_lobby_2" ) == 0 );
	}

	VguiScreenShadowSkip* VguiScreenShadowSkip::m_instance{ };

	VguiScreenShadowSkip::~VguiScreenShadowSkip( ) {
		remove( );
	}

	bool VguiScreenShadowSkip::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		m_current_view_id = &sdk::g_CurrentViewID;
		if( !m_current_view_id )
			return false;

		m_instance = this;

		// DrawModel is in one method table only: C_VGuiScreen's, as a renderable.
		if( !m_DrawModel.install_in_table< &DrawModel >( &sdk::C_VGuiScreen::DrawModel, modules.m_client ) ) {
			m_instance        = nullptr;
			m_current_view_id = nullptr;

			return false;
		}

		return true;
	}

	void VguiScreenShadowSkip::remove( ) {
		m_DrawModel.remove( );
		m_enabled.store( false, std::memory_order_relaxed );
		m_current_view_id = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	int VguiScreenShadowSkip::DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance ) {
		VguiScreenShadowSkip* skip = m_instance;
		const bool            acts = skip && skip->enabled( ) && skip->map_allowed( );

		// a depth-only pass can't use the painted panel: report nothing drawn, exactly as the stock method does for an
		// inactive screen.
		if( acts && skip->m_current_view_id && *skip->m_current_view_id == sdk::view_shadow_depth_texture ) {
			skip->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return 0;
		}

		return m_DrawModel.original( renderable, flags, instance );
	}

}
