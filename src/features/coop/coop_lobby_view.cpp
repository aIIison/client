#include "coop_lobby_screen.h"

#include "demos/demos_screen.h"
#include "partner_name.h"
#include "text.h"

#include <cstdio>

// the coop lobby's header and player cards, from the session's state.
namespace p2sr::coop_lobby {
	namespace {
		// what the session waits for while its lobby is open.
		void lobby_status( const lobby_state_t& state, lobby_view_t& view, const char* what ) {
			if( state.m_role == lobby_role_t::guest )
				std::snprintf( view.m_status, sizeof( view.m_status ),
				               view.m_campaign ? "Waiting for %s to start the run" : "Waiting for %s to start",
				               coop::partner_inside( state.m_partner_name ) );
			else if( !state.m_partner && view.m_goes_on )
				copy_text( view.m_status, "Invite your partner back: the run goes on once they're in and ready" );
			else if( !state.m_partner )
				std::snprintf( view.m_status, sizeof( view.m_status ),
				               "Invite a friend: the %s starts once they're in and ready", what );
			else if( !view.m_partner_ready )
				std::snprintf( view.m_status, sizeof( view.m_status ), "%s joined: getting ready",
				               coop::partner_at_start( state.m_partner_name ) );
			else
				copy_text( view.m_status, "Both ready: start when you are" );
		}

		// where the session is, in a sentence.
		void build_status( const lobby_state_t& state, lobby_view_t& view ) {
			// a campaign session plays a run, not a chamber.
			const char* what = view.m_campaign ? "run" : "chamber";
			if( view.m_workshop )
				what = "map";

			switch( state.m_phase ) {
			case lobby_phase_t::joining:
				copy_text( view.m_status, "Joining your friend's lobby" );
				return;

			case lobby_phase_t::failed:
				copy_text( view.m_status, state.m_error[ 0 ] ? state.m_error : "The lobby closed" );
				return;

			case lobby_phase_t::game:
				std::snprintf( view.m_status, sizeof( view.m_status ), "Starting the %s", what );
				return;

			case lobby_phase_t::lobby:
				lobby_status( state, view, what );
				return;

			default:
				if( view.m_workshop ) {
					copy_text( view.m_status, "Create the lobby and invite a friend, or play it alone in split screen" );
					return;
				}

				copy_text( view.m_status, view.m_campaign
				                              ? "Create the lobby for the run, then invite a friend"
				                              : "Pick a chamber and create the lobby, or accept a friend's invite" );
				return;
			}
		}
	}

	void build_view( const lobby_state_t& state, bool campaign, lobby_view_t& view, bool workshop, bool goes_on ) {
		const lobby_role_t  role  = state.m_role;
		const lobby_phase_t phase = state.m_phase;

		// the session.
		view              = { };
		view.m_role       = static_cast< std::int32_t >( role );
		view.m_phase      = static_cast< std::int32_t >( phase );
		view.m_in_session = role != lobby_role_t::none;
		view.m_campaign   = role == lobby_role_t::guest ? campaign_session( state ) : campaign;
		view.m_goes_on    = role != lobby_role_t::guest && campaign && goes_on;
		view.m_workshop   = role == lobby_role_t::guest ? workshop_session( state ) : workshop;

		// the two players.
		view.m_has_partner   = state.m_partner;
		view.m_partner_ready = state.m_partner && state.m_partner_ready;
		view.m_you_ready     = view.m_in_session && phase != lobby_phase_t::joining;
		copy_text( view.m_partner, state.m_partner ? state.m_partner_name : "" );

		// what this player may do.
		const bool host_waits = role == lobby_role_t::host && phase == lobby_phase_t::lobby;
		const bool under_way  = phase == lobby_phase_t::joining || phase == lobby_phase_t::game;
		view.m_can_pick       = !view.m_campaign && !view.m_workshop && role != lobby_role_t::guest && !under_way;
		view.m_can_start      = host_waits && view.m_partner_ready;
		view.m_can_invite     = host_waits && state.m_lobby != 0;

		if( state.m_map[ 0 ] )
			copy_text( view.m_map, demos::map_display_name( state.m_map ) );

		build_status( state, view );
	}
}
