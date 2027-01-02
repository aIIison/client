#include "workshop_finish.h"

#include "challenge_mode/cm_bind.h"
#include "client.h"
#include "client_callbacks.h"
#include "coop/workshop_partner.h"
#include "demos/demo_rows.h"
#include "local_maps.h"
#include "map_files.h"
#include "menus/game_menu.h"
#include "menus/screen_shared.h"
#include "run/preflight_screen.h"
#include "run/restart.h"
#include "screen_input.h"
#include "text.h"
#include "ui_bind.h"
#include "workshop_screen.h"

#include <cstdint>
#include <cstdio>

// the panel at a workshop map's end: what it says, and what its buttons and keys do.
namespace p2sr::workshop {
	void build_finish( const result_t& result, finish_view_t& view ) {
		view             = { };
		view.m_can_go_on = result.m_can_go_on;
		copy_text( view.m_name, demos::map_display_name( result.m_map ) );

		// why doesn't it count? the save comes after what a player can turn off.
		const char* why = cm::not_counted_reason( false, result.m_not_legal );
		const char* fix = cm::not_counted_fix( false, result.m_not_legal );

		if( !why && result.m_from_save ) {
			why = "the map was loaded from a save";
			fix = "Restart to time the whole map";
		}

		cm::build_result( result.m_ticks, result.m_previous_pb, result.m_saved, why, fix, view );
	}

	FinishScreen::FinishScreen( ) : Screen{ screen_id } {
		needs< WorkshopScreen >( );
	}

	FinishScreen::~FinishScreen( ) {
		remove( );
	}

	void FinishScreen::bind_values( model_binder_t& bind ) {
		cm::bind_result( bind, m_view );
		bind.value( "name", m_view.m_name );
		bind.value( "can_go_on", m_view.m_can_go_on );
		bind.value( "has_next", m_view.m_has_next );
		bind.value( "next_note", m_view.m_next_note );

		bind.event< &FinishScreen::key >( "key" );
		bind.event< &FinishScreen::restart >( "restart" );
		bind.event< &FinishScreen::next >( "next" );
		bind.event< &FinishScreen::back >( "back" );
		bind.event< &FinishScreen::keep_playing >( "close" );
	}

	void FinishScreen::remove( ) {
		Screen::remove( );
		m_pause = { };
	}

	bool FinishScreen::open( const result_t& result ) {
		if( !installed( ) )
			return false;

		// what it says, and whether there is a map to go on to.
		build_finish( result, m_view );
		copy_text( m_view.m_name, get< LocalMaps >( ).names( ).shown( result.m_map ) );
		read_next( );
		publish( );

		return Screen::open( );
	}

	// what the map does after its end, such as leaving, waits behind it.
	void FinishScreen::prepare( bool ) {
		pause_actions_t pause{ };
		get< menu::GameMenu >( ).pause_behind( pause );
		m_pause.hold( pause );
	}

	void FinishScreen::keep_playing( ) {
		if( m_view.m_can_go_on )
			close( );
	}

	void FinishScreen::closing( ) {
		m_pause.let_go( );
	}

	void FinishScreen::notice( const char* text ) {
		ui( ).toast( text, toast_t::info );
	}

	// -- the next map --

	void FinishScreen::read_next( ) {
		m_view.m_has_next       = false;
		m_view.m_next_note[ 0 ] = '\0';

		if( client( ).game_state( ).m_coop_role == coop_role_t::guest ) {
			copy_text( m_view.m_next_note, "Your host picks the next map." );
			return;
		}

		if( !from_page( ) )
			return;

		bool               more{ };
		const map_t* const map = get< WorkshopScreen >( ).next( more );

		if( more )
			copy_text( m_view.m_next_note, "The list goes on: press Back and scroll down to load more maps." );

		if( !map )
			return;

		m_view.m_has_next = !map->m_file.empty( );

		if( !m_view.m_has_next )
			std::snprintf( m_view.m_next_note, sizeof( m_view.m_next_note ), "The next map isn't on this PC yet: %.120s",
			               map->m_name.c_str( ) );
		else if( client( ).game_state( ).online_host( ) )
			ask_partner( *map );
	}

	// it starts for both only when the partner has it too.
	void FinishScreen::ask_partner( const map_t& map ) {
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

		m_view.m_has_next = false;
		std::snprintf( m_view.m_next_note, sizeof( m_view.m_next_note ), "%s: %.80s", note, map.m_name.c_str( ) );
	}

	void FinishScreen::next_changed( ) {
		if( !showing( ) )
			return;

		read_next( );
		publish( );
	}

	bool FinishScreen::from_page( ) const {
		return get< WorkshopScreen >( ).played( client( ).game_state( ).m_map );
	}

	bool FinishScreen::play_next( ) {
		bool               more{ };
		const map_t* const map = get< WorkshopScreen >( ).next( more );

		return map && get< preflight::PreflightScreen >( ).start_checked(
		                  component_callback< &WorkshopScreen::start_next_map >, map->m_file.c_str( ) );
	}

	// -- what it does --

	void FinishScreen::key( std::int32_t key ) {
		switch( key ) {
		case ui_key::r:
		case ui_key::enter:
		case ui_key::numpad_enter:
			restart( );
			break;
		case ui_key::n:
			next( );
			break;
		case ui_key::b:
			back( );
			break;
		case ui_key::escape:
			keep_playing( );
			break;
		default:
			break;
		}
	}

	void FinishScreen::restart( ) {
		// over a black picture it stays with its pause until the map goes: the pre-run check may hold the restart, and be
		// cancelled.
		if( m_view.m_can_go_on )
			close( );

		// the panel may still hold the pause.
		if( !get< restart::Restart >( ).request_checked( restart::restart_t::resume_and_reload ) )
			notice( "The map couldn't restart" );
	}

	void FinishScreen::next( ) {
		if( !m_view.m_has_next ) {
			notice( m_view.m_next_note[ 0 ] ? m_view.m_next_note : "There is no next map" );
			return;
		}

		// it stays with its pause until the map goes: the pre-run check may hold the start, and be cancelled.
		if( !play_next( ) )
			notice( "The next map couldn't start" );
	}

	void FinishScreen::back( ) {
		// it stays: behind it there may be nothing but a black picture.
		if( !leave_map( ) ) {
			notice( "Couldn't leave the map" );
			return;
		}

		// the pause ends with the map, and the game's UI it raised is the menu's own.
		m_pause.forget( );
		close( );
	}

	// a map started from the page goes back to it, any other to the main menu.
	bool FinishScreen::leave_map( ) {
		const bool to_page = from_page( );

		return get< menu::GameMenu >( ).leave_map( ) && ( !to_page || get< WorkshopScreen >( ).open_after_leaving( ) );
	}

	void FinishScreen::frame( const frame_event_t& event ) {
		// the map ended or loads, and its pause with it.
		if( !map_started( event ) ) {
			m_pause.forget( );
			close( );

			return;
		}

		// the game runs again without it: there is nothing to say any more, except over a black picture.
		if( m_pause.ended( ) )
			keep_playing( );
	}
}
