#include "coop_link.h"
#include "host_swap.h"
#include "text.h"

#include <cstdio>
#include <cstring>

// what one player asks of the other over the coop link: the progress reset, the
// host swap, the host's mode, a guest's restart and bookmark, the spawn fix.
namespace p2sr::coop {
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

	void Link::send_answer( const char* kind, const char* id, const char* answer ) {
		char      text[ 64 ];
		const int written = std::snprintf( text, sizeof( text ), "%s %s %s", kind, id, answer );
		if( written <= 0 || static_cast< std::size_t >( written ) >= sizeof( text ) )
			return;

		if( m_sources.m_send( m_sources.m_context, text ) )
			++m_lines;
	}

	// ---- the progress reset --------------------------------------------------------

	void Link::reset_answer( std::uint32_t session, std::uint32_t request, char* buffer, std::size_t size ) const {
		std::snprintf( buffer, size, "%u.%u", static_cast< unsigned >( session ), static_cast< unsigned >( request ) );
	}

	bool Link::send_reset( std::uint32_t request ) {
		if( !m_sources.m_events )
			return false;

		follow_role( );
		if( !request || !linked( coop_role_t::host ) )
			return false;

		// the host sets the same setting first: the engine only reads a
		// guest's setting of a name the host has itself.
		char answer[ 32 ];
		reset_answer( m_sources.m_session, request, answer, sizeof( answer ) );
		m_sources.m_set_setting( m_sources.m_context, reset_setting, answer );

		sync_line_t line{ };
		line.m_kind    = sync_kind_t::reset_progress;
		line.m_session = m_sources.m_session;
		line.m_attempt = request;
		return host_send( line );
	}

	bool Link::reset_confirmed( std::uint32_t request ) const {
		if( !request || !linked( coop_role_t::host ) )
			return false;

		char answer[ 32 ];
		reset_answer( m_sources.m_session, request, answer, sizeof( answer ) );
		const char* value = m_sources.m_partner_setting( m_sources.m_context, reset_setting );
		return value && std::strcmp( value, answer ) == 0;
	}

	// ---- the host swap -------------------------------------------------------------

	bool Link::send_swap( const char* message ) {
		if( !m_sources.m_events || !message )
			return false;

		follow_role( );
		return linked( coop_role_t::host ) && send_words( swap_line_kind, message );
	}

	bool Link::post_swap( const char* value ) {
		if( !m_sources.m_events || !value )
			return false;

		follow_role( );
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == coop_role_t::none || !linked( role ) )
			return false;

