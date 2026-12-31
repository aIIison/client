#include "timer.h"

#include "boards/boards.h"
#include "callback.h"
#include "checkpoints.h"
#include "client.h"
#include "client_callbacks.h"
#include "clock.h"
#include "run_mode.h"
#include "text.h"
#include "triggers/split_triggers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

// the live timer: the game's events, the attempt from its start to its end, and its splits.
namespace p2sr::timer {
	Timer::Timer( ) : Feature{ "cm_timer", "time challenge mode runs from game ticks, with splits and comparisons" } {
		goes_in( stage_t::timer );
	}

	Timer::~Timer( ) {
		remove( );
	}

	void Timer::install( ) {
		timer_sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and where it records attempts.
		sources.m_events   = &events( );
		sources.m_store    = &store( );
		sources.m_config   = &config( );
		sources.m_triggers = &get< triggers::SplitTriggers >( ).matcher( );

		// the board run that the splits compare against. the boards install later, but nobody asks them before an
		// attempt starts.
		sources.m_board_run      = component_callback< &boards::Boards::board_run >;
		sources.m_view_board_run = component_callback< &boards::Boards::view_run >;
		sources.m_board_revision = component_callback< &boards::Boards::runs_revision >;

		// what the run badge says while the attempt goes: whether it counts, and whether it may be submitted.
		sources.m_reasons = component_callback< &run_mode::RunMode::attempt_reasons >;

		if( !install( sources ) )
			fail( "there is no room for its listeners" );
	}

	std::string Timer::status( ) const {
		const char* const states[]{ "idle", "running", "finished" };
		char              time[ 16 ];
		char              line[ 160 ];

		format_time( m_ticks, time, sizeof( time ), m_interval );

		std::snprintf( line, sizeof( line ), "timer: %s%s%s, %s, %u splits",
		               states[ static_cast< std::size_t >( m_state ) ], m_map[ 0 ] ? " on " : "", m_map, time,
		               static_cast< unsigned >( m_split_count ) );

		// and what is stored of the map.
		char history[ 512 ];
		format_history( store( ), m_map, history, sizeof( history ), m_interval );

		return std::string{ line } + "\n" + history;
	}

	bool Timer::install( const timer_sources_t& sources ) {
		if( !sources.m_events )
			return false;

		remove( );
		m_sources = sources;

		if( !m_sources.m_unix_time )
			m_sources.m_unix_time = &unix_time;

		// a compared run's path loads into this, never growing it; without
		// the memory there is just no pace.
		if( m_sources.m_board_run ) {
			try {
				m_path.resize( max_path_points );
			} catch( const std::bad_alloc& ) {
				m_path.clear( );
			}
		}

		// listen to the attempt's events, all of them or none.
		Events& events = *m_sources.m_events;

		const bool added =
		    events.add_listener< map_loaded_event_t >( member_callback< &Timer::on_map_loaded >, this ) &&
		    events.add_listener< cm_timer_start_event_t >( member_callback< &Timer::on_start >, this ) &&
		    events.add_listener< cm_timer_stop_event_t >( member_callback< &Timer::on_stop >, this ) &&
		    events.add_listener< restart_event_t >( member_callback< &Timer::on_restart >, this ) &&
		    events.add_listener< level_end_event_t >( member_callback< &Timer::on_level_end >, this ) &&
		    events.add_listener< mode_changed_event_t >( member_callback< &Timer::on_mode_changed >, this ) &&
		    events.add_listener< frame_event_t >( member_callback< &Timer::on_frame >, this );
		if( !added ) {
			remove( );
			return false;
		}

		if( m_sources.m_config )
			add_compare_setting( *m_sources.m_config );

		load_comparison( );

		return true;
	}

	void Timer::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		if( m_listening && m_sources.m_config )
			m_sources.m_config->remove_listener( member_callback< &Timer::on_setting >, this );

