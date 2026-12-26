#include "host_swap.h"

#include "partner_name.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// the host swap: when it can be asked for, the handshake over the coop link, and its phases.
namespace p2sr::coop {
	// -- what a swap needs --

	bool HostSwap::complete( ) const noexcept {
		const swap_actions_t& a = m_actions;

		const bool link    = a.m_send && a.m_post && a.m_read;
		const bool session = a.m_leave && a.m_host && a.m_invite && a.m_start;
		const bool joining = a.m_join && a.m_invites;

		return link && session && joining && a.m_steam_id;
	}

	bool HostSwap::linked( ) const noexcept {
		if( !m_frame.m_linked || m_frame.m_role == coop_role_t::none )
			return false;

		return m_frame.m_partner == coop_partner_t::p2sr;
	}

	swap_blocker_t HostSwap::blocker( ) const noexcept {
		const lobby_state_t* lobby = m_frame.m_lobby;

		// is there a partner on another computer who could swap at all?
		if( m_frame.m_role == coop_role_t::none )
			return swap_blocker_t::not_coop;

		if( m_frame.m_partner == coop_partner_t::splitscreen )
			return swap_blocker_t::splitscreen;

		if( m_frame.m_partner == coop_partner_t::stock )
			return swap_blocker_t::stock_partner;

		// is this client ready for it?
		if( !m_enabled )
			return swap_blocker_t::off;

		if( !complete( ) )
			return swap_blocker_t::incomplete;

		// can both clients talk about it?
		if( !m_frame.m_linked )
			return swap_blocker_t::link_off;

		if( m_frame.m_partner != coop_partner_t::p2sr )
			return swap_blocker_t::unknown;

		if( m_frame.m_protocol < swap_protocol )
			return swap_blocker_t::older;

		if( !m_actions.m_steam_id( m_actions.m_context ) )
			return swap_blocker_t::no_steam_id;

		// is this the game's own session, of a kind that can be made again?
		const lobby_role_t role = m_frame.m_role == coop_role_t::host ? lobby_role_t::host : lobby_role_t::guest;

		if( !lobby || lobby->m_role != role )
			return swap_blocker_t::no_session;

		if( std::strcmp( lobby->m_mode, "coop" ) != 0 && std::strcmp( lobby->m_mode, "coop_challenge" ) != 0 )
			return swap_blocker_t::wrong_mode;

		// is everyone there, and no swap running?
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

		case swap_blocker_t::not_coop:
			return "not in online coop";

		case swap_blocker_t::splitscreen:
			return "splitscreen: both players are on this computer";

		case swap_blocker_t::stock_partner:
			return "the partner doesn't run the client";

		case swap_blocker_t::off:
			return "the coop lobby or the coop link is off";

		case swap_blocker_t::incomplete:
			return "the client's coop lobby or the coop link couldn't start";

		case swap_blocker_t::link_off:
			return "the coop link is off";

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

		// before go nobody has left, so the swap just stops. after it, it runs on: that is the way to a
		// working session.
		if( !enabled && m_phase == swap_phase_t::asking ) {
			speak( m_asker, swap_step_t::cancel );
			finish( "The host swap is off" );
		}
		else if( !enabled && ( m_phase == swap_phase_t::asked || m_phase == swap_phase_t::agreed ) ) {
			speak( m_asker, m_phase == swap_phase_t::asked ? swap_step_t::decline : swap_step_t::cancel );
			finish( "The host swap is off" );
		}

		m_enabled = enabled;
		changed( );
	}

	// -- the handshake --
	// a host's message is a line to its guest; a guest's is its setting.
	bool HostSwap::speak( swap_asker_t asker, swap_step_t step ) {
		const std::uint64_t own  = m_actions.m_steam_id ? m_actions.m_steam_id( m_actions.m_context ) : 0;
		const bool          host = m_frame.m_role == coop_role_t::host;

		char text[ 64 ];

		swap_message_t message{ };
		message.m_request  = m_request;
		message.m_asker    = asker;
		message.m_step     = step;
		message.m_steam_id = own;

		if( !format_swap_message( message, host ? ' ' : '.', text, sizeof( text ) ) )
			return false;

		if( host )
			return m_actions.m_send && m_actions.m_send( m_actions.m_context, text );

		return m_actions.m_post && m_actions.m_post( m_actions.m_context, text );
	}

