#include "coop_link.h"

#include "callback.h"
#include "clock.h"
#include "host_swap.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

// the coop link itself: the host's challenge mode timer sent to the guest, and the guest's timer following it.
namespace p2sr::coop {

	Link::Link( ) : Feature{ "coop_link", "share the timer and splits with a coop partner who also uses the client" } {
		row( "Challenge mode", "Share timer and splits", "With a partner who also uses the client." );
		needs< timer::Timer >( );
	}

	Link::~Link( ) {
		remove( );
	}

	// no half-filled sources: the link needs the game, the partner and a way to talk.
	bool Link::install( const link_sources_t& sources ) {
		remove( );

		const bool game    = sources.m_events && sources.m_timer;
		const bool partner = sources.m_role && sources.m_partner && sources.m_partner_setting;
		const bool channel = sources.m_send && sources.m_set_setting;

		if( !game || !partner || !channel )
			return false;

		// the session's number: a new one each time the host's client starts, never 0.
		m_sources = sources;
		if( !m_sources.m_session ) {
			const auto now      = static_cast< std::uint32_t >( unix_time( ) );
			m_sources.m_session = now ? now : 1;
		}

		// hear about the level and the timers, or stay off.
		const bool added = listen( *m_sources.m_events );
		if( !added )
			remove( );

		return added;
	}

	bool Link::listen( Events& events ) {
		return events.add_listener< map_loaded_event_t >( member_callback< &Link::on_map_loaded >, this ) &&
		       events.add_listener< level_start_event_t >( member_callback< &Link::on_level_start >, this ) &&
		       events.add_listener< level_end_event_t >( member_callback< &Link::on_level_end >, this ) &&
		       events.add_listener< coop_level_resume_event_t >( member_callback< &Link::on_coop_resume >, this ) &&
		       events.add_listener< cm_timer_start_event_t >( member_callback< &Link::on_cm_timer_start >, this ) &&
		       events.add_listener< timer_start_event_t >( member_callback< &Link::on_timer_start >, this ) &&
		       events.add_listener< timer_split_event_t >( member_callback< &Link::on_timer_split >, this ) &&
		       events.add_listener< timer_finish_event_t >( member_callback< &Link::on_timer_finish >, this ) &&
		       events.add_listener< timer_reset_event_t >( member_callback< &Link::on_timer_reset >, this ) &&
		       events.add_listener< frame_event_t >( member_callback< &Link::on_frame >, this );
	}

	void Link::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		// forget both players' attempts and runs.
		m_sources        = { };
		m_role           = coop_role_t::none;
		m_host           = { };
		m_guest          = { };
		m_host_fullgame  = { };
		m_guest_fullgame = { };

		m_in_level       = false;
		m_lines          = 0;
		m_dropped        = 0;
		m_published[ 0 ] = '\0';

		// the host's mode.
		m_mode_role    = coop_role_t::none;
		m_mode_sent    = false;
		m_mode_wait    = 0;
		m_host_mode    = false;
		m_mode_pending = false;

		m_late_settings.clear( );

		// the host's reset line, and the guest.
		m_reset_answer[ 0 ] = '\0';
		m_guest_known       = false;
		m_between_levels    = false;
		m_guest_id          = 0;

		// the restart request.
		m_restart_ready        = false;
		m_restart_known        = false;
		m_restart_wait         = 0;
		m_restarts             = 0;
		m_restart_seen[ 0 ]    = '\0';
		m_restart_pending[ 0 ] = '\0';

		// the guest's bookmark and savestate.
		m_ask_window             = 0.0f;
		m_ask_window_count       = 0;
		m_ask_role               = coop_role_t::none;
		m_teleports              = 0;
		m_teleport_pending[ 0 ]  = '\0';
		m_savestate_pending[ 0 ] = '\0';
		m_kept_attempts          = { };

