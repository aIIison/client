#include "viewmodel_shadow.h"

#include "console.h"
#include "fixes_signatures.h"

#include <cstring>

namespace p2sr {

	ViewmodelShadow*                         ViewmodelShadow::m_instance{ };
	std::atomic< ViewmodelShadow::add_fn_t > ViewmodelShadow::m_original{ };

	bool skips_shadow_receiver( int type, const char* name ) noexcept {
		return type == game::shadow_receiver_studio_model && name &&
		       std::strcmp( name, game::portal_gun_view_model ) == 0;
	}

	ViewmodelShadow::~ViewmodelShadow( ) {
		remove( );
	}

	bool ViewmodelShadow::install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces ) {
		remove( );
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || !game || !modules.m_client || !interfaces.model_info( ) || !game->shadow_add_to_receiver )
			return false;

		m_model_info = interfaces.model_info( );
		m_function   = modules.m_client.find( game->shadow_add_to_receiver );

		return installed( );
	}

	void ViewmodelShadow::remove( ) {
		set_enabled( false );
		m_function = { };
	}

	void ViewmodelShadow::set_enabled( bool enabled ) {
		if( !enabled ) {
			// a detour another tool hooked over stays, and so does the
			// original it may still call through.
			if( m_detour.installed( ) && m_detour.remove( ) )
				m_original.store( nullptr, std::memory_order_release );

			if( !m_detour.installed( ) && m_instance == this )
				m_instance = nullptr;

			return;
		}

		const game::fixes_signatures_t* game = game::fixes( );
		if( !installed( ) || m_detour.installed( ) || !game || ( m_instance && m_instance != this ) )
			return;

		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		if( !m_detour.install( m_function.as< void* >( ), game->shadow_add_to_receiver_prologue,
		                       reinterpret_cast< void* >( &AddShadowToReceiver ) ) ) {
			m_instance = nullptr;
			return;
		}

		m_original.store( reinterpret_cast< add_fn_t >( m_detour.trampoline( ) ), std::memory_order_release );
	}

	const char* ViewmodelShadow::model_name( sdk::IClientRenderable* renderable ) const noexcept {
		const void* model = renderable ? renderable->GetModel( ) : nullptr;
		return model ? m_model_info->GetModelName( model ) : nullptr;
	}

	void P2SR_THISCALL_HOOK ViewmodelShadow::AddShadowToReceiver( void* manager P2SR_EDX, std::uint16_t handle,
	                                                              sdk::IClientRenderable* renderable, int type ) {
		const add_fn_t original = m_original.load( std::memory_order_acquire );
		if( !original )
			return;

		// only studio models are named: brush models and static props pass
		// through untouched.
		ViewmodelShadow* shadow = m_instance;
		if( shadow && type == game::shadow_receiver_studio_model &&
		    skips_shadow_receiver( type, shadow->model_name( renderable ) ) ) {
			// one line each time the row goes on, at its first refusal; the
			// game test reads it.
			if( !shadow->m_reported.load( std::memory_order_relaxed ) ) {
				shadow->m_reported.store( true, std::memory_order_relaxed );
				console_detail( "[p2sr] no_viewmodel_shadow: kept a shadow off the portal gun\n" );
			}

			return;
		}

		original( manager, handle, renderable, type );
	}

}
