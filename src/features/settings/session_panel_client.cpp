#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/settings_part.h"
#include "cm_maps.h"
#include "menus/pause_screen.h"
#include "open_settings.h"
#include "session_panel.h"
#include "session_tools.h"
#include "takeover/takeover.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"

// what the Session settings panel asks of the client: its editors, the menu under it, and where the player is.
namespace p2sr::settings {

	// it opens over the menu, and holds the in-play tools and the trigger editor.
	void SessionPanel::install( ) {
		// without Settings there are no rows to show, and the menu works without the panel.
		if( !get< OpenSettings >( ).works( ) )
			return;

		sources_t sources{ };

		// what the panel works with.
		sources.m_ui       = &ui( );
		sources.m_events   = &events( );
		sources.m_settings = &client( ).settings( ).m_settings;
		sources.m_context  = &client( );

		// its two editors.
		sources.m_edit_triggers  = component_callback< &triggers::TriggerTools::open_in_level >;
		sources.m_edit_viewsnaps = component_callback< &viewsnaps::ViewsnapsPanel::open_in_level >;

		// what it follows: the menu under it, the mode and where the player is.
		sources.m_active   = component_callback< &pause::PauseScreen::showing >;
		sources.m_run_mode = menus_callback< &MenusPart::in_run_mode >;
		sources.m_practice = component_callback< &SessionPanel::switch_mode >;
		sources.m_where    = component_callback< &SessionPanel::read_where >;

		// the panel, then its tools' rows.
		if( !install( sources ) || !add_tool_rows( client( ) ) )
			fail( "the UI refused its document or data" );
	}

	// which of the panel's sections apply where the player is.
	void SessionPanel::read_where( session_where_t& where ) const {
		const game_state_t& state = client( ).game_state( );
		const cm_map_t*     map   = find_cm_map( state.m_map );

		// coop, a chamber a recorded partner can play, and an online game of the player's own.
		where.m_coop         = cm::coop_map( state.m_map ) || state.m_coop_role != coop_role_t::none;
		where.m_coop_chamber = map && map->m_mode == cm_mode_t::coop;
		where.m_hosting      = state.m_coop_role == coop_role_t::host && !state.m_splitscreen;
		where.m_takeover     = get< takeover::Takeover >( ).running( );

		// the map as its viewsnap route row names it.
		copy_text( where.m_map, state.m_map[ 0 ] ? get< viewsnaps::Viewsnaps >( ).map( ).c_str( ) : "" );
	}

	bool SessionPanel::switch_mode( ) {
		get< pause::PauseScreen >( ).switch_mode( run_mode_t::practice, false );
		return true;
	}
}
