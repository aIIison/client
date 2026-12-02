#pragma once

#include "d3d9_api.h"

namespace p2sr {

	// what the partner view and the shadow-depth reuse need from a display
	// layer that hooks the device: a call when IDirect3DDevice9::Reset is
	// about to drop every default-pool resource, and the scaled-view finish
	// that expands a mat_viewportscale picture into its unscaled rect.
	// DisplayAdjustments (display_adjustments.h, #497) implements it, as
	// p2boost's does. the fixes still take a null DisplayHooks until #511 hands
	// it over, and leave out exactly what needs it (partner_view_fps's picture
	// reuse, the depth reuse's reset invalidation).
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
