#include "coop_lobby_screen.h"

#include "partner_name.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// back to the coop lobby when the partner is gone.
namespace p2sr::coop_lobby {
	bool CoopLobbyScreen::disconnected( disconnect_reason_t reason, const lobby_state_t& before, bool swap_running ) {
		const bool chose = m_left_by_choice;
		m_left_by_choice = false;

		if( !m_installed || !on( ) )
			return false;

		// does this end of a session lead back here?
		disconnect_facts_t facts{ };
		facts.m_reason         = reason;
		facts.m_role           = before.m_role;
		facts.m_left_by_choice = chose;
		facts.m_swap_running   = swap_running;
		if( route_after_disconnect( facts ) != after_disconnect_t::lobby )
			return false;

		if( !m_sources.m_events ) {
			copy_text( m_return_outcome, "the main menu: no frame events to wait for the menu with" );
			return false;
		}

		// remember the session.
		m_return            = { };
		m_return.m_reason   = reason;
		m_return.m_role     = before.m_role;
		m_return.m_campaign = campaign_session( before );

		copy_text( m_return.m_partner, before.m_partner_name );

		// a campaign run this lobby hosted goes back to the run's first map.
		const bool hosted = m_return.m_campaign && m_campaign && m_campaign_map[ 0 ];
		copy_text( m_return.m_map, hosted ? m_campaign_map : before.m_map );
		copy_text( m_return.m_category, m_campaign_name );

		// one that is under way, whatever this lobby was opened for, can go on in its level instead. on its first map it
		// only starts again.
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  asks    = m_return.m_campaign && actions.m_own_run;
		const lobby_run_t           run     = asks ? actions.m_own_run( actions.m_context ) : lobby_run_t{ };

		if( run.m_level[ 0 ] ) {
			copy_text( m_return.m_map, run.m_first_map );
			copy_text( m_return.m_category, run.m_category );

			if( std::strcmp( run.m_level, run.m_first_map ) != 0 )
				copy_text( m_return.m_level, run.m_level );
		}

		// the rest happens on the frames that follow.
		if( !m_sources.m_events->add_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_return_frame >,
		                                                        this ) ) {
			copy_text( m_return_outcome, "the main menu: no room for a frame listener" );
			return false;
		}

