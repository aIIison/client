#include "host_swap.h"

#include "partner_name.h"
#include "text.h"
#include "workshop_map.h"

#include <cstdio>
#include <cstring>

// the host swap between two sessions: this player leaves one, then hosts or joins the next.
namespace p2sr::coop {
	// this map again, in the mode it is played in.
	void HostSwap::set_target( ) {
		const lobby_state_t* lobby     = m_frame.m_lobby;
		const bool           challenge = lobby && std::strcmp( lobby->m_mode, "coop_challenge" ) == 0;

		// the map, as the game or its session knows it.
		const char* map = m_frame.m_map;
		if( !map || !map[ 0 ] )
			map = lobby ? lobby->m_map : "";

		m_mode = challenge ? lobby_mode_t::challenge : lobby_mode_t::campaign;
		if( workshop_map( map ) )
			m_mode = lobby_mode_t::workshop;

		// on "default" the game picks one itself.
		copy_text( m_map, map[ 0 ] ? map : "default" );
	}

	// the host's agreement: the run ends here, then the guest goes.
	void HostSwap::go( ) {
		// is the guest there to take over?
		if( !linked( ) || !m_frame.m_partner_present ) {
			speak( m_asker, swap_step_t::cancel );
			finish( "The host swap is off: your partner isn't in the map" );

			return;
		}

		// the new session, and the end of this run.
		set_target( );
		if( m_actions.m_end_run )
			m_actions.m_end_run( m_actions.m_context );

		// the guest goes now.
		if( !speak( m_asker, swap_step_t::go ) ) {
			finish( "The host swap couldn't start: the coop link refused it. You still host" );
			return;
		}

		// this player follows.
		enter( swap_phase_t::handing_over );
		hide_steps( );

		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Swapping hosts: %s hosts a new session and invites you",
		               partner_inside( m_partner ) );
		notice( text );
	}

	// this player hosts the new session; fallback: the old one again.
	void HostSwap::start_hosting( bool fallback ) {
		if( !fallback ) {
			set_target( );
			if( m_actions.m_end_run )
				m_actions.m_end_run( m_actions.m_context );
		}

		// leave the old session first.
		m_fallback = fallback;
		m_hosting  = hosting_step_t::create;
		enter( swap_phase_t::hosting );

		if( !fallback )
			hide_steps( );

		leave( );

		// without the loading screen the player hears why the menu comes up.
		if( !fallback ) {
			char text[ 128 ];
			std::snprintf( text, sizeof( text ), "Swapping hosts: you host a new session and %s joins you",
			               partner_inside( m_partner ) );
			notice( text );
		}
	}

	// this player waits for the partner's invite; fallback: back to the old host.
	void HostSwap::start_joining( bool fallback ) {
		m_fallback = fallback;
		m_joining  = joining_step_t::invite;
		m_tried    = 0;
		enter( swap_phase_t::joining );
		leave( );
	}

	// out of the server, then out of the session. the disconnect goes first, while the session's Steam
	// connection still carries it: otherwise the partner's server keeps a gone player until it times
	// out.
	void HostSwap::leave( ) {
		m_closing = m_frame.m_lobby && m_frame.m_lobby->m_role != lobby_role_t::none;

		const bool on_server = m_frame.m_role != coop_role_t::none;
		if( on_server && m_actions.m_disconnect && m_actions.m_disconnect( m_actions.m_context ) )
			return;

		close_session( );
	}

	// the session closes once the player is off the server, or after off_server_seconds whatever the
	// server does. true while it waits.
	bool HostSwap::close_session( ) {
		if( !m_closing )
			return false;

		if( m_frame.m_role != coop_role_t::none && m_elapsed < off_server_seconds )
			return true;

		// off the server: close it.
		m_closing = false;
		if( m_frame.m_lobby && m_frame.m_lobby->m_role != lobby_role_t::none )
			m_actions.m_leave( m_actions.m_context );

		return false;
	}

	// the host after go waits for its guest to leave, but never longer than handover_seconds: the
	// guest's disconnect may not reach this server. a guest still here is put out of the map and waits
	// for the new invite.
	void HostSwap::step_handing_over( ) {
		const bool guest_gone = !m_frame.m_partner_present || m_frame.m_role != coop_role_t::host;
		if( guest_gone || m_elapsed >= handover_seconds )
			start_joining( false );
	}

	void HostSwap::step_hosting( ) {
		// out of the old session first.
		if( close_session( ) )
			return;

		switch( m_hosting ) {
		case hosting_step_t::create:
			create_session( );
			return;

		case hosting_step_t::invite:
			invite_partner( );
			return;

		case hosting_step_t::wait:
			wait_for_partner( );
			return;

		default:
			start_map( );
			return;
		}
	}

	// the next one, its clock at 0.
	void HostSwap::next_step( hosting_step_t step ) noexcept {
		m_hosting = step;
		m_elapsed = 0.0f;
	}

	lobby_role_t HostSwap::session_role( ) const noexcept {
		return m_frame.m_lobby ? m_frame.m_lobby->m_role : lobby_role_t::none;
	}

	// in no session and at the menu, as a stock player is before creating or joining one.
	bool HostSwap::free_at_menu( ) const noexcept {
		return m_frame.m_lobby && session_role( ) == lobby_role_t::none && m_frame.m_at_menu;
	}

	void HostSwap::create_session( ) {
		// not out of the old one yet.
		if( !free_at_menu( ) || m_frame.m_role != coop_role_t::none ) {
			if( m_elapsed >= leave_seconds )
				hosting_failed( );

			return;
		}

		if( !m_actions.m_host( m_actions.m_context, m_map, m_mode ) ) {
			hosting_failed( );
			return;
		}

		next_step( hosting_step_t::invite );
	}

	void HostSwap::invite_partner( ) {
		const lobby_state_t* lobby = m_frame.m_lobby;

		// the session isn't up yet, or never will be.
		if( session_role( ) != lobby_role_t::host || !lobby->m_lobby ) {
			const bool refused = lobby && lobby->m_phase == lobby_phase_t::failed;
			if( refused || m_elapsed >= create_seconds )
				hosting_failed( );

			return;
		}

		// it is up: ask the partner in.
		const bool invited = m_actions.m_invite( m_actions.m_context, m_partner_id );
		if( !invited )
			show_steps( );

		// its lobby opens, unless the loading screen hides it.
		if( !m_hidden )
			open_lobby( );

		next_step( hosting_step_t::wait );

		if( !invited ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "The invite to %s didn't go out: invite them from the coop lobby",
			               partner_inside( m_partner ) );
			notice( text );
		}

		changed( );
	}

	void HostSwap::open_lobby( ) const {
		if( m_actions.m_hosting )
			m_actions.m_hosting( m_actions.m_context );
	}

	void HostSwap::wait_for_partner( ) {
		// is the session still there?
		if( session_role( ) != lobby_role_t::host ) {
			fail( "The host swap ended: the new session closed" );
			return;
		}

		if( m_frame.m_lobby->m_partner ) {
			next_step( hosting_step_t::start );
			return;
		}

		if( m_elapsed < join_seconds )
			return;

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "%s didn't join: invite them again from the coop lobby",
		               partner_at_start( m_partner ) );
		fail( text );
	}

	// the partner is in. the map starts for both once their game is ready for it, and the swap is over when it loads.
	void HostSwap::start_map( ) {
		char text[ 160 ];

		if( !m_frame.m_at_menu ) {
			std::snprintf( text, sizeof( text ),
			               m_fallback ? "The host swap didn't finish: you host again and %s joined you"
			                          : "You host now and %s joined you",
			               partner_inside( m_partner ) );
			finish( text );

			return;
		}

		// the session closed, or the partner left it again.
		const bool hosts = session_role( ) == lobby_role_t::host;
		if( !hosts || !m_frame.m_lobby->m_partner ) {
			next_step( hosting_step_t::wait );
			return;
		}

		const bool ready = m_hosting == hosting_step_t::start && m_frame.m_lobby->m_partner_ready;
		if( ready && m_actions.m_start( m_actions.m_context ) ) {
			next_step( hosting_step_t::load );
			return;
		}

		if( m_elapsed < start_seconds )
			return;

		std::snprintf( text, sizeof( text ), "%s joined you, but the map didn't start: start it from the coop lobby",
		               partner_at_start( m_partner ) );
		fail( text );
	}

	// the new host couldn't host: the former host hosts again, and this player takes its invite. if the
	// former host couldn't either, there is nothing more to try.
	void HostSwap::hosting_failed( ) {
		char text[ 160 ];
		if( m_fallback ) {
			std::snprintf( text, sizeof( text ), "The host swap failed: create the lobby again and invite %s",
			               partner_inside( m_partner ) );
			finish( text );

			return;
		}

		// back to the former host.
		show_steps( );
		std::snprintf( text, sizeof( text ), "Couldn't create the session: %s hosts again and invites you back",
		               partner_inside( m_partner ) );
		notice( text );
		start_joining( true );
	}

	// waiting for the partner's invite and taking it the way the stock accept does.
	void HostSwap::step_joining( ) {
		if( close_session( ) )
			return;

		if( m_joining == joining_step_t::invite && free_at_menu( ) )
			take_invite( );
		else if( m_joining != joining_step_t::invite && follow_join( ) )
			return;

		// no session yet: how long is that fine?
		if( m_elapsed < ( m_fallback ? fallback_seconds : invite_seconds ) )
			return;

		char text[ 160 ];
		if( m_fallback ) {
			std::snprintf( text, sizeof( text ), "The host swap failed: invite %s again from the coop lobby",
			               partner_inside( m_partner ) );
			finish( text );

			return;
		}

		// the new session never came: this player hosts again, so neither is left without a host.
		show_steps( );
		std::snprintf( text, sizeof( text ), "%s's session didn't come: you host again and invite them back",
		               partner_at_start( m_partner ) );
		notice( text );
		start_hosting( true );
	}

	// joins the newest invite from the partner that wasn't tried.
	void HostSwap::take_invite( ) {
		lobby_invite_t    invites[ max_invites ]{ };
		const std::size_t count = m_actions.m_invites( m_actions.m_context, invites, max_invites );

		// newest last.
		for( std::size_t index = count; index-- > 0; ) {
			const lobby_invite_t& invite = invites[ index ];
			if( invite.m_from != m_partner_id || !invite.m_lobby || invite.m_lobby == m_tried )
				continue;

			if( m_actions.m_join( m_actions.m_context, invite.m_lobby ) ) {
				m_tried   = invite.m_lobby;
				m_joining = joining_step_t::session;
			}

			return;
		}
	}

	// true once this player is in the partner's session. behind the loading screen the swap goes on until the map loads.
	bool HostSwap::follow_join( ) {
		if( session_role( ) == lobby_role_t::guest ) {
			m_joining = joining_step_t::load;
			if( m_hidden && m_frame.m_at_menu )
				return true;

			char text[ 160 ];

			if( m_fallback )
				std::snprintf( text, sizeof( text ), "The host swap didn't finish: %s hosts again and you joined them",
				               partner_inside( m_partner ) );
			else
				std::snprintf( text, sizeof( text ), "%s hosts now and you joined them", partner_at_start( m_partner ) );

			finish( text );

			return true;
		}

		// the join failed: a newer invite may still come.
		if( m_frame.m_lobby && m_frame.m_lobby->m_phase == lobby_phase_t::failed )
			m_joining = joining_step_t::invite;

		return false;
	}
}
