#include "workshop_run.h"

#include "callback.h"
#include "clock.h"
#include "console.h"
#include "text.h"
#include "vector_maths.h"
#include "workshop_map.h"

#include <algorithm>
#include <cstring>
#include <string>

// timing a workshop map: which level starts go on with the attempt, and what its ends do.
namespace p2sr::workshop {
	bool workshop_category( const char* name ) noexcept {
		return std::strcmp( name, category ) == 0 || std::strcmp( name, coop_category ) == 0;
	}

	bool read_stats( const Store& store, const char* map, chamber_stats_t& stats ) {
		const std::string stored = lowercase( std::string{ map } );

		return store.chamber( stored.c_str( ), category, stats ) || store.chamber( stored.c_str( ), coop_category, stats );
	}

	WorkshopRun::~WorkshopRun( ) {
		remove( );
	}

	bool WorkshopRun::install( const sources_t& sources ) {
		const bool reads = sources.m_events && sources.m_store && sources.m_state;
		const bool asks  = sources.m_from_save && sources.m_has_entity && sources.m_not_legal;
		if( !reads || !asks || !sources.m_show )
			return false;

		remove( );
		m_sources = sources;

		// all of the listeners, or none.
		Events&    events = *sources.m_events;
		const bool added =
		    events.add_listener< level_start_event_t >( member_callback< &WorkshopRun::on_level_start >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &WorkshopRun::on_level_end >, this ) &&
		    events.add_listener< coop_level_resume_event_t >( member_callback< &WorkshopRun::on_coop_resume >, this );

		if( !added )
			remove( );

		return added;
	}