		m_listening       = false;
		m_compare_setting = invalid_setting;
		m_sources         = { };
		m_state           = timer_state_t::idle;
		m_ticks           = 0;
		m_following       = false;
		m_held_finish     = no_time;
	}

	void Timer::on_map_loaded( const map_loaded_event_t& event ) {
		const char* map = event.m_map ? event.m_map : "";

		// a restart reloads the same map: its splits stay until the next attempt starts.
		if( std::strncmp( m_map, map, sizeof( m_map ) ) == 0 )
			return;

		// another map: the last attempt's splits and its chamber's comparison no longer apply.
		if( m_state == timer_state_t::running && !m_watching )
			end_running( );

		copy_text( m_map, map );
		clear( );

		// the chamber's PB from the start, so the boards are asked for the player's run before the first
		// attempt.
		load_pb( );
		pick_pb( );
		load_comparison( );
	}

	void Timer::clear( ) {
		// the last attempt.
		m_state       = timer_state_t::idle;
		m_ticks       = 0;
		m_split_count = 0;
		m_following   = false;
		m_held_finish = no_time;

		// the old chamber's PB and golds.
		m_pb_ticks             = no_time;
		m_pb_split_count       = 0;
		m_pb_from_board        = false;
		m_local_pb_ticks       = no_time;
		m_local_pb_split_count = 0;
		m_stored_board_ticks   = no_time;
		m_gold_count           = 0;

		// and its comparison.
		m_compare_split_count  = 0;
		m_compare_player_count = 0;
		m_compare_ticks        = no_time;
		m_path_count           = 0;
		m_path_match           = 0;
		m_pace                 = no_time;
		++m_revision;
	}

	// -- the game's events --

	void Timer::on_mode_changed( const mode_changed_event_t& event ) {
		// an attempt that touched practice mode is never a PB.
		m_practice_mode = event.m_mode == run_mode_t::practice;

		if( m_state == timer_state_t::running && !m_watching )
			m_practice = m_practice || m_practice_mode;
	}

	void Timer::on_frame( const frame_event_t& event ) {
		const game_state_t& state = *event.m_state;
		if( state.m_interval_per_tick > 0.0f )
			m_interval = state.m_interval_per_tick;

		// a board, or a compared board run's splits or path, arrived: the
		// PB (the player's own run may beat the local one) and the
		// comparison are worked out again, once.
		if( m_sources.m_board_revision && m_sources.m_board_revision( m_sources.m_context ) != m_board_revision ) {
			pick_pb( );
			load_comparison( );
		}

		// another trigger set: the route and the finish's name may have changed with it.
		else if( m_sources.m_triggers && m_sources.m_triggers->revision( ) != m_route_revision ) {
			load_pb( );
			pick_pb( );
			load_comparison( );
		}

		// a watched demo's run goes its own way.
		if( m_watching ) {
			follow_watch( state );
			return;
		}

		// between attempts: is the next one coop?
		if( m_state != timer_state_t::running ) {
			m_coop = state.m_coop_role != coop_role_t::none;
			return;
		}

		// a held finish is the time shown until the host's stop.
		if( m_held_finish != no_time ) {
			m_ticks = m_held_finish;
			return;
		}

		check_legal( );

		// ticks, never wall clock: the game's tick since the start.
		const std::int32_t elapsed = state.m_tick - m_start_tick;
		m_ticks                    = elapsed > 0 ? elapsed : 0;

		update_pace( state );
	}

	void Timer::update_pace( const game_state_t& state ) {
		if( m_path_count == 0 || !state.m_player.m_known || state.m_tick == m_pace_tick )
			return;

		m_pace_tick = state.m_tick;

		// standing still falls behind; off the run's route the pace holds.
		const std::size_t match = match_path( m_path.data( ), m_path_count, state.m_player.m_position, m_path_match );
		if( match >= m_path_count )
			return;

		m_path_match = match;
		m_pace       = m_ticks - m_path[ match ].m_ticks;
	}

	void Timer::on_start( const cm_timer_start_event_t& event ) {
		// the engine's timer runs: the game is played, not a demo.
		stop_watching( );

		// a start while running is the same attempt: the game counting it again from zero within the level,
		// which the attempt's time follows, or a coop guest's own start of an attempt that already follows
		// the host's, seen a snapshot later.
		if( m_state == timer_state_t::running && m_held_finish == no_time ) {
			if( !m_following ) {
				m_start_tick = event.m_tick;
				m_ticks      = 0;
			}

			return;
		}

		// only a held finish ends here.
		if( m_state == timer_state_t::running )
			end_running( );

		if( m_enabled.load( std::memory_order_relaxed ) )
			start( event.m_tick );
	}

	void Timer::on_stop( const cm_timer_stop_event_t& event ) {
		if( m_state != timer_state_t::running || m_watching )
			return;

		// a coop guest's own finish of the host's attempt waits for the
		// host's stop, which brings the host's last splits before it.
		if( m_following ) {
			if( !event.m_finished ) {
				end_running( );
				return;
			}

			m_held_finish = event.m_ticks;
			m_ticks       = event.m_ticks;

			return;
		}

		// the game's own count is the official time.
		end( event.m_finished ? attempt_result_t::finished : attempt_result_t::reset, event.m_ticks );
	}

	void Timer::on_restart( const restart_event_t& ) {
		if( m_state == timer_state_t::running && !m_watching )
			end_running( );
	}

	void Timer::on_level_end( const level_end_event_t& ) {
		if( m_state == timer_state_t::running && !m_watching )
			end_running( );
	}

	// -- savestates --

	void Timer::save_state( timer_snapshot_t& snapshot ) const {
		// which attempt, and its time.
		snapshot.m_taken = true;
		snapshot.m_state = m_state;
		std::memcpy( snapshot.m_map, m_map, sizeof( snapshot.m_map ) );
		snapshot.m_start_tick  = m_start_tick;
		snapshot.m_ticks       = m_ticks;
		snapshot.m_started_at  = m_started_at;
		snapshot.m_reasons     = m_reasons;
		snapshot.m_following   = m_following;
		snapshot.m_held_finish = m_held_finish;

		// its splits, and its place on the compared run's path.
		snapshot.m_splits.assign( m_splits.data( ), m_splits.data( ) + m_split_count );
		snapshot.m_path_match = m_path_match;
		snapshot.m_pace_tick  = m_pace_tick;
		snapshot.m_pace       = m_pace;
	}

	bool Timer::restore_state( const timer_snapshot_t& snapshot ) noexcept {
		if( !snapshot.m_taken || m_watching || std::strncmp( snapshot.m_map, m_map, sizeof( m_map ) ) != 0 )
			return false;

		// the attempt as it was, with its splits and pace.
		m_state       = snapshot.m_state;
		m_start_tick  = snapshot.m_start_tick;
		m_ticks       = snapshot.m_ticks;
		m_started_at  = snapshot.m_started_at;
		m_reasons     = snapshot.m_reasons;
		m_following   = snapshot.m_following;
		m_held_finish = snapshot.m_held_finish;
		m_split_count = snapshot.m_splits.size( );
		m_path_match  = snapshot.m_path_match;
		m_pace_tick   = snapshot.m_pace_tick;
		m_pace        = snapshot.m_pace;
		std::copy( snapshot.m_splits.begin( ), snapshot.m_splits.end( ), m_splits.begin( ) );
		update_checkpoints( );

		// a loaded savestate is practice: the attempt can never be stored.
		m_practice = true;
		m_saved    = false;
		++m_revision;

		return true;
	}

	// -- an attempt, from its start to its end --

	void Timer::start( std::int32_t tick ) {
		// a fresh attempt.
		m_state       = timer_state_t::running;
		m_start_tick  = tick;
		m_ticks       = 0;
		m_split_count = 0;
		m_started_at  = m_sources.m_unix_time ? m_sources.m_unix_time( ) : 0;
		m_practice    = m_practice_mode;
		m_golds_shown = !m_practice_mode;
		m_reasons     = 0;
		m_saved       = false;
		m_following   = false;
		m_held_finish = no_time;

		// the pace starts again from the run's first point.
		m_path_match = 0;
		m_pace       = no_time;

		// the comparison comes from the store's cache and what the boards
		// know: read once here, never per tick.
		load_pb( );
		pick_pb( );
		load_comparison( );

		if( m_sources.m_events )
			m_sources.m_events->dispatch(
			    timer_start_event_t{ timer_kind_t::challenge_mode, m_map, cm_category, tick } );

		// after the start went out: run mode forgets the last attempt's
		// settings there, so they don't mark this one.
		check_legal( );
	}

	void Timer::end( attempt_result_t result, std::int32_t ticks ) {
		// the final time, and what kept the setup from counting up to the end.
		m_ticks       = ticks;
		m_state       = result == attempt_result_t::finished ? timer_state_t::finished : timer_state_t::idle;
		m_held_finish = no_time;
		check_legal( );

		// an attempt that doesn't count is never stored: not as a PB,
		// a gold or a finished attempt.
		m_saved = false;

		if( Store* store = m_sources.m_store; store && m_map[ 0 ] && counts( ) )
			m_saved = store_attempt( *store, result, ticks );

		// tell the others.
		if( Events* events = m_sources.m_events ) {
			if( result == attempt_result_t::finished )
				events->dispatch(
				    timer_finish_event_t{ timer_kind_t::challenge_mode, ticks, m_interval,
				                          static_cast< double >( ticks ) * static_cast< double >( m_interval ) } );
			else
				events->dispatch( timer_reset_event_t{ timer_kind_t::challenge_mode, ticks } );
		}

		// a reset leaves no time.
		if( result == attempt_result_t::reset )
			m_ticks = 0;
	}

	bool Timer::store_attempt( Store& store, attempt_result_t result, std::int32_t ticks ) {
		attempt_t attempt{ };
		copy_text( attempt.m_map, m_map );
		copy_text( attempt.m_category, cm_category );
		attempt.m_result     = result;
		attempt.m_ticks      = ticks;
		attempt.m_started_at = m_started_at;
		attempt.m_practice   = m_practice;
		attempt.m_coop       = m_coop;

		std::array< split_t, max_store_splits + 1 > splits{ };

		for( std::size_t index = 0; index < m_split_count; ++index )
			splits[ index ] = m_splits[ index ].m_split;

		// the finish, without a time, after the splits: its segment's gold.
		std::size_t count = m_split_count;
		if( result == attempt_result_t::finished && count > 0 ) {
			copy_text( splits[ count ].m_name, finish_name( ) );
			splits[ count++ ].m_ticks = no_time;
		}

		store.record_attempt( attempt, splits.data( ), count );

		// a store that couldn't open drops the write; the panel then mustn't say "Saved".
		return store.opened( );
	}

	void Timer::check_legal( ) {
		if( m_sources.m_reasons )
			m_reasons |= m_sources.m_reasons( m_sources.m_context );
	}

	std::uint32_t Timer::not_legal( ) const noexcept {
		return run_mode::counting_reasons( m_reasons );
	}

	void Timer::end_running( ) {
		if( m_held_finish != no_time )
			end( attempt_result_t::finished, m_held_finish );
		else
			end( attempt_result_t::reset, m_ticks );
	}

	// -- splits, the player's own and a coop host's --

	bool Timer::split( const char* name, std::int32_t tick ) {
		if( m_state != timer_state_t::running || m_following || m_watching )
			return false;

		return add_split( name, tick - m_start_tick );
	}

	bool Timer::follow_start( std::int32_t tick ) {
		if( m_watching )
			return false;

		// the guest's own start came first: the host's tick is the start, and
		// the host's splits, all of them, replace any taken locally.
		if( m_state == timer_state_t::running && !m_following ) {
			m_start_tick  = tick;
			m_split_count = 0;
			m_following   = true;
			update_checkpoints( );

			return true;
		}

		// a new attempt of the host's while its last one still runs here.
		if( m_state == timer_state_t::running )
			end_running( );

		if( !m_enabled.load( std::memory_order_relaxed ) )
			return false;

		start( tick );
		m_following = true;

		return true;
	}

	void Timer::follow_new_start( std::int32_t tick ) noexcept {
		if( m_state == timer_state_t::running && m_following )
			m_start_tick = tick;
	}

	bool Timer::follow_split( const char* name, std::int32_t ticks ) {
		return m_state == timer_state_t::running && m_following && add_split( name, ticks );
	}

	bool Timer::follow_stop( std::int32_t ticks, bool finished ) {
		if( m_state != timer_state_t::running || !m_following )
			return false;

		end( finished ? attempt_result_t::finished : attempt_result_t::reset, ticks );
		return true;
	}

	bool Timer::add_split( const char* name, std::int32_t ticks ) {
		if( !name || !name[ 0 ] || m_split_count >= m_splits.size( ) )
			return false;

		// take it, then see whether it completes a checkpoint.
		measure_split( name, ticks );
		const live_split_t& live = m_splits[ m_split_count++ ];
		update_checkpoints( );

		// the CM timer's splits all come from split triggers.
		if( m_sources.m_events )
			m_sources.m_events->dispatch( timer_split_event_t{ timer_kind_t::challenge_mode, live.m_split.m_name,
			                                                   static_cast< std::int32_t >( m_split_count - 1 ),
			                                                   live.m_split.m_ticks, live.m_segment, true } );

		return true;
	}

	void Timer::measure_split( const char* name, std::int32_t ticks ) {
		// a player's own split of a pair is a segment from the last
		// checkpoint both passed (player_segment_start), as golds store it;
		// every other split's is from the split before.
		std::int32_t previous = m_split_count ? m_splits[ m_split_count - 1 ].m_split.m_ticks : 0;

		// the hits so far and this one, which pairs a half before it too.
		std::array< split_t, max_store_splits + 1 > hits{ };

		for( std::size_t index = 0; index < m_split_count; ++index )
			hits[ index ] = m_splits[ index ].m_split;

		copy_text( hits[ m_split_count ].m_name, name );
		hits[ m_split_count ].m_ticks = ticks;

		// the pairs still to come: the trigger set's, and the comparison's
		// players without a set, as update_checkpoints waits for them.
		const char* names[ 2 * max_store_splits ]{ };
		std::size_t name_count = m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits )
		                                              : 0;

		for( std::size_t index = 0; index < m_compare_player_count; ++index )
			names[ name_count++ ] = m_compare_players[ index ].m_name;

		// half of a pair starts where both players last were.
		player_split_t player{ };
		if( player_split( name, player ) && paired_split( player, hits.data( ), m_split_count + 1, names, name_count ) )
			previous = player_segment_start( hits.data( ), m_split_count + 1, m_split_count, names, name_count );

		measure( name, ticks, previous, m_pb_splits.data( ), m_pb_split_count, m_splits[ m_split_count ] );
	}

	void Timer::players( const char* row, row_players_t& players ) const noexcept {
		const char*       rules[ max_store_splits ]{ };
		const std::size_t rule_count =
		    m_sources.m_triggers ? m_sources.m_triggers->split_names( rules, max_store_splits ) : 0;
		row_players( row, { rules, rule_count }, { m_splits.data( ), m_split_count },
		             { m_compare_players.data( ), m_compare_player_count }, players );
	}

	void Timer::measure( const char* name, std::int32_t ticks, std::int32_t previous, const split_t* pb_splits,
	                     std::size_t pb_count, live_split_t& live ) const noexcept {
		live = { };
		copy_text( live.m_split.m_name, name );

		live.m_split.m_ticks = ticks > 0 ? ticks : 0;
		live.m_segment       = live.m_split.m_ticks - previous;

		// against the PB.
		const split_t* pb = find_split( pb_splits, pb_count, name );
		live.m_pb_delta   = pb ? delta( live.m_split.m_ticks, pb->m_ticks ) : no_time;

		// against the gold. none in practice: nothing shows one or a time save.
		const split_t* gold = shows_golds( ) ? find_split( m_golds.data( ), m_gold_count, name ) : nullptr;
		live.m_gold         = gold ? gold->m_ticks : no_time;
		live.m_new_gold     = shows_golds( ) && beats_gold( live.m_segment, live.m_gold );
	}

	bool Timer::waits_for_partner( const char* partner, const char* const* names, std::size_t name_count ) const noexcept {
		// already reached?
		for( std::size_t index = 0; index < m_split_count; ++index ) {
			if( std::strcmp( m_splits[ index ].m_split.m_name, partner ) == 0 )
				return false;
		}

		// can it still come?
		for( std::size_t index = 0; index < name_count; ++index ) {
			if( std::strcmp( names[ index ], partner ) == 0 )
				return true;
		}

		return find_split( m_compare_players.data( ), m_compare_player_count, partner ) != nullptr;
	}

	void Timer::update_checkpoints( ) noexcept {
		const char*       names[ max_store_splits ]{ };
		const std::size_t name_count =
		    m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits ) : 0;

		// a checkpoint only one player has reached isn't one yet: its other
		// half is in the trigger set, or in the comparison without a set.
		std::array< split_t, max_store_splits > hits{ };
		std::size_t                             count{ };

		for( std::size_t index = 0; index < m_split_count; ++index ) {
			player_split_t player{ };
			if( !player_split( m_splits[ index ].m_split.m_name, player ) ||
			    !waits_for_partner( player.m_partner, names, name_count ) )
				hits[ count++ ] = m_splits[ index ].m_split;
		}

		// each checkpoint against the route's, a segment from the one before.
		std::array< split_t, max_store_splits > checkpoints{ };
		m_checkpoint_count = fold_checkpoints( hits.data( ), count, checkpoints.data( ), checkpoints.size( ) );
		std::int32_t previous{ };

		for( std::size_t index = 0; index < m_checkpoint_count; ++index ) {
			measure( checkpoints[ index ].m_name, checkpoints[ index ].m_ticks, previous, m_route.data( ),
			         m_route_count, m_checkpoints[ index ] );
			previous = m_checkpoints[ index ].m_split.m_ticks;
		}
	}
}
