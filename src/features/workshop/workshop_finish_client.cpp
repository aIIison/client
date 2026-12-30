#include "workshop_finish.h"

#include "client.h"
#include "client_callbacks.h"
#include "coop/workshop_partner.h"
#include "local_maps.h"
#include "map_files.h"
#include "menus/game_menu.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "text.h"
#include "workshop_screen.h"

#include <cstdio>

// what the panel at a workshop map's end asks of the client.
namespace p2sr::workshop {
	void FinishScreen::install( ) {
		finish_actions_t actions{ };
		get< menu::GameMenu >( ).pause_behind( actions );

		// its buttons.
		actions.m_restart   = component_callback< &FinishScreen::restart_map >;
		actions.m_leave     = component_callback< &FinishScreen::leave_map >;
		actions.m_read_next = component_callback< &FinishScreen::find_next >;
		actions.m_next      = component_callback< &FinishScreen::play_next >;
		actions.m_names     = get< LocalMaps >( ).names( );

		install( actions );
	}

	// the panel may still hold the pause.
	bool FinishScreen::restart_map( ) {
		return get< restart::Restart >( ).request_checked( restart::restart_t::resume_and_reload );
	}

	// a map started from the page goes back to it, any other to the main menu.
	bool FinishScreen::leave_map( ) {
		const bool to_page = from_page( );

		return get< menu::GameMenu >( ).leave_map( ) && ( !to_page || get< WorkshopScreen >( ).open_after_leaving( ) );
	}

	void FinishScreen::find_next( next_map_t& next ) const {
		if( client( ).game_state( ).m_coop_role == coop_role_t::guest ) {
			copy_text( next.m_note, "Your host picks the next map." );
			return;
		}

		if( !from_page( ) )
			return;

		bool               more{ };
		const map_t* const map = get< WorkshopScreen >( ).next( more );

		if( more )
			copy_text( next.m_note, "The list goes on: press Back and scroll down to load more maps." );

		if( !map )
			return;

		next.m_here = !map->m_file.empty( );

		if( !next.m_here )
			std::snprintf( next.m_note, sizeof( next.m_note ), "The next map isn't on this PC yet: %.120s",
			               map->m_name.c_str( ) );
		else if( client( ).game_state( ).online_host( ) )
			ask_partner( *map, next );
	}

	// it starts for both only when the partner has it too.
	void FinishScreen::ask_partner( const map_t& map, next_map_t& next ) const {
		const std::uint64_t number = map_number( map.m_file.c_str( ) );
		const char*         note{ };

		switch( get< coop::WorkshopPartner >( ).partner_has( number ) ) {
		case coop::partner_map_t::here:
			return;
		case coop::partner_map_t::unknown:
			note = "Asking whether your partner has the next map";
			break;
		case coop::partner_map_t::missing:
			note = "Press Back and play the next map from the lobby, your partner doesn't have it yet";
			break;
		case coop::partner_map_t::no_client:
			note = "Press Back and start the next map from the lobby, your partner plays without this client";
			break;
		}

		next.m_here = false;
		std::snprintf( next.m_note, sizeof( next.m_note ), "%s: %.80s", note, map.m_name.c_str( ) );
	}

	bool FinishScreen::play_next( ) {
		bool               more{ };
		const map_t* const map = get< WorkshopScreen >( ).next( more );

		return map && get< preflight::PreflightScreen >( ).start_checked(
		                  component_callback< &WorkshopScreen::start_next_map >, map->m_file.c_str( ) );
	}

	bool FinishScreen::from_page( ) const {
		return get< WorkshopScreen >( ).played( client( ).game_state( ).m_map );
	}
}
