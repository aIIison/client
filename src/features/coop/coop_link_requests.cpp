#include "coop_link.h"
#include "host_swap.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// what one player asks of the other over the coop link: the progress reset, the
// host swap, the host's mode, a guest's restart and bookmark, the spawn fix.
// savestates are in coop_link_savestates.cpp.
namespace p2sr::coop {
	// a line of a kind with its own listener, to the guest.
	bool Link::send_words( const char* kind, const char* message ) {
		char      text[ max_coop_line + 1 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s", kind, message );
		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( text ) )
			return false;

		if( !m_sources.m_send( m_sources.m_context, text ) )
			return false;

		++m_lines;
		return true;
	}

	// the host's answer to a request of its guest.
	void Link::send_answer( const char* kind, const char* id, const char* answer ) {
		char      text[ 64 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s %s", kind, id, answer );
		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( text ) )
			return;

		if( m_sources.m_send( m_sources.m_context, text ) )
			++m_lines;
	}

	// -- the progress reset --

	// a request's id as text.
	void Link::format_id( std::uint32_t session, std::uint32_t request, char* buffer, std::size_t size ) const {
		std::snprintf( buffer, size, "%u.%u", static_cast< unsigned >( session ), static_cast< unsigned >( request ) );
	}

	bool Link::send_reset( std::uint32_t request ) {
		if( !m_sources.m_events )
			return false;

		// is there a guest to ask?
		follow_role( );
		if( !request || !connected( coop_role_t::host ) )
			return false;

		// the host sets the same setting first: the engine only reads a guest's setting of a name the host
		// has itself.
		char answer[ 32 ];
		format_id( m_sources.m_session, request, answer, sizeof( answer ) );
		set_setting( reset_setting, answer );

		// the line that asks.
		sync_line_t line{ };
		line.m_kind    = sync_kind_t::reset_progress;
		line.m_session = m_sources.m_session;
		line.m_attempt = request;

		return host_send( line );
	}

	bool Link::reset_confirmed( std::uint32_t request ) const {
		if( !request || !connected( coop_role_t::host ) )
			return false;

		// the answer it would give to this request.
		char answer[ 32 ];
		format_id( m_sources.m_session, request, answer, sizeof( answer ) );
		const char* value = m_sources.m_partner_setting( m_sources.m_context, reset_setting );

		return value && std::strcmp( value, answer ) == 0;
	}

	// -- a workshop map --

	bool Link::send_workshop( const char* message ) {
		return connected( coop_role_t::host ) && send_words( workshop_line_kind, message );
	}

	bool Link::ask_workshop( const char* message ) {
		if( !m_sources.m_ask || !connected( coop_role_t::guest ) )
			return false;

		char      line[ max_coop_line + 1 ];
		const int written = std::snprintf( line, sizeof( line ), "%s %s", workshop_line_kind, message );

		return written > 0 && static_cast< std::size_t >( written ) < sizeof( line ) &&
		       m_sources.m_ask( m_sources.m_context, line );
	}

	// -- the host swap --

	bool Link::send_swap( const char* message ) {
		if( !m_sources.m_events || !message )
			return false;

		follow_role( );
		return linked( coop_role_t::host ) && send_words( swap_line_kind, message );
	}

	bool Link::post_swap( const char* value ) {
		if( !m_sources.m_events || !value )
			return false;

		// is there a partner to post it for?
		follow_role( );
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == coop_role_t::none || !linked( role ) )
			return false;