	void WorkshopRun::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_state   = state_t::idle;
		m_sources = { };
	}

	// -- levels --

	void WorkshopRun::on_level_start( const level_start_event_t& event ) {
		if( !timed( event.m_map ) ) {
			m_state = state_t::idle;
			return;
		}

		// a save goes on with the attempt, also the one that a death loads. any other start begins one.
		const bool from_save   = m_sources.m_from_save( m_sources.m_context );
		const bool interrupted = m_state == state_t::interrupted && equal_without_case( event.m_map, m_result.m_map );

		// a save from an older attempt can be further on: the level's own clock is the least that it took.
		if( from_save && interrupted ) {
			m_before             = std::max( m_before, event.m_tick - m_first_tick );
			m_result.m_last_part = true;
		}
		else
			begin( event, from_save );

		m_state       = state_t::running;
		m_level_tick  = event.m_tick;
		m_fade_tick   = -fade_ticks;
		m_change_tick = no_time;

		// without them no end is seen.
		if( !listen_to_level( ) ) {
			m_state = state_t::idle;
			console_print( "[p2sr] this workshop map isn't timed: no room for its event listeners\n" );
		}
	}

	void WorkshopRun::on_level_end( const level_end_event_t& event ) {
		stop_listening( );

		if( m_state == state_t::running ) {
			m_state = state_t::interrupted;
			m_before += std::max( event.m_tick - m_level_tick, 0 );
		}
		else if( m_state == state_t::finished )
			m_state = state_t::idle;
	}

	bool WorkshopRun::timed( const char* map ) const {
		if( !workshop_map( map ) )
			return false;

		// challenge mode has a timer of its own, and a demo is no attempt.
		const game_state_t& state = *m_sources.m_state;
		if( state.m_challenge_mode || state.m_demo_playback )
			return false;

		// a guest has no server to look into, but no map for one player lets it in either.
		if( state.m_coop_role == coop_role_t::guest )
			return true;

		// a map for two that somebody starts alone isn't timed.
		const bool coop = state.m_coop_role != coop_role_t::none;
		return m_sources.m_has_entity( m_sources.m_context, "info_coop_spawn" ) == coop;
	}

	// nobody can move before both players are there.
	void WorkshopRun::on_coop_resume( const coop_level_resume_event_t& event ) {
		if( m_state != state_t::running || !m_result.m_coop )
			return;

		m_first_tick = event.m_tick;
		m_level_tick = event.m_tick;
		m_started_at = unix_time( );
	}

	void WorkshopRun::begin( const level_start_event_t& event, bool from_save ) {
		m_first_tick = event.m_tick;
		m_before     = 0;
		m_started_at = unix_time( );

		m_result             = { };
		m_result.m_from_save = from_save;
		m_result.m_last_part = from_save;
		m_result.m_coop      = m_sources.m_state->m_coop_role != coop_role_t::none;
		copy_text( m_result.m_map, event.m_map );

		// a save doesn't say where its level began, so there every end counts.
		m_start_known = false;
		m_away        = from_save;
	}

	// every entity input and every frame comes through these, so they are only there while a map is timed. both, or none.
	bool WorkshopRun::listen_to_level( ) {
		Events&    events = *m_sources.m_events;
		const bool added =
		    events.add_listener< entity_input_event_t >( member_callback< &WorkshopRun::on_input >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &WorkshopRun::on_frame >, this );

		if( !added )
			stop_listening( );

		return added;
	}

	void WorkshopRun::stop_listening( ) {
		Events& events = *m_sources.m_events;
		events.remove_listener< entity_input_event_t >( member_callback< &WorkshopRun::on_input >, this );
		events.remove_listener< frame_event_t >( member_callback< &WorkshopRun::on_frame >, this );
	}

	// -- while the map is played --

	void WorkshopRun::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		if( state.m_loading )
			return;

		// a savestate from before the end goes back into the attempt.
		if( m_state == state_t::finished && state.m_tick < m_end_tick ) {
			m_state       = state_t::running;
			m_change_tick = no_time;
		}

		// the level it changes to isn't there, so this one runs on, often over a black picture.
		if( m_change_tick != no_time && state.m_tick >= m_change_tick + change_ticks ) {
			m_change_tick = no_time;
			show_again( );
		}

		if( m_state != state_t::running )
			return;

		check_legal( );
		follow_player( state.m_player );
	}

	// a setting that was changed for a moment still marks the attempt.
	void WorkshopRun::check_legal( ) {
		m_result.m_not_legal |= m_sources.m_not_legal( m_sources.m_context );
	}

	void WorkshopRun::follow_player( const player_state_t& player ) noexcept {
		if( m_away || !player.m_known )
			return;

		// the attempt began where the player is seen first.
		if( !m_start_known ) {
			m_start       = player.m_position;
			m_start_known = true;
		}

		m_away = apart( player.m_position, m_start ) > start_reach;
	}

	void WorkshopRun::on_input( const entity_input_event_t& event ) {
		// beside the start nothing counts: neither a button for the rating nor the level's own fade-in.
		if( !m_away )
			return;

		const sign_t sign = read_sign( event );
		if( sign == sign_t::fade )
			m_fade_tick = event.m_tick;
		else if( sign == sign_t::change )
			m_change_tick = event.m_tick;

		const bool ends  = sign == sign_t::vote || sign == sign_t::text || sign == sign_t::change;
		const bool black = sign == sign_t::text || sign == sign_t::way_out;

		// the first end is the time. after it, only a black picture brings the result back.
		if( m_state == state_t::running && ends )
			finish( sign, event.m_tick );
		else if( m_state == state_t::finished && black )
			show_again( );
	}

	// -- its end --

	void WorkshopRun::finish( sign_t sign, std::int32_t tick ) {
		m_end_tick = tick;

		// a text says that nothing comes any more, and after a fade the picture may be black.
		const bool faded     = m_fade_tick <= tick && tick < m_fade_tick + fade_ticks;
		m_result.m_can_go_on = sign == sign_t::vote && !faded;

		// another level loads at once, so nobody could read it.
		m_result.m_shown = sign != sign_t::change;
		complete( m_before + std::max( tick - m_level_tick, 0 ) );
	}

	bool WorkshopRun::host_finished( const coop::workshop_end_t& end ) {
		const bool guest = m_sources.m_state && m_sources.m_state->m_coop_role == coop_role_t::guest;
		if( !guest || m_state != state_t::running )
			return false;

		// what a setting did here counts too.
		m_result.m_not_legal |= end.m_not_legal;
		m_result.m_shown     = end.m_shown;
		m_result.m_can_go_on = end.m_can_go_on;
		complete( end.m_ticks );

		return true;
	}

	// the time of every try, and the PB from before it.
	void WorkshopRun::complete( std::int32_t ticks ) {
		check_legal( );
		m_state = state_t::finished;

		chamber_stats_t stats{ };
		const bool      played = read_stats( *m_sources.m_store, m_result.m_map, stats );
		m_result.m_ticks       = ticks;
		m_result.m_previous_pb = played ? stats.m_pb_ticks : no_time;
		m_result.m_saved       = store_result( lowercase( std::string{ m_result.m_map } ).c_str( ) );

		console_detail( "[p2sr] workshop map finished: %s in %d ticks, %s\n", m_result.m_map, m_result.m_ticks,
		                m_result.m_saved ? "saved" : "not saved" );

		if( m_sources.m_finished )
			m_sources.m_finished( m_sources.m_context, m_result );

		if( m_result.m_shown )
			m_sources.m_show( m_sources.m_context, m_result );
	}

	// the same result, with nothing left to go on with.
	void WorkshopRun::show_again( ) {
		m_result.m_can_go_on = false;
		m_sources.m_show( m_sources.m_context, m_result );
	}

	// as with chambers, an attempt that doesn't count is never kept.
	bool WorkshopRun::store_result( const char* map ) const {
		if( m_result.m_not_legal || m_result.m_from_save )
			return false;

		attempt_t attempt{ };
		copy_text( attempt.m_map, map );
		copy_text( attempt.m_category, m_result.m_coop ? coop_category : category );
		attempt.m_result     = attempt_result_t::finished;
		attempt.m_ticks      = m_result.m_ticks;
		attempt.m_started_at = m_started_at;
		m_sources.m_store->record_attempt( attempt, nullptr, 0 );

		// a store that couldn't open drops it.
		return m_sources.m_store->opened( );
	}
}
