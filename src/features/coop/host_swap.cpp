#include "host_swap.h"

#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::coop {
	namespace {
		constexpr const char* step_words[]{ "ask", "accept", "decline", "cancel", "go" };

		constexpr std::size_t invite_capacity{ 8 };

		// a whole number from 1 to maximum, digits only.
		bool parse_id( const char* text, std::uint64_t maximum, std::uint64_t& value ) noexcept {
			if( !text || !text[ 0 ] || text[ 0 ] == '0' )
				return false;

			std::uint64_t result{ };
			for( const char* digit = text; *digit; ++digit ) {
				if( *digit < '0' || *digit > '9' )
					return false;
				const auto next = static_cast< std::uint64_t >( *digit - '0' );
				if( result > ( maximum - next ) / 10 )
					return false;
				result = result * 10 + next;
			}

			value = result;
			return true;
		}

		bool parse_words( const char* const* words, swap_message_t& message ) noexcept {
			std::uint64_t request{ };
			std::uint64_t steam_id{ };
			if( !parse_id( words[ 0 ], 0xffffffffu, request ) || !parse_id( words[ 3 ], ~std::uint64_t{ }, steam_id ) ||
			    !words[ 1 ] || !words[ 2 ] )
				return false;

			swap_message_t parsed{ };
			parsed.m_request  = static_cast< std::uint32_t >( request );
			parsed.m_steam_id = steam_id;
			if( std::strcmp( words[ 1 ], "h" ) == 0 )
				parsed.m_asker = swap_asker_t::host;
			else if( std::strcmp( words[ 1 ], "g" ) == 0 )
				parsed.m_asker = swap_asker_t::guest;
			else
				return false;

			std::size_t step = 0;
			while( step < sizeof( step_words ) / sizeof( step_words[ 0 ] ) &&
			       std::strcmp( words[ 2 ], step_words[ step ] ) != 0 )
				++step;
			if( step == sizeof( step_words ) / sizeof( step_words[ 0 ] ) )
				return false;
			parsed.m_step = static_cast< swap_step_t >( step );

			message = parsed;
			return true;
		}

		bool same_text( const char* left, const char* right ) noexcept {
			return left && right && std::strcmp( left, right ) == 0;
		}
	}

	std::size_t format_swap_message( const swap_message_t& message, char separator, char* buffer,
	                                 std::size_t size ) noexcept {
		if( !buffer || size == 0 )
			return 0;

		const auto step = static_cast< std::size_t >( message.m_step );
		int        written{ -1 };
		if( message.m_request && message.m_steam_id && step < sizeof( step_words ) / sizeof( step_words[ 0 ] ) ) {
			const char side = message.m_asker == swap_asker_t::host ? 'h' : 'g';
			written = std::snprintf( buffer, size, "%u%c%c%c%s%c%llu", static_cast< unsigned >( message.m_request ),
			                         separator, side, separator, step_words[ step ], separator,
			                         static_cast< unsigned long long >( message.m_steam_id ) );
		}
		if( written < 0 || static_cast< std::size_t >( written ) >= size ) {
			buffer[ 0 ] = '\0';
			return 0;
		}

		return static_cast< std::size_t >( written );
	}

	bool parse_swap_line( std::int32_t count, const char* const* arguments, swap_message_t& message ) noexcept {
		return arguments && count == 4 && parse_words( arguments, message );
	}

	bool parse_swap_setting( const char* value, swap_message_t& message ) noexcept {
		// four words between dots, each copied out so the parser sees them alone.
		char        copy[ 64 ];
		const char* words[ 4 ]{ };
		if( !value || std::strlen( value ) >= sizeof( copy ) )
			return false;

		copy_text( copy, value );
		std::size_t count{ };
		char*       word = copy;
		for( char* at = copy;; ++at ) {
			if( *at != '.' && *at != '\0' )
				continue;
			if( count == 4 )
				return false;
			const bool end   = *at == '\0';
			*at              = '\0';
			words[ count++ ] = word;
			word             = at + 1;
			if( end )
				break;
		}

		return count == 4 && parse_words( words, message );
	}

	// ---- HostSwap -------------------------------------------------------------------

	bool HostSwap::complete( ) const noexcept {
		const swap_actions_t& a = m_actions;
		return a.m_send && a.m_post && a.m_read && a.m_steam_id && a.m_leave && a.m_host && a.m_invite && a.m_join &&
		       a.m_invites;
	}

	bool HostSwap::linked( ) const noexcept {
		return m_frame.m_linked && m_frame.m_role != coop_role_t::none && m_frame.m_partner == coop_partner_t::p2sr;
	}

	const char* HostSwap::partner_name( ) const noexcept {
		return m_partner[ 0 ] ? m_partner : "Your partner";
	}

	swap_blocker_t HostSwap::blocker( ) const noexcept {
		const lobby_state_t* lobby = m_frame.m_lobby;
		if( !m_enabled )
			return swap_blocker_t::off;
		if( !complete( ) )
			return swap_blocker_t::incomplete;
		if( m_frame.m_role == coop_role_t::none )
			return swap_blocker_t::not_coop;
		if( m_frame.m_partner == coop_partner_t::splitscreen )
			return swap_blocker_t::splitscreen;
		if( !m_frame.m_linked )
			return swap_blocker_t::link_off;
		if( m_frame.m_partner != coop_partner_t::p2sr )
			return m_frame.m_partner == coop_partner_t::stock ? swap_blocker_t::stock_partner : swap_blocker_t::unknown;
		if( m_frame.m_protocol < swap_protocol )
			return swap_blocker_t::older;
		if( !m_actions.m_steam_id( m_actions.m_context ) )
			return swap_blocker_t::no_steam_id;
		const lobby_role_t role = m_frame.m_role == coop_role_t::host ? lobby_role_t::host : lobby_role_t::guest;
		if( !lobby || lobby->m_role != role )
			return swap_blocker_t::no_session;
		if( std::strcmp( lobby->m_mode, "coop" ) != 0 && std::strcmp( lobby->m_mode, "coop_challenge" ) != 0 )
			return swap_blocker_t::wrong_mode;
		if( m_frame.m_role == coop_role_t::host && !m_frame.m_partner_present )
			return swap_blocker_t::partner_away;
		if( m_phase != swap_phase_t::idle )
			return swap_blocker_t::running;

		return swap_blocker_t::none;
	}

	const char* HostSwap::unavailable( ) const noexcept {
		switch( blocker( ) ) {
		case swap_blocker_t::none:
			return "";
		case swap_blocker_t::off:
			return "the coop lobby or the coop link is off";
		case swap_blocker_t::incomplete:
			return "the client's coop lobby isn't connected to the game";
		case swap_blocker_t::not_coop:
			return "not in online coop";
		case swap_blocker_t::splitscreen:
			return "splitscreen: both players are on this computer";
		case swap_blocker_t::link_off:
			return "the coop link is off";
		case swap_blocker_t::stock_partner:
			return "the partner doesn't run the client";
		case swap_blocker_t::unknown:
			return "the partner's client isn't known yet";
		case swap_blocker_t::older:
			return "the partner's client is older and can't swap hosts";
		case swap_blocker_t::no_steam_id:
			return "this player's Steam account isn't known";
		case swap_blocker_t::no_session:
			return "the coop session isn't the game's own online session";
		case swap_blocker_t::wrong_mode:
			return "only campaign and challenge mode sessions can swap hosts";
		case swap_blocker_t::partner_away:
			return "the partner isn't in the map";
		case swap_blocker_t::running:
			return "a host swap is running";
		}
		return "";
	}

	void HostSwap::set_enabled( bool enabled ) {
		if( enabled == m_enabled )
			return;

		// before go nobody has left, so the swap just stops; after it, it
		// runs to the end, which is the way to a working session.
		if( !enabled && m_phase == swap_phase_t::asking ) {
			speak( m_asker, swap_step_t::cancel );
			finish( "The host swap is off" );
		} else if( !enabled && ( m_phase == swap_phase_t::asked || m_phase == swap_phase_t::agreed ) ) {
			speak( m_asker, m_phase == swap_phase_t::asked ? swap_step_t::decline : swap_step_t::cancel );
			finish( "The host swap is off" );
		}
		m_enabled = enabled;
		changed( );
	}

	// a host's message is a line to its guest; a guest's is its setting.
	bool HostSwap::speak( swap_asker_t asker, swap_step_t step ) {
		const std::uint64_t own  = m_actions.m_steam_id ? m_actions.m_steam_id( m_actions.m_context ) : 0;
		const bool          host = m_frame.m_role == coop_role_t::host;
		char                text[ 64 ];
		if( !format_swap_message( { m_request, asker, step, own }, host ? ' ' : '.', text, sizeof( text ) ) )
			return false;

		return host ? m_actions.m_send && m_actions.m_send( m_actions.m_context, text )
		            : m_actions.m_post && m_actions.m_post( m_actions.m_context, text );
	}

	// a new link, or the link gone: the handshake starts over. a swap that
	// hadn't started yet ends; once go was said the swap's own steps follow
	// the players leaving.
	void HostSwap::follow_link( ) {
		const bool up = linked( );
		if( up == m_link_up && m_frame.m_role == m_link_role )
			return;

		m_link_up    = up;
		m_link_role  = m_frame.m_role;
		m_seen_known = false;
		m_poll       = 0.0f;
		// a guest that agreed and lost its server: the host left before its
		// go arrived (it leaves on its own after handover_seconds) and
		// waits for this player's session, which never comes, so it hosts
		// again; this player takes that invite.
		if( m_phase == swap_phase_t::agreed && m_frame.m_role == coop_role_t::none ) {
			notice( "The host swap didn't get through: your partner hosts again and invites you back" );
			start_joining( true );
		} else if( m_phase == swap_phase_t::asking || m_phase == swap_phase_t::asked ||
		           m_phase == swap_phase_t::agreed )
			finish( "The host swap is off: the coop link to your partner dropped" );
		// the host has the setting itself (the engine reads a guest's setting
		// only for a name the host has); a guest clears a value of an older
		// connection.
		if( up && complete( ) && m_enabled )
			m_actions.m_post( m_actions.m_context, "0" );
	}

	// the guest's setting as the host reads it: only a change is a message.
	void HostSwap::poll( ) {
		m_poll += m_frame.m_frame_time;
		if( m_poll < poll_seconds )
			return;

		m_poll            = 0.0f;
		const char* value = m_actions.m_read ? m_actions.m_read( m_actions.m_context ) : nullptr;
		if( !value || std::strlen( value ) >= sizeof( m_seen ) )
			return;
		if( m_seen_known && same_text( value, m_seen ) )
			return;

		const bool first = !m_seen_known;
		copy_text( m_seen, value );
		m_seen_known = true;
		// the first value read on a link is whatever the guest had: an old one.
		swap_message_t message{ };
		if( !first && parse_swap_setting( value, message ) )
			hear( message );
	}

	bool HostSwap::receive( std::int32_t count, const char* const* arguments ) {
		swap_message_t message{ };
		if( m_frame.m_role != coop_role_t::guest || !parse_swap_line( count, arguments, message ) )
			return false;

		if( m_received_count < sizeof( m_received ) / sizeof( m_received[ 0 ] ) )
			m_received[ m_received_count++ ] = message;
		return true;
	}

	void HostSwap::hear( const swap_message_t& message ) {
		const swap_asker_t own     = own_side( );
		const swap_asker_t partner = own == swap_asker_t::host ? swap_asker_t::guest : swap_asker_t::host;
		const bool         ours    = message.m_asker == m_asker && message.m_request == m_request;
		switch( m_phase ) {
		case swap_phase_t::idle:
			if( message.m_step != swap_step_t::ask || message.m_asker != partner )
				return;
			m_request    = message.m_request;
			m_asker      = partner;
			m_partner_id = message.m_steam_id;
			copy_text( m_partner, m_frame.m_lobby ? m_frame.m_lobby->m_partner_name : "" );
			// this side can't swap: the partner hears no at once.
			if( blocker( ) != swap_blocker_t::none ) {
				speak( m_asker, swap_step_t::decline );
				return;
			}
			enter( swap_phase_t::asked );
			{
				char text[ 160 ];
				std::snprintf( text, sizeof( text ),
				               "%s wants to swap who hosts: press Swap host in the pause menu too", partner_name( ) );
				notice( text );
			}
			return;
		case swap_phase_t::asking:
			if( ours && message.m_step == swap_step_t::accept && own == swap_asker_t::host ) {
				m_partner_id = message.m_steam_id;
				go( );
			} else if( ours && message.m_step == swap_step_t::go && own == swap_asker_t::guest ) {
				m_partner_id = message.m_steam_id;
				start_hosting( false );
			} else if( ours && ( message.m_step == swap_step_t::decline || message.m_step == swap_step_t::cancel ) ) {
				char text[ 128 ];
				std::snprintf( text, sizeof( text ),
				               "The host swap is off: %s didn't press Swap host, or can't swap now", partner_name( ) );
				finish( text );
			} else if( message.m_step == swap_step_t::ask && message.m_asker == partner && own == swap_asker_t::host ) {
				// both asked at once: both agree. the guest's ask goes on,
				// the guest waits for go on it.
				m_request    = message.m_request;
				m_asker      = partner;
				m_partner_id = message.m_steam_id;
				go( );
			}
			return;
		case swap_phase_t::asked:
			if( ours && message.m_step == swap_step_t::cancel ) {
				char text[ 128 ];
				std::snprintf( text, sizeof( text ), "%s called the host swap off", partner_name( ) );
				finish( text );
			}
			return;
		case swap_phase_t::agreed:
			if( ours && message.m_step == swap_step_t::go ) {
				m_partner_id = message.m_steam_id;
				start_hosting( false );
			} else if( ours && ( message.m_step == swap_step_t::cancel || message.m_step == swap_step_t::decline ) ) {
				finish( "The host called the host swap off" );
			}
			return;
		default:
			return;
		}
	}

	bool HostSwap::ask( ) {
		if( m_phase != swap_phase_t::idle || blocker( ) != swap_blocker_t::none )
			return false;

		if( ++m_next == 0 )
			m_next = 1;
		m_request    = m_next;
		m_asker      = own_side( );
		m_partner_id = 0;
		copy_text( m_partner, m_frame.m_lobby->m_partner_name );
		if( !speak( m_asker, swap_step_t::ask ) )
			return false;

		enter( swap_phase_t::asking );
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Swap host: waiting for %s to press it too", partner_name( ) );
		notice( text );
		return true;
	}

	bool HostSwap::accept( ) {
		if( m_phase != swap_phase_t::asked )
			return false;

		if( own_side( ) == swap_asker_t::host ) {
			go( );
			return true;
		}
		if( !speak( m_asker, swap_step_t::accept ) )
			return false;

		enter( swap_phase_t::agreed );
		return true;
	}

	bool HostSwap::cancel( ) {
		if( m_phase != swap_phase_t::asking )
			return false;

		speak( m_asker, swap_step_t::cancel );
		finish( "Host swap called off" );
		return true;
	}

	bool HostSwap::act( ) {
		switch( m_phase ) {
		case swap_phase_t::idle:
			return ask( );
		case swap_phase_t::asked:
			return accept( );
		case swap_phase_t::asking:
			return cancel( );
		default:
			return false;
		}
	}

	// the session the stock "play with a friend" creates for this one: the
	// campaign on "default" (the title picks the hub or the calibration
	// course from the new host's own progress), or challenge mode on the
	// chamber the players are in.
	void HostSwap::set_target( ) {
		const lobby_state_t* lobby     = m_frame.m_lobby;
		const bool           challenge = lobby && std::strcmp( lobby->m_mode, "coop_challenge" ) == 0;
		const char*          map = m_frame.m_map && m_frame.m_map[ 0 ] ? m_frame.m_map : lobby ? lobby->m_map : "";
		m_mode                   = challenge ? lobby_mode_t::challenge : lobby_mode_t::campaign;
		copy_text( m_map, challenge && map[ 0 ] ? map : "default" );
	}

	// the host's agreement: the run ends here, then the guest goes.
	void HostSwap::go( ) {
		if( !linked( ) || !m_frame.m_partner_present ) {
			speak( m_asker, swap_step_t::cancel );
			finish( "The host swap is off: your partner isn't in the map" );
			return;
		}
		set_target( );
		if( m_actions.m_end_run )
			m_actions.m_end_run( m_actions.m_context );
		if( !speak( m_asker, swap_step_t::go ) ) {
			finish( "The host swap couldn't start: the coop link refused it. You still host" );
			return;
		}

		enter( swap_phase_t::handing_over );
		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Swapping hosts: %s hosts a new session and invites you",
		               partner_name( ) );
		notice( text );
	}

	void HostSwap::start_hosting( bool fallback ) {
		if( !fallback ) {
			set_target( );
			if( m_actions.m_end_run )
				m_actions.m_end_run( m_actions.m_context );
		}
		m_fallback = fallback;
		m_step     = 0;
		enter( swap_phase_t::hosting );
		leave( );
		if( !fallback ) {
			char text[ 128 ];
			std::snprintf( text, sizeof( text ), "Swapping hosts: you host a new session and %s joins you",
			               partner_name( ) );
			notice( text );
		}
	}

	void HostSwap::start_joining( bool fallback ) {
		m_fallback = fallback;
		m_step     = 0;
		m_tried    = 0;
		enter( swap_phase_t::joining );
		leave( );
	}

	// out of the server, then out of the session. the disconnect
	// goes first, while the session's Steam connection still carries it,
	// so the partner's server drops this player at once; closed first, the
	// session takes that connection down and the partner's server keeps a
	// player that is gone until it times out. the session closes once the
	// engine says the player is off the server.
	void HostSwap::leave( ) {
		m_closing = m_frame.m_lobby && m_frame.m_lobby->m_role != lobby_role_t::none;
		if( m_frame.m_role != coop_role_t::none && m_actions.m_disconnect &&
		    m_actions.m_disconnect( m_actions.m_context ) )
			return;
		close_session( );
	}

	// the session closes once the player is off the server, or after
	// off_server_seconds whatever the server does. true while it waits.
	bool HostSwap::close_session( ) {
		if( !m_closing )
			return false;
		if( m_frame.m_role != coop_role_t::none && m_elapsed < off_server_seconds )
			return true;
		m_closing = false;
		if( m_frame.m_lobby && m_frame.m_lobby->m_role != lobby_role_t::none )
			m_actions.m_leave( m_actions.m_context );
		return false;
	}

	// the host after go: it leaves its server and session (the server shuts
	// down) and waits for the new one's invite. it goes once the guest's
	// player left the server or the game ended the session itself, and in
	// any case after handover_seconds: the guest's disconnect may never
	// reach this server, which then keeps the player until it times out.
	// the server shutting down takes a guest that didn't leave out
	// of the map too, and that guest waits for this player's invite.
	void HostSwap::step_handing_over( ) {
		if( !m_frame.m_partner_present || m_frame.m_role != coop_role_t::host || m_elapsed >= handover_seconds )
			start_joining( false );
	}

	void HostSwap::step_hosting( ) {
		if( close_session( ) )
			return;
		const lobby_state_t* lobby = m_frame.m_lobby;
		const lobby_role_t   role  = lobby ? lobby->m_role : lobby_role_t::none;
		char                 text[ 160 ];
		bool                 failed{ };
		switch( m_step ) {
		case 0:
			// out of the old session and at the menu, as a stock player
			// would be before creating one.
			if( lobby && role == lobby_role_t::none && m_frame.m_at_menu && m_frame.m_role == coop_role_t::none ) {
				if( m_actions.m_host( m_actions.m_context, m_map, m_mode ) ) {
					m_step    = 1;
					m_elapsed = 0.0f;
				} else {
					failed = true;
				}
			} else if( m_elapsed >= leave_seconds ) {
				failed = true;
			}
			break;
		case 1:
			if( role == lobby_role_t::host && lobby->m_lobby ) {
				const bool invited = m_actions.m_invite( m_actions.m_context, m_partner_id );
				m_step             = 2;
				m_elapsed          = 0.0f;
				if( m_actions.m_hosting )
					m_actions.m_hosting( m_actions.m_context );
				if( !invited ) {
					std::snprintf( text, sizeof( text ),
					               "The invite to %s didn't go out: invite them from the coop lobby", partner_name( ) );
					notice( text );
				}
				changed( );
			} else if( ( lobby && lobby->m_phase == lobby_phase_t::failed ) || m_elapsed >= create_seconds ) {
				failed = true;
			}
			break;
		default:
			if( role == lobby_role_t::host && lobby->m_partner ) {
				std::snprintf( text, sizeof( text ),
				               m_fallback ? "The host swap didn't finish: you host again and %s joined you"
				                          : "You host now and %s joined you: start when you're both ready",
				               partner_name( ) );
				finish( text );
			} else if( role != lobby_role_t::host ) {
				finish( "The host swap ended: the new session closed" );
			} else if( m_elapsed >= join_seconds ) {
				std::snprintf( text, sizeof( text ), "%s didn't join: invite them again from the coop lobby",
				               partner_name( ) );
				finish( text );
			}
			return;
		}
		if( failed )
			hosting_failed( );
	}

	// the new host couldn't host: the former host hosts again, and this
	// player takes its invite. the former host couldn't host again
	// either: nothing more to try by itself.
	void HostSwap::hosting_failed( ) {
		char text[ 160 ];
		if( m_fallback ) {
			std::snprintf( text, sizeof( text ), "The host swap failed: create the lobby again and invite %s",
			               partner_name( ) );
			finish( text );
			return;
		}

		std::snprintf( text, sizeof( text ), "Couldn't create the session: %s hosts again and invites you back",
		               partner_name( ) );
		notice( text );
		start_joining( true );
	}

	// waiting for the partner's invite and taking it the way the stock
	// accept does.
	void HostSwap::step_joining( ) {
		if( close_session( ) )
			return;
		const lobby_state_t* lobby = m_frame.m_lobby;
		const lobby_role_t   role  = lobby ? lobby->m_role : lobby_role_t::none;
		char                 text[ 160 ];
		if( m_step == 0 && lobby && role == lobby_role_t::none && m_frame.m_at_menu ) {
			lobby_invite_t    invites[ invite_capacity ]{ };
			const std::size_t count = m_actions.m_invites( m_actions.m_context, invites, invite_capacity );
			// newest last: the newest from the partner that wasn't tried.
			for( std::size_t index = count; index-- > 0; ) {
				if( invites[ index ].m_from != m_partner_id || !invites[ index ].m_lobby ||
				    invites[ index ].m_lobby == m_tried )
					continue;
				if( m_actions.m_join( m_actions.m_context, invites[ index ].m_lobby ) ) {
					m_tried = invites[ index ].m_lobby;
					m_step  = 1;
				}
				break;
			}
		} else if( m_step == 1 ) {
			if( role == lobby_role_t::guest ) {
				std::snprintf( text, sizeof( text ),
				               m_fallback ? "The host swap didn't finish: %s hosts again and you joined them"
				                          : "%s hosts now and you joined them",
				               partner_name( ) );
				finish( text );
				return;
			}
			// the join failed: a newer invite may still come.
			if( lobby && lobby->m_phase == lobby_phase_t::failed )
				m_step = 0;
		}
		if( m_elapsed < ( m_fallback ? fallback_seconds : invite_seconds ) )
			return;

		if( m_fallback ) {
			std::snprintf( text, sizeof( text ), "The host swap failed: invite %s again from the coop lobby",
			               partner_name( ) );
			finish( text );
			return;
		}
		// the new session never came: this player hosts again and invites
		// the partner back, so neither is left without a host.
		std::snprintf( text, sizeof( text ), "%s's session didn't come: you host again and invite them back",
		               partner_name( ) );
		notice( text );
		start_hosting( true );
	}

	void HostSwap::frame( const swap_frame_t& frame ) {
		m_frame = frame;
		follow_link( );
		if( m_link_up && m_frame.m_role == coop_role_t::host && complete( ) )
			poll( );
		const std::uint8_t received = m_received_count;
		m_received_count            = 0;
		for( std::uint8_t index = 0; index < received && m_frame.m_role == coop_role_t::guest; ++index )
			hear( m_received[ index ] );

		m_elapsed += frame.m_frame_time;
		char text[ 128 ];
		switch( m_phase ) {
		case swap_phase_t::asking:
			if( m_elapsed >= ask_seconds ) {
				speak( m_asker, swap_step_t::cancel );
				std::snprintf( text, sizeof( text ), "%s didn't press Swap host: the host swap is off",
				               partner_name( ) );
				finish( text );
			}
			break;
		case swap_phase_t::asked:
			if( m_elapsed >= answer_seconds ) {
				speak( m_asker, swap_step_t::decline );
				finish( "You didn't press Swap host: the host swap is off" );
			}
			break;
		case swap_phase_t::agreed:
			if( m_elapsed >= go_seconds ) {
				speak( m_asker, swap_step_t::cancel );
				finish( "The host didn't start the swap: it's off" );
			}
			break;
		case swap_phase_t::handing_over:
			step_handing_over( );
			break;
		case swap_phase_t::hosting:
			step_hosting( );
			break;
		case swap_phase_t::joining:
			step_joining( );
			break;
		default:
			break;
		}
	}

	void HostSwap::enter( swap_phase_t phase ) {
		m_phase   = phase;
		m_elapsed = 0.0f;
		changed( );
	}

	void HostSwap::finish( const char* text ) {
		m_phase    = swap_phase_t::idle;
		m_elapsed  = 0.0f;
		m_fallback = false;
		m_step     = 0;
		copy_text( m_result, text );
		notice( text );
		changed( );
	}

	void HostSwap::notice( const char* text ) const {
		if( m_actions.m_notice )
			m_actions.m_notice( m_actions.m_context, text );
	}

	void HostSwap::changed( ) const {
		if( m_actions.m_changed )
			m_actions.m_changed( m_actions.m_context );
	}

	// both players see the same entry: Swap host until they pressed it,
	// Cancel host swap while their press waits for the partner's.
	void HostSwap::view( swap_view_t& view ) const {
		view            = { };
		const bool host = m_frame.m_role == coop_role_t::host;
		switch( m_phase ) {
		case swap_phase_t::idle:
			copy_text( view.m_title, "Swap host" );
			blocker_view( view );
			return;
		case swap_phase_t::asking:
			view.m_shown   = true;
			view.m_can_act = true;
			copy_text( view.m_title, "Cancel host swap" );
			std::snprintf( view.m_note, sizeof( view.m_note ), "Waiting for %s to press Swap host too",
			               partner_name( ) );
			return;
		case swap_phase_t::asked:
			view.m_shown   = true;
			view.m_can_act = true;
			copy_text( view.m_title, "Swap host" );
			std::snprintf( view.m_note, sizeof( view.m_note ),
			               host ? "%s pressed it: press it too and they host. The run ends"
			                    : "%s pressed it: press it too and you host. The run ends",
			               partner_name( ) );
			return;
		default:
			view.m_shown   = true;
			view.m_waiting = true;
			copy_text( view.m_title, "Swapping hosts" );
			copy_text( view.m_note, m_phase == swap_phase_t::agreed ? "Waiting for the host to start it"
			                                                        : "Both of you go to a new session" );
			return;
		}
	}

	// the entry with no swap going on: whether it shows, and what keeps it
	// from acting.
	void HostSwap::blocker_view( swap_view_t& view ) const {
		switch( blocker( ) ) {
		case swap_blocker_t::none:
			view.m_shown   = true;
			view.m_can_act = true;
			std::snprintf( view.m_note, sizeof( view.m_note ),
			               m_frame.m_role == coop_role_t::host ? "%s hosts instead once you both press it"
			                                                   : "You host instead once you and %s press it",
			               partner_name( ) );
			return;
		// where a swap never can be, there is no entry.
		case swap_blocker_t::not_coop:
		case swap_blocker_t::splitscreen:
		case swap_blocker_t::stock_partner:
			return;
		// everywhere else it shows greyed and says why: hidden,
		// a player whose partner runs the client can't tell it exists.
		case swap_blocker_t::off:
		case swap_blocker_t::incomplete:
			copy_text( view.m_note, "Needs the client's coop lobby and Coop link (Settings, Challenge mode) on" );
			break;
		case swap_blocker_t::link_off:
			copy_text( view.m_note, "Needs Coop link on (Settings, Challenge mode)" );
			break;
		case swap_blocker_t::unknown:
			copy_text( view.m_note, "Checking whether your partner runs the client" );
			break;
		case swap_blocker_t::older:
			copy_text( view.m_note, "Your partner's client is too old to swap hosts: they need to update it" );
			break;
		case swap_blocker_t::no_steam_id:
			copy_text( view.m_note, "Your Steam account isn't known yet" );
			break;
		case swap_blocker_t::no_session:
			copy_text( view.m_note, "Only in a session from the coop lobby or Play with a friend" );
			break;
		case swap_blocker_t::wrong_mode:
			copy_text( view.m_note, "Only in campaign and challenge mode sessions" );
			break;
		case swap_blocker_t::partner_away:
			std::snprintf( view.m_note, sizeof( view.m_note ), "Once %s is in the map", partner_name( ) );
			break;
		case swap_blocker_t::running:
			break;
		}
		view.m_shown = true;
	}

	void HostSwap::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		static constexpr const char* phases[]{ "idle",         "asking",  "asked",  "agreed",
		                                       "handing over", "hosting", "joining" };
		const char*                  why = unavailable( );
		char                         line[ 320 ];
		std::snprintf( line, sizeof( line ), "[p2sr]   coop host swap: %s%s; %s%s",
		               phases[ static_cast< std::size_t >( m_phase ) ], m_fallback ? " (falling back)" : "",
		               why[ 0 ] ? "not offered: " : "offered: Swap host in the pause menu or p2sr_coop_swap_host",
		               why );
		print( context, line );
		if( m_result[ 0 ] ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     last host swap: %s", m_result );
			print( context, line );
		}
	}

}
