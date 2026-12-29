#include "viewmodel_shadow.h"

#include "console.h"
#include "fixes.h"
#include "fps/projected_shadow_cache.h"

#include <cstring>

namespace p2sr {

	ViewmodelShadow* ViewmodelShadow::m_instance{ };

	namespace {
		// the portal gun's view model, as the engine names the model.
		constexpr const char* portal_gun_view_model{ "models/weapons/v_portalgun.mdl" };
	}

	bool skips_shadow_receiver( sdk::ShadowReceiver_t type, const char* name ) noexcept {
		return type == sdk::SHADOW_RECEIVER_STUDIO_MODEL && name && std::strcmp( name, portal_gun_view_model ) == 0;
	}

	ViewmodelShadow::ViewmodelShadow( )
	    : Feature{ "no_viewmodel_shadow",
	               "the portal gun receives no shadows: projected lights and the shadows of things in front of it no "
	               "longer fall on it" } {
		row( "Portal gun", "No shadows on the portal gun",
		     "Draws the portal gun without the shadows that fall on it." );
		off_by_default( );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	ViewmodelShadow::~ViewmodelShadow( ) {
		remove( );
	}

	void ViewmodelShadow::install( ) {
		m_model_info = get< Fixes >( ).interfaces( ).model_info( );
		m_function   = &sdk::CClientShadowMgr::AddShadowToReceiver;

		if( !m_model_info || !m_function )
			fail( sdk::CClientShadowMgr::AddShadowToReceiver.signature( ).ported( )
			          ? "the shadow manager's AddShadowToReceiver or the model names weren't found on this build; the "
			            "portal gun takes shadows as the game has it"
			          : "not ported to this OS yet; the portal gun takes shadows as the game has it" );
	}

	void ViewmodelShadow::remove( ) {
		unhook( );
		m_function = { };
	}

	void ViewmodelShadow::set_enabled( bool on ) {
		if( on )
			hook( );
		else
			unhook( );

		// shadows already on the portal gun come off when they are next built, which the cache would skip while
		// nothing else changed.
		get< ProjectedShadowCache >( ).invalidate_all( );
	}

	void ViewmodelShadow::hook( ) {
		if( m_AddShadowToReceiver.installed( ) )
			return;

		// the hook finds this object through m_instance, so that comes first.
		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		if( !m_AddShadowToReceiver.install< &AddShadowToReceiver >( m_function ) )
			m_instance = nullptr;
	}

	void ViewmodelShadow::unhook( ) {
		m_AddShadowToReceiver.remove( );

		if( !m_AddShadowToReceiver.installed( ) && m_instance == this )
			m_instance = nullptr;
	}

	const char* ViewmodelShadow::model_name( sdk::IClientRenderable* renderable ) const noexcept {
		const void* model = renderable ? renderable->GetModel( ) : nullptr;
		return model ? m_model_info->GetModelName( model ) : nullptr;
	}

	void ViewmodelShadow::AddShadowToReceiver( sdk::CClientShadowMgr* manager, std::uint16_t handle,
	                                           sdk::IClientRenderable* renderable, sdk::ShadowReceiver_t type ) {
		// only studio models have their name looked up. brush models and static props pass through.
		ViewmodelShadow* shadow = m_instance;
		const bool       studio = shadow && type == sdk::SHADOW_RECEIVER_STUDIO_MODEL;

		if( !studio || !skips_shadow_receiver( type, shadow->model_name( renderable ) ) ) {
			m_AddShadowToReceiver.original( manager, handle, renderable, type );
			return;
		}

		// refused: one line for the first one since the row went on, which the game test reads.
		if( !shadow->m_reported.load( std::memory_order_relaxed ) ) {
			shadow->m_reported.store( true, std::memory_order_relaxed );
			console_detail( "[p2sr] no_viewmodel_shadow: kept a shadow off the portal gun\n" );
		}
	}

}
