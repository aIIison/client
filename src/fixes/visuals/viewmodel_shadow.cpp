#include "viewmodel_shadow.h"

#include "console.h"

#include <cstring>

namespace p2sr {

	ViewmodelShadow* ViewmodelShadow::m_instance{ };

	namespace {
		// the portal gun's view model, as the engine names the model.
		constexpr const char* portal_gun_view_model{ "models/weapons/v_portalgun.mdl" };
	}

	bool skips_shadow_receiver( sdk::ShadowReceiver_t type, const char* name ) noexcept {
		return type == sdk::ShadowReceiver_t::studio_model && name && std::strcmp( name, portal_gun_view_model ) == 0;
	}

	ViewmodelShadow::~ViewmodelShadow( ) {
		remove( );
	}

	bool ViewmodelShadow::install( const Portal2Interfaces& interfaces ) {
		remove( );

		if( m_instance || !interfaces.model_info( ) )
			return false;

		m_model_info = interfaces.model_info( );
		m_function   = &sdk::CClientShadowMgr::AddShadowToReceiver;

		return installed( );
	}

	void ViewmodelShadow::remove( ) {
		set_enabled( false );
		m_function = { };
	}

	void ViewmodelShadow::set_enabled( bool enabled ) {
		// off.
		if( !enabled ) {
			m_AddShadowToReceiver.remove( );

			if( !m_AddShadowToReceiver.installed( ) && m_instance == this )
				m_instance = nullptr;

			return;
		}

		if( !installed( ) || m_AddShadowToReceiver.installed( ) || ( m_instance && m_instance != this ) )
			return;

		// the hook finds this object through m_instance, so that comes first.
		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		if( !m_AddShadowToReceiver.install< &AddShadowToReceiver >( m_function ) )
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
		const bool       studio = shadow && type == sdk::ShadowReceiver_t::studio_model;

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
