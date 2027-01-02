#include "coop_lobby_screen.h"

#include "text.h"

#include <cstdio>
#include <cstring>

// the coop lobby's Reset progress: asks, gets a server to reset on, and starts or hosts the run again.
namespace p2sr::coop_lobby {
	bool CoopLobbyScreen::hosting_map( ) const {
		const game_state_t* game = m_sources.m_state;
		if( !game || !game->m_map[ 0 ] || game->m_loading )
			return false;

		return game->m_server_visible && game->m_coop_role == coop_role_t::host;
	}

	void CoopLobbyScreen::report( Report& report ) const {
		const game_state_t* const game = m_sources.m_state;

		m_reset.report( report, game && game->m_coop_role == coop_role_t::guest );
	}

	bool CoopLobbyScreen::reset_progress( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( !m_installed || m_reset.active( ) || !actions.m_command || !actions.m_leave_map )
			return false;

		const bool in_map = hosting_map( );
		if( !in_map && !lobby_can_reset( ) )
			return false;

		// it locks everyone's progress for good: the first press only asks.
		if( !m_confirm_reset ) {
			ask_reset( false );
			return false;
		}

		m_confirm_reset = false;
		publish( );

		if( !start_reset( in_map ) )
			return false;

		// the pass runs on the frames that follow.
		m_reset.begin( m_reset_partner[ 0 ] ? partner_id( state( ) ) : no_partner );
		if( m_sources.m_events )
			m_sources.m_events->add_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_reset_frame >,
			                                                   this );