		return m_sources.m_set_setting( m_sources.m_context, swap_setting, value );
	}

	const char* Link::partner_swap( ) const {
		if( !m_sources.m_events || !linked( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, swap_setting );
		return value ? value : "";
	}

	// ---- the host's mode ------------------------------------------------------------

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

		const run_mode_t mode = m_sources.m_mode( m_sources.m_context );
		if( m_mode_sent && mode == m_sent_mode )
			return;
		if( m_mode_wait > 0 ) {
			--m_mode_wait;
			return;
		}

		char text[ 32 ];
		std::snprintf( text, sizeof( text ), "%s %s", mode_line_kind, run_mode_name( mode ) );
		if( !m_sources.m_send( m_sources.m_context, text ) ) {
			// about a second between tries, so a failing send costs nothing per frame.
			m_mode_wait = mode_retry_frames;
			return;
		}

		m_mode_sent = true;
		m_sent_mode = mode;
		++m_lines;
	}

	bool Link::guest_take_mode( std::int32_t count, const char* const* arguments ) {
		mode_follow_role( );
		if( count != 1 || !arguments[ 0 ] )
			return false;
		if( !connected( coop_role_t::guest ) || !m_mode_listener )
			return false;

		run_mode_t mode{ };
		if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::run ) ) == 0 )
			mode = run_mode_t::run;
		else if( std::strcmp( arguments[ 0 ], run_mode_name( run_mode_t::practice ) ) == 0 )
			mode = run_mode_t::practice;
		else
			return false;

		// applied on the next frame: the line runs as a command the server
		// sent, and the engine refuses commands the switch runs from inside
		// it (a guest's noclip 0 when it leaves practice).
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
		teleport_follow_role( );
		count_teleports( event.m_frame_time );

		if( !m_sources.m_mode ) {
			host_poll_restart( );
			return;
		}

		mode_follow_role( );
		if( m_mode_role == coop_role_t::host )
			host_send_mode( );

		host_poll_restart( );

		if( m_mode_pending && host_leads_mode( ) && m_mode_listener ) {
			m_mode_pending = false;
			m_mode_listener( m_mode_context, m_pending_mode );
		}
	}

	// the guest's requests in the second that runs.
	void Link::count_teleports( float frame_time ) {
		m_teleport_window += frame_time;
		if( m_teleport_window < 1.0f )
			return;

		m_teleport_window       = 0.0f;
		m_teleport_window_count = 0;
	}

	// ---- the guest's restart request ----------------------------------------------

	bool Link::request_restart( ) {
		if( !m_sources.m_events || !connected( coop_role_t::guest ) )
			return false;

		char id[ sizeof( m_restart_pending ) ];
		std::snprintf( id, sizeof( id ), "%u.%u", static_cast< unsigned >( m_sources.m_session ),
		               static_cast< unsigned >( m_restart_request + 1 ) );
		if( !m_sources.m_set_setting( m_sources.m_context, restart_setting, id ) )
			return false;

		++m_restart_request;
		++m_restarts;
		copy_text( m_restart_pending, id );
		return true;
	}

	void Link::host_poll_restart( ) {
		// a guest that left is set up again when one comes back.
		if( !connected( coop_role_t::host ) ) {
			m_restart_ready = false;
			return;
		}
		if( m_restart_wait > 0 ) {
			--m_restart_wait;
			return;
		}
		m_restart_wait = restart_poll_frames;

		// the host sets the same setting first: the engine only reads a
		// guest's setting of a name the host has itself, once its queued
		// setinfo ran. what the guest has at the next read is an older
		// connection's request, never acted on.
		if( !m_restart_ready ) {
			m_restart_ready = m_sources.m_set_setting( m_sources.m_context, restart_setting, "0" );
			m_restart_known = false;
			return;
		}

		const char* value = m_sources.m_partner_setting( m_sources.m_context, restart_setting );
		if( !m_restart_known ) {
			m_restart_known = true;
			copy_text( m_restart_seen, value ? value : "" );
			return;
		}
		if( !value || !value[ 0 ] || std::strcmp( value, m_restart_seen ) == 0 )
			return;

		// each request is acted on once, whatever the answer.
		copy_text( m_restart_seen, value );
		if( request_id( value ) )
			answer_restart( value );
	}

	void Link::answer_restart( const char* id ) {
		const restart_answer_t answer = m_restart_listener ? m_restart_listener( m_restart_context )
		                                                   : restart_answer_t::refused;
		if( answer == restart_answer_t::done )
			++m_restarts;

		send_answer( restart_line_kind, id, restart_answer_name( answer ) );
	}

	bool Link::guest_take_restart( std::int32_t count, const char* const* arguments ) {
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

	// ---- the guest's bookmark ------------------------------------------------------

	std::int32_t Link::partner_protocol( ) const {
		return m_sources.m_protocol ? m_sources.m_protocol( m_sources.m_context ) : 0;
	}

	void Link::teleport_follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_teleport_role )
			return;

		// a new connection has no answer to wait for.
		m_teleport_role         = role;
		m_teleports             = 0;
		m_teleport_window_count = 0;
		m_teleport_pending[ 0 ] = '\0';
	}

	const char* Link::teleport_problem( ) const {
		if( !m_sources.m_events || !m_sources.m_ask || !connected( coop_role_t::guest ) )
			return "your host doesn't run P2SR, and only the host's game can move a player";
		if( partner_protocol( ) < coop_teleport_protocol )
			return "your host's P2SR is older; both players need this version";
		if( m_teleport_window_count >= max_teleports_per_second )
			return "more than 10 loads in one second; wait a moment";
		return nullptr;
	}

	bool Link::request_teleport( const teleport_request_t& request ) {
		if( !m_sources.m_events )
			return false;

		teleport_follow_role( );
		if( teleport_problem( ) )
			return false;

		char id[ sizeof( m_teleport_pending ) ];
		char line[ max_coop_line + 1 ];
		std::snprintf( id, sizeof( id ), "%u.%u", static_cast< unsigned >( m_sources.m_session ),
		               static_cast< unsigned >( m_teleport_request + 1 ) );
		if( !format_teleport_request( id, request, line, sizeof( line ) ) ||
		    !m_sources.m_ask( m_sources.m_context, line ) )
			return false;

		++m_teleport_request;
		++m_teleports;
		++m_teleport_window_count;
		copy_text( m_teleport_pending, id );
		return true;
	}

	bool Link::receive_ask( std::int32_t count, const char* const* arguments ) {
		// only a guest of the teleport protocol asks; anything else is dropped.
		if( !m_sources.m_events || !connected( coop_role_t::host ) || partner_protocol( ) < coop_teleport_protocol )
			return false;
		if( count < 1 || !arguments || !arguments[ 0 ] )
			return false;
		if( std::strcmp( arguments[ 0 ], teleport_line_kind ) != 0 )
			return false;

		teleport_follow_role( );
		char               id[ sizeof( m_teleport_pending ) ];
		teleport_request_t request{ };
		if( !parse_teleport_request( count - 1, arguments + 1, id, sizeof( id ), request ) )
			return false;

		const coop_teleport_answer_t answer = m_teleport_listener ? m_teleport_listener( m_teleport_context, request )
		                                                          : coop_teleport_answer_t::off;
		if( answer == coop_teleport_answer_t::done )
			++m_teleports;

		send_answer( teleport_line_kind, id, teleport_answer_name( answer ) );
		return true;
	}

	bool Link::guest_take_teleport( std::int32_t count, const char* const* arguments ) {
		coop_teleport_answer_t answer{ };
		if( count != 2 || !arguments[ 0 ] )
			return false;
		if( !connected( coop_role_t::guest ) || !parse_teleport_answer( arguments[ 1 ], answer ) )
			return false;
		// only the latest request's answer counts, and only once.
		teleport_follow_role( );
		if( !m_teleport_pending[ 0 ] || std::strcmp( arguments[ 0 ], m_teleport_pending ) != 0 )
			return false;

		m_teleport_pending[ 0 ] = '\0';
		if( m_teleport_answer_listener )
			m_teleport_answer_listener( m_teleport_answer_context, answer );
		return true;
	}

	// ---- the coop spawn fix --------------------------------------------------------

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

		return m_sources.m_set_setting( m_sources.m_context, spawn_setting, value );
	}

	const char* Link::partner_spawn( ) const {
		if( !connected( coop_role_t::host ) )
			return "";

		const char* value = m_sources.m_partner_setting( m_sources.m_context, spawn_setting );
		return value ? value : "";
	}
}