		m_return.m_pending = true;
		return true;
	}

	// only while on the way back.
	void CoopLobbyScreen::on_return_frame( const frame_event_t& event ) {
		step_return( event.m_state, event.m_frame_time );
	}

	// waits for the menu, leaves the session the game kept, then opens the lobby over the main menu.
	// true when the way back is over.
	bool CoopLobbyScreen::step_return( const game_state_t* game, float frame_time ) {
		if( !m_return.m_pending )
			return true;

		if( !on( ) ) {
			end_return( "the main menu: the coop lobby is off" );
			return true;
		}

		// it may not take forever.
		m_return.m_elapsed += frame_time;
		if( m_return.m_elapsed >= return_seconds ) {
			end_return( "the main menu: the lobby didn't come back in time" );
			notice( "The coop lobby couldn't open again: invite your partner from the menu" );

			return true;
		}

		if( game && game->m_loading ) {
			end_return( "the main menu: a map loaded instead" );
			return true;
		}

		// the main menu opens at the menu's first frame, the lobby at the next, over it.
		const bool at_menu = game && game->m_map[ 0 ] == '\0';
		if( !at_menu || ++m_return.m_menu_frames < 2 )
			return false;

		const lobby_state_t* lobby = state( );
		if( !lobby ) {
			end_return( "the main menu: the lobby lost the game's match session" );
			return true;
		}

		const bool host          = m_return.m_role == lobby_role_t::host;
		const bool in_session    = lobby->m_role != lobby_role_t::none;
		const bool still_hosting = host && lobby->m_role == lobby_role_t::host &&
		                           lobby->m_phase == lobby_phase_t::lobby;

		if( in_session && !still_hosting ) {
			// the session of the map: left once, then the menu's own.
			const coop_lobby_actions_t& actions = m_sources.m_actions;
			if( !m_return.m_left && actions.m_leave )
				actions.m_leave( actions.m_context );

			m_return.m_left = true;
			return false;
		}

		// a session that is still there moves to the level where the run goes on.
		reopen( host && ( !in_session || m_return.m_level[ 0 ] ) );
		return true;
	}

	// the lobby over the main menu: a host's hosts again on the same map and mode.
	void CoopLobbyScreen::reopen( bool host_again ) {
		char map[ sizeof( m_return.m_map ) ];
		copy_text( map, m_return.m_map );

		const char* campaign = m_return.m_campaign ? m_return.m_category : nullptr;
		const bool  hosts    = host_again && map[ 0 ];
		const bool  opened   = hosts ? open( map, campaign ) : open( );

		// a workshop map is only picked then.
		if( hosts && opened && m_view.m_workshop )
			create_lobby( );

		if( !opened ) {
			end_return( "the main menu: the lobby couldn't open" );
			notice( "The coop lobby couldn't open again: invite your partner from the menu" );

			return;
		}

		notice_return( );
		if( hosts )
			end_return( "the coop lobby, hosting again" );
		else if( m_return.m_role == lobby_role_t::host )
			end_return( "the coop lobby, still hosting" );
		else
			end_return( "the coop lobby" );
	}

	// says why the lobby is back.
	void CoopLobbyScreen::notice_return( ) {
		const char* partner = m_return.m_partner;
		const char* next    = m_view.m_goes_on ? "invite them back and the run goes on" : "invite someone to play again";
		char        text[ 128 ];

		if( m_return.m_reason == disconnect_reason_t::partner_left )
			std::snprintf( text, sizeof( text ), "%s left: %s", coop::partner_at_start( partner ), next );
		else if( m_return.m_role == lobby_role_t::host )
			std::snprintf( text, sizeof( text ), "Lost the connection to %s: %s", coop::partner_inside( partner ), next );
		else
			std::snprintf( text, sizeof( text ), "Lost the connection to %s", partner[ 0 ] ? partner : "the host" );

		notice( text );
	}

	bool CoopLobbyScreen::pick_start( bool goes_on ) {
		const coop_lobby_actions_t& actions  = m_sources.m_actions;
		const bool                  guest    = m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest );
		const bool                  starting = m_view.m_phase == static_cast< std::int32_t >( lobby_phase_t::game );
		if( !m_view.m_campaign || !m_run_level[ 0 ] || guest || starting )
			return false;

		// an open session moves with it, as it does for a chamber.
		const char* const map   = goes_on ? m_run_level : m_campaign_map;
		const bool        moved = !m_view.m_in_session ||
		                   ( actions.m_host && actions.m_host( actions.m_context, map, lobby_mode_t::campaign ) );

		if( !moved ) {
			notice( "The lobby couldn't change its level" );
			return false;
		}

		m_goes_on = goes_on;
		refresh( );

		return true;
	}

	void CoopLobbyScreen::end_return( const char* outcome ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_return_frame >,
			                                                      this );

		m_return.m_pending = false;
		copy_text( m_return_outcome, outcome );
	}

	std::string CoopLobbyScreen::status( ) const {
		if( !m_installed || !on( ) )
			return "coop lobby return: off: the coop lobby is off, so a partner leaving goes to the main menu";

		if( !state( ) )
			return "coop lobby return: off: the game's match events weren't reached, so a partner leaving goes to the "
			       "main menu";

		const char* way  = m_return.m_pending ? ", on the way back" : "";
		const char* last = m_return_outcome[ 0 ] ? m_return_outcome : "none yet";

		return std::string{ "coop lobby return: on (a partner leaving or a lost connection opens the coop lobby)" } + way +
		       "; last: " + last;
	}
}