		return set_setting( swap_setting, value );
	}

	const char* Link::partner_swap( ) const {
		if( !m_sources.m_events || !linked( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, swap_setting );
		return value ? value : "";
	}

	// -- the host's mode --

	// a new coop session starts over.
	void Link::mode_follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_mode_role )
			return;

		m_mode_role    = role;
		m_mode_sent    = false;
		m_mode_wait    = 0;
		m_host_mode    = false;
		m_mode_pending = false;
	}

	void Link::host_send_mode( ) {
		// a guest that left is told again when one comes back.
		if( !connected( coop_role_t::host ) ) {
			m_mode_sent = false;
			return;
		}

		// the guest knows the mode already.
		const run_mode_t mode = m_sources.m_mode( m_sources.m_context );
		if( m_mode_sent && mode == m_sent_mode )
			return;

		// a send failed a moment ago: wait before the next try.
		if( m_mode_wait > 0 ) {
			--m_mode_wait;
			return;
		}

		// tell the guest.
		char text[ 32 ];
		std::snprintf( text, sizeof( text ), "%s %s", mode_line_kind, run_mode_name( mode ) );
		if( !m_sources.m_send( m_sources.m_context, text ) ) {
			// about a second between tries, so a failing send costs nothing per frame.
			m_mode_wait = mode_retry_frames;
			return;
		}

		// it went out.
		m_mode_sent = true;
		m_sent_mode = mode;
		++m_lines;
	}

	// the host's mode line, on the guest's side.
	bool Link::guest_take_mode( std::int32_t count, const char* const* arguments ) {
		mode_follow_role( );
		if( count != 1 || !arguments[ 0 ] )
			return false;

		if( !connected( coop_role_t::guest ) || !m_mode_listener )
			return false;

		// which mode is it?
		run_mode_t mode{ };
		if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::run ) ) == 0 )
			mode = run_mode_t::run;
		else if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::practice ) ) == 0 )
			mode = run_mode_t::practice;
		else
			return false;

		// applied on the next frame: the line runs as a command the server sent, and the engine refuses
		// commands the switch runs from inside it (a guest's noclip 0 when it leaves practice).
		m_host_mode    = true;
		m_pending_mode = mode;
		m_mode_pending = true;

		return true;
	}

	bool Link::host_leads_mode( ) const {
		if( !m_host_mode || !m_sources.m_events )
			return false;

		return m_sources.m_role( m_sources.m_context ) == m_mode_role && connected( coop_role_t::guest );
	}

	void Link::on_frame( const frame_event_t& event ) {
		// at the menu the connection is over, also when the same two players meet again: a guest that started its game
		// again has nothing of the run.
		if( event.m_state && at_menu( *event.m_state ) )
			follow_role( );

		// how many requests the guest sent this second.
		asks_follow_role( );
		count_asks( event.m_frame_time );

		set_late_settings( );
		host_poll_restart( event.m_state );

		// what of the host's run waits for its guest.
		if( m_host_fullgame.m_waiting )
			host_fullgame_flush( );

		// the host reset this guest's progress.
		if( m_reset_answer[ 0 ] )
			look_for_reset( event.m_frame_time );

		// what the host said of a workshop map.
		if( m_workshop )
			m_workshop->frame( );

		// is there a mode to share?
		if( !m_sources.m_mode )
			return;

		// the host tells its guest the mode.
		mode_follow_role( );
		if( m_mode_role == coop_role_t::host )
			host_send_mode( );

		// the guest takes the mode that came.
		if( m_mode_pending && host_leads_mode( ) && m_mode_listener ) {
			m_mode_pending = false;
			m_mode_listener( m_mode_context, m_pending_mode );
		}
	}

	// starts the count of a guest's requests over once a second.
	void Link::count_asks( float frame_time ) {
		m_ask_window += frame_time;
		if( m_ask_window < 1.0f )
			return;

		m_ask_window       = 0.0f;
		m_ask_window_count = 0;
	}

	// -- the guest's restart request --

	bool Link::request_restart( ) {
		if( !m_sources.m_events || !connected( coop_role_t::guest ) )
			return false;

		// the request's id: this session and the next number.
		char id[ sizeof( m_restart_pending ) ];
		std::snprintf( id, sizeof( id ), "%u.%u", static_cast< unsigned >( m_sources.m_session ),
		               static_cast< unsigned >( m_restart_request + 1 ) );

		if( !set_setting( restart_setting, id ) )
			return false;

		// now wait for its answer.
		++m_restart_request;
		++m_restarts;
		copy_text( m_restart_pending, id );

		return true;
	}

	// both may press Restart: the host is loading by the time the guest's request gets there, and would restart the new run.
	void Link::withdraw_restart( ) {
		if( !m_restart_pending[ 0 ] )
			return;

		set_setting( restart_setting, coop_setting_none );
		m_restart_pending[ 0 ] = '\0';
	}

	void Link::host_poll_restart( const game_state_t* state ) {
		// a guest that left is set up again when one comes back.
		if( !connected( coop_role_t::host ) ) {
			m_restart_ready = false;

			if( m_guest_known )
				follow_missing_guest( state );

			return;
		}

		if( !m_restart_ready )
			follow_new_guest( );

		if( m_in_level )
			m_between_levels = false;

		// time to look again?
		if( m_restart_wait > 0 ) {
			--m_restart_wait;
			return;
		}

		m_restart_wait = restart_poll_frames;

		// the engine only reads a guest's setting of a name the host has set itself, so set it first.
		if( !m_restart_ready ) {
			m_restart_ready = set_setting( restart_setting, "0" );
			return;
		}

		// a new guest's first value belongs to an older connection: note it, never act on it.
		if( !m_restart_known ) {
			note_restart( );
			return;
		}

		// is there a new request?
		const char* value = m_sources.m_partner_setting( m_sources.m_context, restart_setting );
		if( !value || !value[ 0 ] || std::strcmp( value, m_restart_seen ) == 0 )
			return;

		// act on it once, whatever the answer.
		copy_text( m_restart_seen, value );
		if( request_id( value ) )
			answer_restart( value );
	}

	// at a level change the host's own client is off its server for a moment, and its guest goes unknown with it: the same
	// guest comes back. one that leaves any other time takes its requests and what waits for it along.
	void Link::follow_missing_guest( const game_state_t* state ) {
		if( m_sources.m_role( m_sources.m_context ) != coop_role_t::host )
			m_between_levels = true;

		const bool in_menu = state && at_menu( *state );
		if( !m_between_levels || in_menu )
			forget_guest( );
	}

	// somebody else may have come while the level changed.
	void Link::follow_new_guest( ) {
		const std::uint64_t id = m_sources.m_partner_id ? m_sources.m_partner_id( m_sources.m_context ) : 0;
		if( m_guest_known && id != m_guest_id )
			forget_guest( );

		m_guest_known = true;
		m_guest_id    = id;
	}

	void Link::forget_guest( ) {
		m_guest_known                   = false;
		m_restart_known                 = false;
		m_host_fullgame.m_guest_follows = false;
		m_host_fullgame.m_end           = { };
	}

	// what the guest's setting has now is an old request.
	void Link::note_restart( ) {
		const char* value = m_sources.m_partner_setting( m_sources.m_context, restart_setting );
		copy_text( m_restart_seen, value ? value : "" );
		m_restart_known = true;
	}

	// restarts as the guest asked, and tells it how that went.
	void Link::answer_restart( const char* id ) {
		const restart_answer_t answer = m_restart_listener ? m_restart_listener( m_restart_context )
		                                                   : restart_answer_t::refused;
		if( answer == restart_answer_t::done )
			++m_restarts;

		send_answer( restart_line_kind, id, restart_answer_name( answer ) );
	}

	bool Link::guest_take_restart( std::int32_t count, const char* const* arguments ) {
		// is it an answer from the host?
		restart_answer_t answer{ };
		if( count != 2 || !arguments[ 0 ] )
			return false;

		if( !connected( coop_role_t::guest ) || !parse_restart_answer( arguments[ 1 ], answer ) )
			return false;

		// only the latest request's answer counts, and only once.
		if( !m_restart_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_restart_pending ) != 0 )
			return false;

		m_restart_pending[ 0 ] = '\0';
		if( m_restart_answer_listener )
			m_restart_answer_listener( m_restart_answer_context, answer );

		return true;
	}

	// -- the guest's requests to its host --

	// the version the partner speaks; 0 without P2SR.
	std::int32_t Link::partner_protocol( ) const {
		return m_sources.m_protocol ? m_sources.m_protocol( m_sources.m_context ) : 0;
	}

	// a new connection starts the counts over.
	void Link::asks_follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_ask_role )
			return;

		m_ask_role               = role;
		m_teleports              = 0;
		m_ask_window_count       = 0;
		m_teleport_pending[ 0 ]  = '\0';
		m_savestate_pending[ 0 ] = '\0';
	}

	// one request's line, under the id after the last one's.
	bool Link::send_ask( const char* line ) {
		if( !m_sources.m_ask( m_sources.m_context, line ) )
			return false;

		++m_ask_request;
		++m_ask_window_count;

		return true;
	}

	// a guest's line goes to the taker of its kind.
	bool Link::receive_ask( std::int32_t count, const char* const* arguments ) {
		if( !m_sources.m_events || !connected( coop_role_t::host ) )
			return false;

		if( count < 1 || !arguments || !arguments[ 0 ] )
			return false;

		asks_follow_role( );

		if( std::strcmp( arguments[ 0 ], teleport_line_kind ) == 0 )
			return host_take_teleport( count - 1, arguments + 1 );

		if( std::strcmp( arguments[ 0 ], savestate_line_kind ) == 0 )
			return host_take_savestate( count - 1, arguments + 1 );

		if( std::strcmp( arguments[ 0 ], workshop_line_kind ) == 0 )
			return m_workshop && m_workshop->take_from_guest( count - 1, arguments + 1 );

		return false;
	}

	// -- the guest's bookmark --

	// why the guest can't ask now, for the player; null when it can.
	const char* Link::teleport_problem( ) const {
		if( !m_sources.m_events || !m_sources.m_ask || !connected( coop_role_t::guest ) )
			return "your host doesn't run P2SR, and only the host's game can move a player";

		if( partner_protocol( ) < coop_teleport_protocol )
			return "your host's P2SR is older; both players need this version";

		if( m_ask_window_count >= max_asks_per_second )
			return "more than 10 requests in one second; wait a moment";

		return nullptr;
	}

	bool Link::request_teleport( const teleport_request_t& request ) {
		if( !m_sources.m_events )
			return false;

		asks_follow_role( );
		if( teleport_problem( ) )
			return false;

		// the request's id: this session and the next number.
		char id[ sizeof( m_teleport_pending ) ];
		char line[ max_coop_line + 1 ];
		format_id( m_sources.m_session, m_ask_request + 1, id, sizeof( id ) );

		// send it to the host.
		if( !format_teleport_request( id, request, line, sizeof( line ) ) || !send_ask( line ) )
			return false;

		// now wait for its answer.
		++m_teleports;
		copy_text( m_teleport_pending, id );

		return true;
	}

	bool Link::host_take_teleport( std::int32_t count, const char* const* arguments ) {
		// only a guest of the teleport protocol asks.
		if( partner_protocol( ) < coop_teleport_protocol )
			return false;

		// where does it want to go?
		char               id[ sizeof( m_teleport_pending ) ];
		teleport_request_t request{ };

		if( !parse_teleport_request( count, arguments, id, sizeof( id ), request ) )
			return false;

		// move the player, if the host allows it.
		const coop_teleport_answer_t answer = m_teleport_listener ? m_teleport_listener( m_teleport_context, request )
		                                                          : coop_teleport_answer_t::off;
		if( answer == coop_teleport_answer_t::done )
			++m_teleports;

		send_answer( teleport_line_kind, id, teleport_answer_name( answer ) );
		return true;
	}

	bool Link::guest_take_teleport( std::int32_t count, const char* const* arguments ) {
		// is it an answer from the host?
		coop_teleport_answer_t answer{ };
		if( count != 2 || !arguments[ 0 ] )
			return false;

		if( !connected( coop_role_t::guest ) || !parse_teleport_answer( arguments[ 1 ], answer ) )
			return false;

		// only the latest request's answer counts, and only once.
		asks_follow_role( );
		if( !m_teleport_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_teleport_pending ) != 0 )
			return false;

		m_teleport_pending[ 0 ] = '\0';
		if( m_teleport_answer_listener )
			m_teleport_answer_listener( m_teleport_answer_context, answer );

		return true;
	}

	// -- the coop spawn fix --

	bool Link::send_spawn( const char* message ) {
		if( !m_sources.m_events || !message )
			return false;

		follow_role( );
		return connected( coop_role_t::host ) && send_words( spawn_line_kind, message );
	}

	bool Link::post_spawn( const char* value ) {
		if( !m_sources.m_events || !value )
			return false;

		follow_role( );

		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == coop_role_t::none || !connected( role ) )
			return false;

		return set_setting( spawn_setting, value );
	}

	const char* Link::partner_spawn( ) const {
		if( !connected( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, spawn_setting );
		return value ? value : "";
	}
}
