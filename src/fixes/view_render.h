#pragma once

#include "fixes_signatures.h"
#include "module.h"

#include <cstddef>

namespace p2sr {

	// one slot of client.dll's CViewRender vtable, found through
	// CViewRender::Render (slot vmt_view_render), or null unless the vtable is
	// unique and the slot points into client.dll.
	inline void** view_render_slot( const Module& client, std::ptrdiff_t slot ) noexcept {
		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->view_render )
			return nullptr;

		void** const render = client.unique_slot( client.find( game->view_render ) );
		if( !render )
			return nullptr;

		void** const target = render + ( slot - game->vmt_view_render );
		return client.contains( Address{ *target } ) ? target : nullptr;
	}

}
