#include "vgui_screen_shadow_skip.h"

#include "client/globals.h"
#include "fixes.h"

#include <cstring>

namespace p2sr {

	bool vgui_shadow_skip_map( const char* map ) noexcept {
		return map && ( std::strcmp( map, "mp_coop_lobby_3" ) == 0 || std::strcmp( map, "mp_coop_lobby_2" ) == 0 );
	}

	VguiScreenShadowSkip* VguiScreenShadowSkip::m_instance{ };

	VguiScreenShadowSkip::VguiScreenShadowSkip( )
	    : Feature{ "vgui_shadow_skip", "keep in-world VGUI screens out of shadow-depth maps" } {
		row( "Rendering", "No shadows from in-world screens",
		     "Leaves in-world screens out of shadow drawing in the coop hub, the only map where it matters." );
		performance( "performance_rendering" );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	VguiScreenShadowSkip::~VguiScreenShadowSkip( ) {
		remove( );
	}

	void VguiScreenShadowSkip::install( ) {
		m_current_view_id = &sdk::g_CurrentViewID;
		m_instance        = this;

		// DrawModel is in one method table only: C_VGuiScreen's, as a renderable.
		if( !m_current_view_id || !m_DrawModel.install_in_table< &DrawModel >( &sdk::C_VGuiScreen::DrawModel,
		                                                                       get< Fixes >( ).modules( ).m_client ) ) {
			fail( "vgui-screen shadow-skip signature mismatch" );
			return;
		}

		listen< &VguiScreenShadowSkip::on_map_loaded >( );
	}

	void VguiScreenShadowSkip::remove( ) {
		m_DrawModel.remove( );
		m_current_view_id = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void VguiScreenShadowSkip::on_map_loaded( const map_loaded_event_t& event ) {
		m_map_allowed.store( vgui_shadow_skip_map( event.m_map ), std::memory_order_relaxed );
	}

	std::string VguiScreenShadowSkip::detail( ) const {
		return std::to_string( m_skipped.load( std::memory_order_relaxed ) ) + " draws skipped, " +
		       ( map_allowed( ) ? "acting on this map" : "idle: acts only in the co-op hub" );
	}

	int VguiScreenShadowSkip::DrawModel( sdk::IClientRenderable* renderable, int flags, const void* instance ) {
		VguiScreenShadowSkip* skip = m_instance;
		const bool            acts = skip && skip->on( ) && skip->map_allowed( );

		// a depth-only pass can't use the painted panel: report nothing drawn, exactly as the stock method does for an
		// inactive screen.
		if( acts && skip->m_current_view_id && *skip->m_current_view_id == sdk::VIEW_SHADOW_DEPTH_TEXTURE ) {
			skip->m_skipped.fetch_add( 1, std::memory_order_relaxed );
			return 0;
		}

		return m_DrawModel.original( renderable, flags, instance );
	}

}
