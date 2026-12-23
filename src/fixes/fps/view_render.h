#pragma once

#include "fixes_signatures.h"
#include "module.h"

#include <cstddef>

namespace p2sr {

	// one slot of the client's CViewRender vtable, or null unless the vtable is unique and the slot holds the client's
	// own code.
	inline void** view_render_slot( const Module& client, std::ptrdiff_t slot ) noexcept {
		const game::fixes_signatures_t* game = game::fixes( );
		if( !game || !game->view_render )
			return nullptr;

		// CViewRender::Render, whose place in the vtable is known.
		void** const render = client.unique_slot( client.find( game->view_render ) );
		if( !render )
			return nullptr;

		// count from there to the slot asked for.
		void** const target = render + ( slot - game->vmt_view_render );
		return client.contains( Address{ *target } ) ? target : nullptr;
	}

}