	// a new link, or the link gone: the handshake starts over. once go was said, the swap's own steps
	// follow the players leaving.
	void HostSwap::follow_link( ) {
		const bool up = linked( );
		if( up == m_link_up && m_frame.m_role == m_link_role )
			return;

		// forget what the last link said.
		m_link_up    = up;
		m_link_role  = m_frame.m_role;
		m_seen_known = false;
		m_poll       = 0.0f;

		const bool waiting = m_phase == swap_phase_t::asking || m_phase == swap_phase_t::asked;
		const bool agreed  = m_phase == swap_phase_t::agreed;

		// a guest that agreed and lost its server: the host left before its go arrived, waits for a
		// session that never comes and then hosts again. this player takes that invite.
		if( agreed && m_frame.m_role == coop_role_t::none ) {
			notice( "The host swap didn't get through: your partner hosts again and invites you back" );
			start_joining( true );
		}
		else if( waiting || agreed )
			finish( "The host swap is off: the coop link to your partner dropped" );

		// the engine reads a guest's setting only for a name the host has too; a guest clears a value of an
		// older connection.
		if( up && complete( ) && m_enabled )
			m_actions.m_post( m_actions.m_context, "0" );
	}

	// the guest's setting as the host reads it, null without one that fits.
	const char* HostSwap::read_setting( ) const {
		const char* value = m_actions.m_read ? m_actions.m_read( m_actions.m_context ) : nullptr;
		return value && std::strlen( value ) < sizeof( m_seen ) ? value : nullptr;
	}

	void HostSwap::savestate_loaded( ) {
		const char* value = m_seen_known ? read_setting( ) : nullptr;
		if( value )
			copy_text( m_seen, value );
	}

	// only a change of the guest's setting is a message.
	void HostSwap::poll( ) {
		// time to look again?
		m_poll += m_frame.m_frame_time;
		if( m_poll < poll_seconds )
			return;

		m_poll = 0.0f;

		// did it change?
		const char* value = read_setting( );
		if( !value || ( m_seen_known && std::strcmp( value, m_seen ) == 0 ) )
			return;

		const bool first = !m_seen_known;
		copy_text( m_seen, value );
		m_seen_known = true;

		// the first value on a link is whatever the guest had: an old one.
		swap_message_t message{ };
		if( !first && parse_swap_setting( value, message ) )
			hear( message );
	}

	bool HostSwap::receive( std::int32_t count, const char* const* arguments ) {
		swap_message_t message{ };
		if( m_frame.m_role != coop_role_t::guest || !parse_swap_line( count, arguments, message ) )
			return false;

		// kept until the next frame.
		if( m_received_count < sizeof( m_received ) / sizeof( m_received[ 0 ] ) )
			m_received[ m_received_count++ ] = message;

		return true;
	}

	void HostSwap::hear( const swap_message_t& message ) {
		switch( m_phase ) {
		case swap_phase_t::idle:
			hear_ask( message );
			return;

		case swap_phase_t::asking:
			hear_answer( message );
			return;

		case swap_phase_t::asked:
			// the partner withdrew.
			if( ours( message ) && message.m_step == swap_step_t::cancel ) {
				char text[ 128 ];
				std::snprintf( text, sizeof( text ), "%s called the host swap off", partner_at_start( m_partner ) );
				finish( text );
			}

			return;

		case swap_phase_t::agreed:
			hear_go( message );
			return;

		default:
			return;
		}
	}

	// is it about the swap that runs?
	bool HostSwap::ours( const swap_message_t& message ) const noexcept {
		return message.m_asker == m_asker && message.m_request == m_request;
	}