		refresh( );
		return true;
	}

	// whether the lobby can reset outside a map; says why when it can't.
	bool CoopLobbyScreen::lobby_can_reset( ) {
		if( !m_view.m_campaign ) {
			notice( "Progress resets before a campaign run: open the lobby from the Full game screen" );
			return false;
		}

		if( m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest ) ) {
			notice( "The host resets progress for both of you" );
			return false;
		}

		if( m_view.m_goes_on ) {
			notice( "A run that goes on keeps its progress. Pick Start over to reset it" );
			return false;
		}

		if( m_view.m_has_partner && !m_view.m_partner_ready ) {
			notice( "Your partner isn't ready yet" );
			return false;
		}

		return true;
	}

	// gets the server a reset needs running, and notes who it resets with.
	bool CoopLobbyScreen::start_reset( bool in_map ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const lobby_state_t*        lobby   = state( );
		m_reset_local                       = false;
		m_reset_both_in                     = in_map;
		m_reset_at_load                     = !in_map;

		// in a coop map this game hosts, its partner there: at once, for both.
		if( in_map ) {
			copy_text( m_reset_partner, lobby && lobby->m_role == lobby_role_t::host ? lobby->m_partner_name : "" );
			return true;
		}

		// the partner in the session: the run's first map for both, so the host's server resets them both.
		if( m_view.m_has_partner ) {
			if( !actions.m_start || !actions.m_start( actions.m_context ) ) {
				notice( "The reset couldn't start: the lobby didn't start the map" );
				return false;
			}

			copy_text( m_reset_partner, partner_name( lobby ) );
			return true;
		}

		// alone: the empty lobby goes, for a splitscreen game of its own on the run's first map.
		if( m_view.m_in_session && actions.m_leave )
			actions.m_leave( actions.m_context );

		char command[ 96 ];
		std::snprintf( command, sizeof( command ), "ss_map %s", m_campaign_map );
		if( !m_campaign_map[ 0 ] || !actions.m_command( actions.m_context, command ) ) {
			notice( "The reset couldn't start: the map didn't load" );
			return false;
		}

		m_reset_partner[ 0 ] = '\0';
		m_reset_local        = true;

		return true;
	}

	void CoopLobbyScreen::ask_reset( bool before_start ) {
		m_confirm_reset = true;
		m_start_waits   = before_start;
		publish( );
	}

	void CoopLobbyScreen::cancel_reset( ) {
		if( !m_confirm_reset )
			return;

		m_confirm_reset = false;
		publish( );
	}

	bool CoopLobbyScreen::reset_by_host( bool last ) {
		const coop_lobby_actions_t& actions  = m_sources.m_actions;
		const coop_progress_t       progress = actions.m_progress ? actions.m_progress( actions.m_context )
		                                                          : coop_progress_t::unknown;

		// the new values may still come: the player is told once, when they have or when it took too long.
		if( progress != coop_progress_t::cleared && !last )
			return false;

		// the host is the partner it was reset with.
		copy_text( m_reset_partner, partner_name( state( ) ) );
		m_reset.reset_by_host( progress, partner_id( state( ) ) );

		if( m_reset.you( ) == reset_mark_t::reset )
			notice( reset_notice( m_reset.partner( ), true ) );
		else
			notice( reset_status_text( false, m_reset.you( ), m_reset.partner( ), true ) );

		refresh( );

		return progress == coop_progress_t::cleared;
	}

	// a reset counts only for the partner who was there: another one brings their own progress.
	reset_mark_t CoopLobbyScreen::partner_mark( ) const noexcept {
		if( m_view.m_has_partner && std::strcmp( m_view.m_partner, m_reset_partner ) != 0 )
			return reset_mark_t::none;

		return m_reset.partner( );
	}

	// a full game run in the run mode needs both players' progress reset. a lobby without the run's name goes on with a
	// run that is under way, or plays a single map.
	bool CoopLobbyScreen::start_needs_reset( ) const noexcept {
		const bool full_run = m_view.m_campaign && m_campaign_name[ 0 ] && m_mode == 0;
		if( !full_run || !m_can_reset )
			return false;

		const auto old_progress = []( reset_mark_t mark ) { return mark == reset_mark_t::none || mark == reset_mark_t::kept; };
		return old_progress( m_reset.you( ) ) || old_progress( partner_mark( ) );
	}

	// only while a reset pass runs.
	void CoopLobbyScreen::on_reset_frame( const frame_event_t& event ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const game_state_t*         game    = event.m_state;

		// what the pass needs to know of the game.

		reset_frame_t frame{ };
		frame.m_host_in_map     = hosting_map( );
		frame.m_partner_present = m_reset_both_in && game && game->m_partner.m_known;
		frame.m_at_menu         = game && game->m_map[ 0 ] == '\0' && !game->m_loading;
		frame.m_partner         = actions.m_partner ? actions.m_partner( actions.m_context ) : coop_partner_t::unknown;
		frame.m_frame_time      = event.m_frame_time;

		// a splitscreen game of its own: the second player isn't the partner.
		if( m_reset_local ) {
			frame.m_partner_present = true;
			frame.m_partner         = coop_partner_t::none;
		}

		// its next step.
		const reset_phase_t before = m_reset.phase( );
		if( m_reset.frame( frame ) )
			finish_reset( );
		else if( m_reset.phase( ) != before )
			refresh( );
	}

	// the pass ended: the run starts again, or say how it went and host the run again.
	void CoopLobbyScreen::finish_reset( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listener< frame_event_t >( member_callback< &CoopLobbyScreen::on_reset_frame >,
			                                                      this );

		if( m_reset.failure( )[ 0 ] ) {
			notice( m_reset.failure( ) );
			refresh( );

			return;
		}

		// the restart says itself what it couldn't confirm.
		if( m_reset.restarts( ) ) {
			notice( "Progress is being reset for both of you. The run starts in a moment" );
			refresh( );

			return;
		}

		if( m_reset.you( ) != reset_mark_t::reset )
			notice( reset_status_text( false, m_reset.you( ), m_reset.partner( ), false ) );
		else if( m_reset.dialogue_kept( ) )
			notice( "The client couldn't clear GLaDOS's dialogue flags. Check the reset before starting a run" );
		else
			notice( reset_notice( m_reset.partner( ), m_reset_partner[ 0 ] != '\0' ) );

		// back at the menu: host again so the players can start or retry the reset.
		if( m_campaign && m_campaign_map[ 0 ] ) {
			char map[ 64 ];
			char name[ 64 ];
			copy_text( map, m_campaign_map );
			copy_text( name, m_campaign_name );

			if( open( map, name[ 0 ] ? name : nullptr ) )
				reinvite( );
		}

		refresh( );
	}

	// the partner of the pass, found by name among the friends; only an unambiguous name is invited.
	void CoopLobbyScreen::reinvite( ) {
		if( !m_reset_partner[ 0 ] )
			return;

		// how many friends have that name?
		std::size_t found = m_friend_count;
		std::size_t count{ };

		for( std::size_t row = 0; row < m_friend_count; ++row ) {
			if( std::strcmp( m_friend_ids[ row ].m_name, m_reset_partner ) == 0 ) {
				found = row;
				++count;
			}
		}

		// invite the one, or say to do it by hand.
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		char                        text[ 112 ];
		const bool                  can_invite = count == 1 && m_view.m_can_invite && actions.m_invite;
		if( can_invite && actions.m_invite( actions.m_context, m_friend_ids[ found ].m_id ) )
			std::snprintf( text, sizeof( text ), "Invited %s again", m_reset_partner );
		else
			std::snprintf( text, sizeof( text ), "Invite %s again: the reset ended the session", m_reset_partner );

		notice( text );
	}

	// the Reset progress step: whether it acts, and what it says.
	void CoopLobbyScreen::build_reset_status( ) {
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		const bool                  guest   = m_view.m_role == static_cast< std::int32_t >( lobby_role_t::guest );

		// how far it is, for each player.
		m_resetting     = m_reset.active( );
		m_you_reset     = m_reset.you( ) == reset_mark_t::reset;
		m_partner_reset = static_cast< std::int32_t >( partner_mark( ) );

		// may this player reset now? a run that goes on was reset before it began.
		const bool starting = m_view.m_phase == static_cast< std::int32_t >( lobby_phase_t::game );
		const bool can_act  = m_view.m_campaign && !m_view.m_goes_on && !guest && !starting && !m_resetting;
		m_can_reset         = can_act && actions.m_command && actions.m_leave_map;
		copy_text( m_reset_status, reset_status_text( m_resetting, m_reset.you( ), partner_mark( ), guest ) );

		// the question goes when the step can't act any more (a guest now, a pass running).
		if( !m_can_reset && !hosting_map( ) )
			m_confirm_reset = false;
	}

	// play started: progress isn't reset any more, unless the reset itself loaded the map.
	void CoopLobbyScreen::on_map_loaded( const map_loaded_event_t& ) {
		m_left_by_choice = false;

		// Go on and Start over were for this start.
		m_run_level[ 0 ] = '\0';
		m_goes_on        = false;

		if( m_reset.active( ) )
			return;

		// a run that goes on had its reset in a level before this one.
		const coop_lobby_actions_t& actions = m_sources.m_actions;
		if( actions.m_in_run && actions.m_in_run( actions.m_context ) )
			m_reset.run_goes_on( );
		else
			m_reset.run_started( partner_id( state( ) ) );

		build_reset_status( );
	}

	void CoopLobbyScreen::on_both_in( const coop_level_resume_event_t& ) {
		m_reset_both_in = true;
	}
}
