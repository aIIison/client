#pragma once

#include "render/d3d9_api.h"

namespace p2sr {
	// what the partner view and the shadow-depth reuse need from DisplayAdjustments, which
	// hooks the device: a call when IDirect3DDevice9::Reset is about to drop every default-pool
	// resource, and the expansion of a scaled view into its slot.
	class DisplayHooks {
	public:
		using reset_listener_fn_t = void ( * )( void* context );

		virtual bool add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept = 0;
		virtual void remove_reset_listener( void* context ) noexcept                            = 0;
		virtual void finish_scaled_view( IDirect3DDevice9* device, const RECT& destination )    = 0;

	protected:
		~DisplayHooks( ) = default;
	};
}
