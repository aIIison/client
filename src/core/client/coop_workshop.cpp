#include "coop_part.h"

#include "game_part.h"
#include "part_callbacks.h"
#include "run/preflight_screen.h"
#include "run_part.h"
#include "workshop/local_maps.h"
#include "workshop/map_download.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_screen.h"
#include "workshop_map.h"

#include <string>

// what the coop lobby asks of the client for a workshop map.
namespace p2sr {
	// at the first frame: the game's modules and Steam's functions are there then.
	void CoopPart::connect_workshop( ) {
		const bool held = m_community_hold.install( coop_callback< &CoopPart::m_match_lobby, &MatchLobby::send_history_end >,
		                                            m_client );

		m_client->require( held, "the coop lobby has no workshop maps: the game's own way through them wasn't found" );
		m_community_hold.set_enabled( m_client->feature_active( feature_t::coop_lobby ) );

		m_client->require( m_workshop_item.install( workshop::find_steam_functions( ) ),
		                   "the coop lobby can't ask Steam about workshop maps: its library lacks a function" );
	}

	// the map's end and its Next map, over the coop link.
	void CoopPart::connect_workshop_partner( ) {
		coop::WorkshopPartner::sources_t sources{ };
		sources.m_context    = m_client;
		sources.m_tell_guest = link_callback< &coop::Link::send_workshop >;
		sources.m_tell_host  = link_callback< &coop::Link::ask_workshop >;
		sources.m_ended      = run_callback< &RunPart::m_workshop, &workshop::WorkshopRun::host_finished >;
		sources.m_has_map    = coop_callback< &CoopPart::workshop_number_here >;
		sources.m_answered   = component_callback< &workshop::FinishScreen::next_changed >;

		m_workshop_partner.install( sources );
		m_coop_link.set_workshop_listener( &m_workshop_partner );
	}

	const char* CoopPart::session_workshop_map( ) const {
		const lobby_state_t* const session = lobby_state( );
		const bool                 joined  = session && session->m_role == lobby_role_t::guest;

		return joined && workshop_map( session->m_map ) ? session->m_map : nullptr;
	}

	bool CoopPart::workshop_number_here( std::uint64_t number ) const {
		return !m_client->get< workshop::LocalMaps >( ).file_now( number ).empty( );
	}

	coop_lobby::workshop_actions_t CoopPart::workshop_actions( ) const {
		coop_lobby::workshop_actions_t actions{ };
		actions.m_context = m_client;
		actions.m_usable  = coop_callback< &CoopPart::m_community_hold, &CommunityCoopHold::holding >;

		// the map on this PC.
		actions.m_file  = component_callback< &workshop::LocalMaps::file_now >;
		actions.m_known = component_callback< &workshop::LocalMaps::about >;
		actions.m_solo  = coop_callback< &CoopPart::play_workshop_solo >;

		// the map on the Workshop.
		actions.m_ask           = coop_callback< &CoopPart::m_workshop_item, &workshop::ItemQuery::ask >;
		actions.m_answer        = coop_callback< &CoopPart::workshop_answer >;
		actions.m_download      = component_callback< &workshop::MapDownload::start >;
		actions.m_cancel        = component_callback< &workshop::MapDownload::cancel >;
		actions.m_read_download = component_callback< &workshop::MapDownload::read >;

		// the partner.
		actions.m_offer         = coop_callback< &CoopPart::m_match_lobby, &MatchLobby::offer_map >;
		actions.m_send_progress = coop_callback< &CoopPart::m_match_lobby, &MatchLobby::send_progress >;
		actions.m_send_ready    = coop_callback< &CoopPart::m_match_lobby, &MatchLobby::send_ready >;

		return actions;
	}

	const workshop::item_t* CoopPart::workshop_answer( float seconds ) {
		m_workshop_item.tick( seconds );
		return m_workshop_item.answer( );
	}

	bool CoopPart::play_workshop_solo( const char* map ) {
		return m_client->get< preflight::PreflightScreen >( )
		    .start_checked( component_callback< &workshop::WorkshopScreen::start_map >, map );
	}
}
