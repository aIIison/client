#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// whether no_viewmodel_shadow keeps a shadow off one receiver: a studio
	// model named the portal gun's view model. name may be null.
	bool skips_shadow_receiver( int type, const char* name ) noexcept;

	// no_viewmodel_shadow: the portal gun (its view model,
	// models/weapons/v_portalgun.mdl) receives no shadows: projected
	// lights' and the render-to-texture shadows of things in front of it no
	// longer fall on it. The client's shadow manager adds each shadow to
	// every receiver it touches through AddShadowToReceiver; while the row
	// is on that function is detoured and refuses the portal gun. Off, the
	// detour is taken out again, so nothing runs. Only this client's view
	// changes. Everything on the game thread.
	class ViewmodelShadow {
	public:
		ViewmodelShadow( ) = default;
		~ViewmodelShadow( );
		ViewmodelShadow( const ViewmodelShadow& )            = delete;
		ViewmodelShadow& operator=( const ViewmodelShadow& ) = delete;

		// finds the function and the model info; detours nothing until
		// set_enabled( true ). false when a signature isn't on this OS or
		// doesn't match.
		bool install( const portal2_modules_t& modules, const Portal2Interfaces& interfaces );
		void remove( );

		// on detours the function, off takes the detour out.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_function );
		}

		bool enabled( ) const noexcept {
			return m_detour.installed( );
		}

	private:
		using add_fn_t = void( P2SR_THISCALL* )( void* manager, std::uint16_t handle,
		                                         sdk::IClientRenderable* renderable, int type );

		static void P2SR_THISCALL_HOOK AddShadowToReceiver( void* manager P2SR_EDX, std::uint16_t handle,
		                                                    sdk::IClientRenderable* renderable, int type );

		// the name of the renderable's model; null without a model.
		const char* model_name( sdk::IClientRenderable* renderable ) const noexcept;

		static ViewmodelShadow*        m_instance;
		static std::atomic< add_fn_t > m_original;

		Address                 m_function;
		sdk::IVModelInfoClient* m_model_info{ };
		Detour                  m_detour;
		std::atomic_bool        m_reported{ };  // the first refused shadow since the row went on was logged
	};

}
