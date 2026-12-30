#include "menu_cursor.h"

#include "boards/playback.h"
#include "client.h"
#include "client_callbacks.h"
#include "console/console.h"
#include "loading/loading_screen.h"
#include "ui_backend.h"

namespace p2sr {
	MenuCursor::MenuCursor( ) : SelfAdding{ "menu_cursor", stage_t::loading } {
	}

	// without it the game's own input context hides the OS cursor at the menu.
	void MenuCursor::install( ) {
		if( !install( events( ), component_callback< &MenuCursor::wanted_now >, &client( ) ) )
			fail( "there is no room for its frame listener" );
	}

	bool MenuCursor::wanted_now( ) const {
		if( !UiBackend::instance( ).wants_input( ) )
			return false;

		// a load keeps the game's cursor, unless there is something to click: its Leave button, or the console over it.
		const loading::LoadingScreen& loading = get< loading::LoadingScreen >( );
		const bool                    clicks  = loading.can_leave( ) || get< console::Console >( ).over_loading( );
		if( loading.covering( ) && !clicks )
			return false;

		// so does a demo with its UI or its playback bar hidden, unless it asks "Leave the demo?".
		const boards::PlaybackControls& playback = get< boards::PlaybackControls >( );

		return !playback.bar_out_of_sight( ) || playback.asking( );
	}
}
