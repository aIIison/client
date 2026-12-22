#pragma once

#include "render/d3d9_api.h"

namespace p2sr {

	// what the partner view and the shadow-depth reuse need from a display
	// layer that hooks the device: a call when IDirect3DDevice9::Reset is
	// about to drop every default-pool resource, and the scaled-view finish
	// that expands a mat_viewportscale picture into its unscaled rect.
	// DisplayAdjustments (display_adjustments.h, #497) implements it, as
	// p2boost's does, and the client hands it to the fixes once it attached
	// (Fixes::attach_display, #511).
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