	// idle: the partner may ask for a swap.
	void HostSwap::hear_ask( const swap_message_t& message ) {
		if( message.m_step != swap_step_t::ask || message.m_asker != partner_side( ) )
			return;

		// remember who asked for what.
		m_request    = message.m_request;
		m_asker      = message.m_asker;
		m_partner_id = message.m_steam_id;
		copy_text( m_partner, m_frame.m_lobby ? m_frame.m_lobby->m_partner_name : "" );

		// this side can't swap: the partner hears no at once.
		if( blocker( ) != swap_blocker_t::none ) {
			speak( m_asker, swap_step_t::decline );
			return;
		}

		// otherwise it is this player's turn to press.
		enter( swap_phase_t::asked );

		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "%s wants to swap who hosts: press Swap host in the pause menu too",
		               partner_at_start( m_partner ) );
		notice( text );
	}

	// asking: what the partner says to this player's ask.
	void HostSwap::hear_answer( const swap_message_t& message ) {
		const bool        host = own_side( ) == swap_asker_t::host;
		const swap_step_t step = message.m_step;

		// both asked at once: both agree. the guest's ask goes on, and the guest waits for go on it.
		if( !ours( message ) ) {
			if( host && step == swap_step_t::ask && message.m_asker == partner_side( ) ) {
				m_request    = message.m_request;
				m_asker      = message.m_asker;
				m_partner_id = message.m_steam_id;
				go( );
			}

			return;
		}

		// yes: the host starts the swap, a guest hosts now.
		if( host && step == swap_step_t::accept ) {
			m_partner_id = message.m_steam_id;
			go( );
		}
		else if( !host && step == swap_step_t::go ) {
			m_partner_id = message.m_steam_id;
			start_hosting( false );
		}

		// no.
		else if( step == swap_step_t::decline || step == swap_step_t::cancel ) {
			char text[ 128 ];
			std::snprintf( text, sizeof( text ), "The host swap is off: %s didn't press Swap host, or can't swap now",
			               partner_inside( m_partner ) );
			finish( text );
		}
	}

	// agreed: the host starts it or calls it off.
	void HostSwap::hear_go( const swap_message_t& message ) {
		if( !ours( message ) )
			return;

		const swap_step_t step = message.m_step;
		if( step == swap_step_t::go ) {
			m_partner_id = message.m_steam_id;
			start_hosting( false );
		}
		else if( step == swap_step_t::cancel || step == swap_step_t::decline )
			finish( "The host called the host swap off" );
	}

	bool HostSwap::ask( ) {
		if( m_phase != swap_phase_t::idle || blocker( ) != swap_blocker_t::none )
			return false;

		// the next request, never 0.
		if( ++m_next == 0 )
			m_next = 1;

		m_request    = m_next;
		m_asker      = own_side( );
		m_partner_id = 0;
		copy_text( m_partner, m_frame.m_lobby->m_partner_name );

		// tell the partner.
		if( !speak( m_asker, swap_step_t::ask ) )
			return false;

		enter( swap_phase_t::asking );

		char text[ 128 ];
		std::snprintf( text, sizeof( text ), "Swap host: waiting for %s to press it too", partner_inside( m_partner ) );
		notice( text );

		return true;
	}

	bool HostSwap::accept( ) {
		if( m_phase != swap_phase_t::asked )
			return false;

		// a host's yes is its go.
		if( own_side( ) == swap_asker_t::host ) {
			go( );
			return true;
		}

		// a guest's yes goes to the host, who starts it.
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

	// what the Swap host entry does now.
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

	// -- the swap, frame by frame --
	void HostSwap::frame( const swap_frame_t& frame ) {
		m_frame = frame;
		follow_link( );

		// the host reads its guest's setting.
		if( m_link_up && m_frame.m_role == coop_role_t::host && complete( ) )
			poll( );

		// the guest hears the lines that came since the last frame.
		const std::uint8_t received = m_received_count;
		m_received_count            = 0;

		for( std::uint8_t index = 0; index < received && m_frame.m_role == coop_role_t::guest; ++index )
			hear( m_received[ index ] );

		// the phase's own step, or its end when nobody answers.
		m_elapsed += frame.m_frame_time;
		step( );
		follow_cover( );
	}

	void HostSwap::step( ) {
		char text[ 128 ];

		switch( m_phase ) {
		case swap_phase_t::asking:
			if( m_elapsed >= ask_seconds ) {
				speak( m_asker, swap_step_t::cancel );
				std::snprintf( text, sizeof( text ), "%s didn't press Swap host: the host swap is off",
				               partner_at_start( m_partner ) );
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

	// the next phase, its clock at 0.
	void HostSwap::enter( swap_phase_t phase ) {
		m_phase   = phase;
		m_elapsed = 0.0f;
		changed( );
	}

	// the swap is over, and text says how it went.
	void HostSwap::finish( const char* text ) {
		m_phase    = swap_phase_t::idle;
		m_elapsed  = 0.0f;
		m_fallback = false;
		copy_text( m_result, text );
		notice( text );
		uncover( );
		changed( );
	}

	// it is over without the map, so the player has to know.
	void HostSwap::fail( const char* text ) {
		show_steps( );
		finish( text );
	}

	void HostSwap::notice( const char* text ) const {
		if( !m_hidden && m_actions.m_notice )
			m_actions.m_notice( m_actions.m_context, text );
	}

	void HostSwap::changed( ) const {
		if( m_actions.m_changed )
			m_actions.m_changed( m_actions.m_context );
	}

	// -- the loading screen over the swap --
	void HostSwap::hide_steps( ) {
		m_hidden         = m_actions.m_cover && m_actions.m_cover( m_actions.m_context, m_map, steps_done( ) );
		m_hidden_seconds = 0.0f;
	}

	// something failed, or it takes long: from here on the player sees where the swap is.
	void HostSwap::show_steps( ) {
		if( !m_hidden )
			return;

		uncover( );

		// a new session that is up has its lobby.
		if( m_phase == swap_phase_t::hosting && m_hosting > hosting_step_t::invite )
			open_lobby( );
	}

	void HostSwap::uncover( ) {
		if( !m_hidden )
			return;

		m_hidden = false;
		if( m_actions.m_uncover )
			m_actions.m_uncover( m_actions.m_context );
	}

	// the loading screen's bar follows the steps.
	void HostSwap::follow_cover( ) {
		if( !m_hidden )
			return;

		m_hidden_seconds += m_frame.m_frame_time;
		const bool late = m_hidden_seconds >= hidden_seconds;
		if( !late && m_actions.m_cover( m_actions.m_context, m_map, steps_done( ) ) )
			return;

		show_steps( );
		notice( "Swapping hosts takes longer than usual" );
	}

	// both players' steps count up to 4.
	std::int32_t HostSwap::steps_done( ) const noexcept {
		if( m_phase == swap_phase_t::hosting )
			return static_cast< std::int32_t >( m_hosting );

		return m_phase == swap_phase_t::joining ? static_cast< std::int32_t >( m_joining ) + 1 : 0;
	}

	// -- what the player sees --
	// both players see the same entry: Swap host until they pressed it, Cancel host swap while their
	// press waits.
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
			               partner_inside( m_partner ) );
			return;

		case swap_phase_t::asked:
			view.m_shown   = true;
			view.m_can_act = true;
			copy_text( view.m_title, "Swap host" );
			std::snprintf( view.m_note, sizeof( view.m_note ),
			               host ? "%s pressed it: press it too and they host. The run ends"
			                    : "%s pressed it: press it too and you host. The run ends",
			               partner_at_start( m_partner ) );
			return;

		default:
			view.m_shown   = true;
			view.m_waiting = true;
			copy_text( view.m_title, "Swapping hosts" );
			copy_text( view.m_note, "Both of you go to a new session" );
			if( m_phase == swap_phase_t::agreed )
				copy_text( view.m_note, "Waiting for the host to start it" );

			return;
		}
	}

	// the entry with no swap going on: whether it shows, and what keeps it from acting.
	void HostSwap::blocker_view( swap_view_t& view ) const {
		// the session's own partner: the last swap may have been with someone else.
		const char* partner = m_frame.m_lobby ? m_frame.m_lobby->m_partner_name : "";

		switch( blocker( ) ) {
		case swap_blocker_t::none:
			view.m_shown   = true;
			view.m_can_act = true;

			if( m_frame.m_role == coop_role_t::host )
				std::snprintf( view.m_note, sizeof( view.m_note ), "%s hosts instead once you both press it",
				               partner_at_start( partner ) );
			else
				std::snprintf( view.m_note, sizeof( view.m_note ), "You host instead once you and %s press it",
				               partner_inside( partner ) );

			return;

		// where a swap never can be, there is no entry.
		case swap_blocker_t::not_coop:
		case swap_blocker_t::splitscreen:
		case swap_blocker_t::stock_partner:
			return;

		// everywhere else it shows greyed and says why: hidden, a player can't tell it exists.
		case swap_blocker_t::off:
		case swap_blocker_t::incomplete:
			copy_text( view.m_note, "Needs the client's coop lobby and Share timer and splits (Settings > Coop)" );
			break;

		case swap_blocker_t::link_off:
			copy_text( view.m_note, "Needs Share timer and splits (Settings > Coop)" );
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
			copy_text( view.m_note, "Once your partner is in the map" );
			break;

		case swap_blocker_t::running:
			break;
		}

		view.m_shown = true;
	}

	void HostSwap::print_status( print_fn_t print, void* context ) const {
		if( !print )
			return;

		static constexpr const char* phases[]{ "idle", "asking", "asked", "agreed", "handing over", "hosting", "joining" };
		const char*                  why = unavailable( );
		char                         line[ 320 ];

		std::snprintf( line, sizeof( line ), "[p2sr]   coop host swap: %s%s; %s%s",
		               phases[ static_cast< std::size_t >( m_phase ) ], m_fallback ? " (falling back)" : "",
		               why[ 0 ] ? "not offered: " : "offered: Swap host in the pause menu or p2sr_coop_swap_host",
		               why );
		print( context, line );

		// how the last one ended.
		if( m_result[ 0 ] ) {
			std::snprintf( line, sizeof( line ), "[p2sr]     last host swap: %s", m_result );
			print( context, line );
		}
	}

}