		clear_partner_pb( );
	}

	std::int32_t Link::partner_delta( std::size_t index ) const noexcept {
		// is that split run yet?
		const timer::Timer* timer = m_sources.m_timer;
		if( !timer || index >= timer->split_count( ) )
			return no_time;

		return timer::delta( timer->splits( )[ index ].m_split.m_ticks, partner_pb_split( index ) );
	}

	// the partner runs P2SR and the link's own row is on.
	bool Link::linked( coop_role_t role ) const {
		return on( ) && connected( role );
	}

	bool Link::connected( coop_role_t role ) const {
		if( !m_sources.m_events || m_sources.m_role( m_sources.m_context ) != role )
			return false;

		return m_sources.m_partner( m_sources.m_context ) == coop_partner_t::p2sr;
	}

	void Link::follow_role( ) {
		const coop_role_t role = m_sources.m_role( m_sources.m_context );
		if( role == m_role )
			return;

		// a new connection: nothing of the last one's attempts carries over, but the host's attempt numbers
		// keep counting.
		m_role                      = role;
		const std::uint32_t attempt = m_host.m_attempt;
		m_host                      = { };
		m_host.m_attempt            = attempt;

		// the guest starts with nothing, and no savestate of the last connection fits this one.
		m_guest         = { };
		m_kept_attempts = { };
		clear_partner_pb( );
		fullgame_role_changed( );
	}

	void Link::clear_partner_pb( ) {
		m_partner_pb          = no_time;
		m_partner_split_count = 0;
	}

	// -- the host --

	bool Link::host_send( const sync_line_t& line ) {
		sync_line_t readable = line;

		// an older guest follows a longer run without the splits it can't read.
		if( partner_protocol( ) < coop_splits_protocol ) {
			if( line.m_index >= coop_older_splits )
				return true;

			readable.m_splits = std::min( line.m_splits, coop_older_splits );
		}

		char text[ max_coop_line + 1 ];
		if( !format_sync_line( readable, text, sizeof( text ) ) || !m_sources.m_send( m_sources.m_context, text ) )
			return false;

		++m_lines;
		return true;
	}

	// a guest known only mid-attempt gets the start with the next line, while the attempt still runs.
	void Link::host_flush( ) {
		// is there a guest to tell, and an attempt to tell about?
		if( !linked( coop_role_t::host ) || !m_host.m_attempt )
			return;

		// the start goes first.
		if( !m_host.m_start_sent && !host_send_start( ) )
			return;

		// then every split it hasn't had.
		const timer::Timer& timer = *m_sources.m_timer;

		for( ; m_host.m_splits_sent < timer.split_count( ); ++m_host.m_splits_sent ) {
			if( !host_send_split( timer.splits( )[ m_host.m_splits_sent ] ) )
				return;
		}
	}

	// a line of the attempt the host is in.
	sync_line_t Link::host_line( sync_kind_t kind ) const {
		sync_line_t line{ };
		line.m_kind    = kind;
		line.m_session = m_sources.m_session;
		line.m_attempt = m_host.m_attempt;

		return line;
	}

	bool Link::host_send_start( ) {
		if( !m_host.m_running )
			return false;

		sync_line_t line = host_line( sync_kind_t::start );
		line.m_tick      = m_host.m_start_tick;
		line.m_pb_ticks  = m_host.m_pb_ticks;

		m_host.m_start_sent = host_send( line );
		return m_host.m_start_sent;
	}

	bool Link::host_send_split( const timer::live_split_t& split ) {
		// the host's own PB at this split.
		const bool has_pb = split.m_pb_delta != no_time;

		sync_line_t line = host_line( sync_kind_t::split );
		line.m_index     = static_cast< std::int32_t >( m_host.m_splits_sent );
		line.m_ticks     = split.m_split.m_ticks;
		line.m_pb_ticks  = has_pb ? split.m_split.m_ticks - split.m_pb_delta : no_time;
		copy_text( line.m_name, split.m_split.m_name );

		return host_send( line );
	}

	void Link::host_stop( std::int32_t ticks, bool finished ) {
		// is there an attempt to stop?
		if( !m_host.m_running )
			return;

		m_host.m_running = false;

		// the guest never got its start: it keeps its own, a stop now would come after the guest recorded
		// it.
		if( !m_host.m_start_sent || m_host.m_stop_sent )
			return;

		// the splits go before the stop.
		host_flush( );
		if( !linked( coop_role_t::host ) )
			return;

		sync_line_t line   = host_line( sync_kind_t::stop );
		line.m_ticks       = ticks;
		line.m_finished    = finished;
		line.m_splits      = static_cast< std::int32_t >( m_host.m_splits_sent );
		m_host.m_stop_sent = host_send( line );
	}

	// -- the guest --

	bool Link::receive( std::int32_t count, const char* const* arguments ) {
		if( !m_sources.m_events )
			return false;

		m_in_line        = true;
		const bool taken = receive_line( count, arguments );
		m_in_line        = false;

		return taken;
	}

	// a setting of this player's, for the partner to read. a host's line runs as a command the server sent, and
	// the engine drops a setting made in there without a word: that one waits for the next frame.
	bool Link::set_setting( const char* name, const char* value ) {
		if( !m_in_line )
			return m_sources.m_set_setting( m_sources.m_context, name, value );

		m_late_settings.emplace_back( name, value );
		return true;
	}

	void Link::set_late_settings( ) {
		for( const auto& [ name, value ] : m_late_settings )
			m_sources.m_set_setting( m_sources.m_context, name, value.c_str( ) );

		m_late_settings.clear( );
	}

	bool Link::receive_line( std::int32_t count, const char* const* arguments ) {
		follow_role( );

		// is it one of the other lines on this channel?
		if( bool taken{ }; receive_other( count, arguments, taken ) )
			return taken;

		if( !connected( coop_role_t::guest ) )
			return false;

		// an attempt's line, or a progress reset.
		sync_line_t line{ };
		if( !parse_sync_line( count, arguments, line ) )
			return false;

		// a reset belongs to no attempt: it is answered whenever it comes, with the link on or off.
		if( line.m_kind == sync_kind_t::reset_progress ) {
			take_reset( line );
			return true;
		}

		if( !on( ) )
			return false;

		// a fullgame run's line or a CM attempt's?
		if( line.m_kind >= sync_kind_t::fullgame_start )
			return guest_fullgame_receive( line );

		return guest_attempt_receive( line );
	}

	// a line that isn't an attempt's goes to its own taker as it is. true when it is one of them;
	// taken: it was taken.
	bool Link::receive_other( std::int32_t count, const char* const* arguments, bool& taken ) {
		if( count < 1 || !arguments || !arguments[ 0 ] )
			return false;

		const auto is = [ & ]( const char* kind ) { return std::strcmp( arguments[ 0 ], kind ) == 0; };

		// these work with the link on or off.
		if( is( mode_line_kind ) )
			taken = guest_take_mode( count - 1, arguments + 1 );
		else if( is( restart_line_kind ) )
			taken = guest_take_restart( count - 1, arguments + 1 );
		else if( is( teleport_line_kind ) )
			taken = guest_take_teleport( count - 1, arguments + 1 );
		else if( is( savestate_line_kind ) )
			taken = guest_take_savestate( count - 1, arguments + 1 );
		else if( is( savestate_answer_kind ) )
			taken = guest_take_savestate_answer( count - 1, arguments + 1 );
		else if( is( spawn_line_kind ) )
			taken = guest_take_spawn( count - 1, arguments + 1 );
		else if( is( workshop_line_kind ) )
			taken = guest_take_workshop( count - 1, arguments + 1 );

		// a host swap line only with the link on.
		else if( is( swap_line_kind ) )
			taken = guest_take_swap( count - 1, arguments + 1 );
		else
			return false;

		if( taken )
			++m_lines;

		return true;
	}

	bool Link::guest_take_spawn( std::int32_t count, const char* const* arguments ) {
		if( !connected( coop_role_t::guest ) || !m_spawn_listener )
			return false;

		return m_spawn_listener( m_spawn_context, count, arguments );
	}

	bool Link::guest_take_workshop( std::int32_t count, const char* const* arguments ) {
		return connected( coop_role_t::guest ) && m_workshop && m_workshop->take_from_host( count, arguments );
	}

	bool Link::guest_take_swap( std::int32_t count, const char* const* arguments ) {
		if( !linked( coop_role_t::guest ) || !m_swap_listener )
			return false;

		return m_swap_listener( m_swap_context, count, arguments );
	}

	// this player's game may still be taking the new values: the next frames look.
	void Link::take_reset( const sync_line_t& line ) {
		++m_lines;

		format_id( line.m_session, line.m_attempt, m_reset_answer, sizeof( m_reset_answer ) );
		m_reset_looked = 0.0f;
	}

	void Link::look_for_reset( float frame_time ) {
		// without the host nobody waits for the answer.
		if( !connected( coop_role_t::guest ) ) {
			m_reset_answer[ 0 ] = '\0';
			return;
		}

		m_reset_looked += frame_time;

		// the lobby shows it, and knows whether this player's progress really is cleared.
		const bool last    = m_reset_looked >= reset_look_seconds;
		const bool cleared = m_reset_listener && m_reset_listener( m_reset_context, last );
		if( !cleared && !last )
			return;

		// only then is the host told.
		if( cleared )
			set_setting( reset_setting, m_reset_answer );

		m_reset_answer[ 0 ] = '\0';
	}

	bool Link::guest_attempt_receive( const sync_line_t& line ) {
		// a new host session or attempt starts over; a line of an older attempt, or of a level that ended,
		// is stale.
		guest_attempt_t& attempt = m_guest;
		const bool       known   = attempt.m_known && line.m_session == attempt.m_session;
		if( !known || line.m_attempt > attempt.m_attempt ) {
			attempt           = { };
			attempt.m_known   = true;
			attempt.m_session = line.m_session;
			attempt.m_attempt = line.m_attempt;
			clear_partner_pb( );
		}
		else if( line.m_attempt < attempt.m_attempt || attempt.m_closed ) {
			++m_dropped;
			return false;
		}

		// note what the line says.
		switch( line.m_kind ) {
		case sync_kind_t::start:
			guest_take_start( line );
			break;

		case sync_kind_t::split:
			guest_take_split( line );
			break;

		case sync_kind_t::stop:
			attempt.m_stop          = true;
			attempt.m_stop_ticks    = line.m_ticks;
			attempt.m_stop_finished = line.m_finished;
			attempt.m_stop_splits   = line.m_splits;
			break;

		default:
			return false;
		}

		// the timer takes what it can now.
		++m_lines;
		guest_advance( );

		return true;
	}

	// the host's start of the attempt, with the host's PB; a later one moves it.
	void Link::guest_take_start( const sync_line_t& line ) {
		// the host's game counts an attempt again from zero only later in it: an earlier start came late.
		guest_attempt_t& attempt = m_guest;
		if( attempt.m_start && line.m_tick < attempt.m_start_tick )
			return;

		attempt.m_start      = true;
		attempt.m_start_tick = line.m_tick;
		m_partner_pb         = line.m_pb_ticks;

		// the attempt runs already: its time goes on from there.
		if( attempt.m_start_applied )
			m_sources.m_timer->follow_new_start( line.m_tick );
	}

	// one split of the host's, with the host's PB there.
	void Link::guest_take_split( const sync_line_t& line ) {
		const auto     index = static_cast< std::size_t >( line.m_index );
		guest_split_t& split = m_guest.m_splits[ index ];
		split.m_received     = true;
		split.m_ticks        = line.m_ticks;
		copy_text( split.m_name, line.m_name );

		// splits that didn't come have no PB.
		for( ; m_partner_split_count < index; ++m_partner_split_count )
			m_partner_splits[ m_partner_split_count ] = no_time;

		m_partner_splits[ index ] = line.m_pb_ticks;
		if( m_partner_split_count < index + 1 )
			m_partner_split_count = index + 1;
	}

	// gives the timer what came, in order.
	void Link::guest_advance( ) {
		guest_attempt_t& attempt = m_guest;
		timer::Timer&    timer   = *m_sources.m_timer;
		if( !attempt.m_known || attempt.m_closed )
			return;

		// a start that came while the guest was still loading waits for its level.
		if( attempt.m_start && !attempt.m_start_applied ) {
			if( !m_in_level )
				return;

			attempt.m_start_applied = true;
			timer.follow_start( attempt.m_start_tick );
		}

		if( !attempt.m_start_applied )
			return;

		// every split up to the first one missing.
		for( ; attempt.m_applied < attempt.m_splits.size( ); ++attempt.m_applied ) {
			const guest_split_t& split = attempt.m_splits[ attempt.m_applied ];
			if( !split.m_received )
				break;

			timer.follow_split( split.m_name, split.m_ticks );
		}

		// the stop, once all its splits are in.
		const bool splits_done = attempt.m_applied >= static_cast< std::size_t >( attempt.m_stop_splits );
		if( attempt.m_stop && !attempt.m_stop_applied && splits_done ) {
			attempt.m_stop_applied = true;
			timer.follow_stop( attempt.m_stop_ticks, attempt.m_stop_finished );
		}
	}

	// -- the PB --

	void Link::publish_pb( ) {
		// is there a chamber and a partner to share it with?
		const timer::Timer& timer = *m_sources.m_timer;
		const coop_role_t   role  = m_sources.m_role( m_sources.m_context );
		if( !timer.map( )[ 0 ] || !linked( role ) )
			return;

		// the PB as text.
		char value[ max_pb_setting + 1 ];
		if( !format_pb_setting( timer.map( ), timer.pb_ticks( ), timer.pb_splits( ), timer.pb_split_count( ), value,
		                        sizeof( value ) ) )
			return;

		// the partner has this one already.
		if( std::strcmp( value, m_published ) == 0 )
			return;

		if( set_setting( pb_setting, value ) )
			copy_text( m_published, value );
	}

	void Link::read_partner_pb( ) {
		const timer::Timer& timer = *m_sources.m_timer;
		if( !linked( coop_role_t::host ) || !timer.map( )[ 0 ] )
			return;

		// the guest's setting, when it is for this chamber.
		std::int32_t pb{ };
		std::size_t  count{ };
		const char*  value = m_sources.m_partner_setting( m_sources.m_context, pb_setting );

		if( parse_pb_setting( value, timer.map( ), pb, m_partner_splits.data( ), m_partner_splits.size( ), count ) ) {
			m_partner_pb          = pb;
			m_partner_split_count = count;
		}
		else
			clear_partner_pb( );
	}

	// -- events --

	void Link::on_map_loaded( const map_loaded_event_t& ) {
		follow_role( );
		m_in_level = true;
		guest_advance( );
	}

	void Link::on_level_start( const level_start_event_t& event ) {
		follow_role( );

		// the host's fullgame run goes on here: the guest counts from the host's time.
		host_fullgame_level( event.m_tick, event.m_map, m_host_fullgame.m_level );
	}

	void Link::on_coop_resume( const coop_level_resume_event_t& event ) {
		follow_role( );

		// by the rules a level counts from its resume, so the guest's does too.
		const fullgame::Timer* timer = m_sources.m_fullgame;
		if( timer && timer->coop_rules( ) )
			host_fullgame_level( event.m_tick, event.m_map, m_host_fullgame.m_resume );
	}

	void Link::on_level_end( const level_end_event_t& ) {
		follow_role( );
		m_in_level       = false;
		m_between_levels = true;

		// the timer ended the attempt with the level, so the rest of it is stale. a start waiting for its
		// level stays.
		if( m_guest.m_start_applied )
			m_guest.m_closed = true;

		withdraw_restart( );
	}

	void Link::on_cm_timer_start( const cm_timer_start_event_t& event ) {
		// a new attempt comes with the timer's own start (on_timer_start); only a running one can move.
		host_attempt_t& host = m_host;
		if( m_role != coop_role_t::host || !host.m_running || event.m_tick == host.m_start_tick )
			return;

		// a coop start clears the game's count about a second after it began: the same attempt, from zero.
		host.m_start_tick = event.m_tick;
		host.m_start_sent = false;
		host_flush( );
	}

	void Link::on_timer_start( const timer_start_event_t& event ) {
		if( event.m_timer == timer_kind_t::fullgame )
			fullgame_started( event.m_tick );
		else if( event.m_timer == timer_kind_t::challenge_mode )
			attempt_started( event.m_tick );
	}

	void Link::fullgame_started( std::int32_t tick ) {
		follow_role( );
		if( m_role != coop_role_t::host || !m_sources.m_fullgame )
			return;

		// numbered apart from CM attempts; the guest drops an older run's lines.
		host_fullgame_t&    host    = m_host_fullgame;
		const std::uint32_t attempt = host.m_attempt + 1;
		host                        = { };
		host.m_attempt              = attempt;
		host.m_running              = true;
		host.m_start_tick           = tick;
		host.m_id                   = m_sources.m_fullgame->run_id( );
		host_fullgame_flush( );
	}

	void Link::attempt_started( std::int32_t tick ) {
		follow_role( );
		publish_pb( );

		// only the host sends its attempts.
		if( m_role != coop_role_t::host )
			return;

		// every attempt gets the next number, linked or not, so the guest never takes an older one's line.
		host_attempt_t& host = m_host;
		++host.m_attempt;
		host.m_running     = true;
		host.m_start_tick  = tick;
		host.m_pb_ticks    = m_sources.m_timer->pb_ticks( );
		host.m_start_sent  = false;
		host.m_splits_sent = 0;
		host.m_stop_sent   = false;

		read_partner_pb( );
		host_flush( );
	}

	void Link::on_timer_split( const timer_split_event_t& event ) {
		// a split of the fullgame run.
		if( event.m_timer == timer_kind_t::fullgame && m_role == coop_role_t::host )
			host_fullgame_flush( );

		// or one of a CM attempt.
		if( event.m_timer != timer_kind_t::challenge_mode || m_role != coop_role_t::host )
			return;

		publish_pb( );
		read_partner_pb( );
		host_flush( );
	}

	void Link::on_timer_finish( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode && m_role == coop_role_t::host )
			host_stop( event.m_ticks, true );
		else if( event.m_timer == timer_kind_t::fullgame )
			host_fullgame_stop( event.m_ticks, true );
	}

	void Link::on_timer_reset( const timer_reset_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode && m_role == coop_role_t::host )
			host_stop( event.m_ticks, false );
		else if( event.m_timer == timer_kind_t::fullgame )
			host_fullgame_stop( event.m_ticks, false );
	}

	std::string Link::status( ) const {
		if( !installed( ) )
			return { };

		// who are we, and who is the partner?
		const coop_role_t    role     = m_sources.m_role( m_sources.m_context );
		const coop_partner_t partner  = m_sources.m_partner( m_sources.m_context );
		const std::string    restarts = restart_status( role, partner );

		return "coop link: " + timer_status( role, partner ) + ( restarts.empty( ) ? "" : "\ncoop restart: " + restarts );
	}

	// the timer's half: whose time this player sees.
	std::string Link::timer_status( coop_role_t role, coop_partner_t partner ) const {
		if( role == coop_role_t::none )
			return "not in coop";

		if( partner != coop_partner_t::p2sr )
			return std::string{ "partner " } + coop_partner_name( partner ) + ", each player times alone";

		if( !on( ) )
			return "off, each player times alone";

		const char* pb = m_partner_pb == no_time ? "unknown" : "known";
		char        text[ 200 ];

		if( role == coop_role_t::host )
			std::snprintf( text, sizeof( text ), "host, attempt %u, fullgame run %u, %u lines sent, partner PB %s",
			               static_cast< unsigned >( m_host.m_attempt ),
			               static_cast< unsigned >( m_host_fullgame.m_attempt ), static_cast< unsigned >( m_lines ),
			               pb );
		else
			std::snprintf( text, sizeof( text ),
			               "guest, following the host's attempt %u and fullgame run %u, %u lines taken, %u stale, "
			               "partner PB %s",
			               static_cast< unsigned >( m_guest.m_attempt ),
			               static_cast< unsigned >( m_guest_fullgame.m_attempt ), static_cast< unsigned >( m_lines ),
			               static_cast< unsigned >( m_dropped ), pb );

		return text;
	}

	// either player restarts a chamber through the host's server; a run only through the host's client.
	std::string Link::restart_status( coop_role_t role, coop_partner_t partner ) const {
		const std::string count = std::to_string( m_restarts );
		const bool        p2sr  = partner == coop_partner_t::p2sr;

		if( role == coop_role_t::host && p2sr )
			return "the guest's Restart asks this client, " + count + " taken";

		if( role != coop_role_t::guest )
			return { };

		if( p2sr )
			return "a chamber through the host's server, a run asked of the host's client, " + count + " asked";

		return "a chamber through the host's server; only the host resets a run, their game doesn't run P2SR Client";
	}
}
