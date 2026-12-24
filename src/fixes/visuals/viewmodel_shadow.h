#pragma once

#include "client/renderable.h"
#include "client/shadow_manager.h"
#include "engine/models.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// whether no_viewmodel_shadow keeps a shadow off this receiver: a studio model with the name of the
	// portal gun's view model. name may be null.
	bool skips_shadow_receiver( sdk::ShadowReceiver_t type, const char* name ) noexcept;

	// no_viewmodel_shadow: no shadow falls on the portal gun. the client's shadow manager gives each shadow to what it
	// touches through AddShadowToReceiver; while the row is on, that function is hooked and refuses the portal gun.
	// only this client's view changes. game thread only.
	class ViewmodelShadow {
	public:
		ViewmodelShadow( ) = default;
		~ViewmodelShadow( );
		ViewmodelShadow( const ViewmodelShadow& )            = delete;
		ViewmodelShadow& operator=( const ViewmodelShadow& ) = delete;

		// finds the function and the model info, but hooks nothing until set_enabled( true ). false when the signature
		// isn't on this OS or doesn't match.
		bool install( const Portal2Interfaces& interfaces );
		void remove( );

		// on hooks the function, off takes the hook out.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_function );
		}

		bool enabled( ) const noexcept {
			return m_AddShadowToReceiver.installed( );
		}

	private:
		using add_shadow_hook_t =
		    Hook< void( sdk::CClientShadowMgr*, std::uint16_t, sdk::IClientRenderable*, sdk::ShadowReceiver_t ) >;

		static void AddShadowToReceiver( sdk::CClientShadowMgr* manager, std::uint16_t handle,
		                                 sdk::IClientRenderable* renderable, sdk::ShadowReceiver_t type );

		// the name of the renderable's model, or null without one.
		const char* model_name( sdk::IClientRenderable* renderable ) const noexcept;

		static ViewmodelShadow* m_instance;

		static inline add_shadow_hook_t m_AddShadowToReceiver;

		add_shadow_hook_t::address_t m_function;
		sdk::IVModelInfoClient*      m_model_info{ };
		std::atomic_bool             m_reported{ };  // the first refused shadow since the row went on was logged
	};

}
