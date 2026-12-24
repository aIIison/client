#include "run/timer.h"

#include "callback.h"
#include "checkpoints.h"
#include "find_or_add.h"
#include "text.h"
#include "triggers/triggers.h"

#include <algorithm>

// what the live timer measures an attempt against: the PB, the golds, the route and the chosen comparison.
namespace p2sr::timer {
	// ---- the PB, the golds and the route -------------------------------------------

	void Timer::load_pb( ) {
		m_local_pb_ticks       = no_time;
		m_stored_board_ticks   = no_time;
		m_local_pb_split_count = 0;
		m_gold_count           = 0;
		m_finish_gold          = no_time;

		const Store* store = m_sources.m_store;
		if( !store || !m_map[ 0 ] )
			return;

		// the chamber's times, then the splits and golds.
		chamber_stats_t stats{ };
		if( store->chamber( m_map, cm_category, stats ) ) {
			m_local_pb_ticks     = stats.m_local_pb_ticks;
			m_stored_board_ticks = stats.m_board_pb_ticks;
		}

		m_local_pb_split_count = store->pb_splits( m_map, cm_category, m_local_pb_splits.data( ),
		                                           m_local_pb_splits.size( ) );
		m_gold_count           = store->gold_splits( m_map, cm_category, m_golds.data( ), m_golds.size( ) );

		// the finish's gold is no split's: it counts, but never lists.
		const split_t* finish = find_split( m_golds.data( ), m_gold_count, finish_name( ) );
		if( finish ) {
			m_finish_gold = finish->m_ticks;
			const auto at = m_golds.begin( ) + ( finish - m_golds.data( ) );
			std::copy( at + 1, m_golds.begin( ) + static_cast< std::ptrdiff_t >( m_gold_count ), at );
			--m_gold_count;
		}

		// a run from before checkpoints has no golds of theirs.
		improve_golds( m_local_pb_splits.data( ), m_local_pb_split_count, m_local_pb_ticks );
	}

	const char* Timer::finish_name( ) const noexcept {
		return m_sources.m_triggers ? m_sources.m_triggers->finish_name( ) : "Finish";
	}

	std::size_t Timer::set_route( split_t* route, std::size_t capacity ) const noexcept {
		// every trigger as a split without a time.
		const char*                             names[ max_store_splits ]{ };
		std::array< split_t, max_store_splits > splits{ };

		const std::size_t count = m_sources.m_triggers ? m_sources.m_triggers->split_names( names, max_store_splits )
		                                               : 0;
		for( std::size_t index = 0; index < count; ++index ) {
			copy_text( splits[ index ].m_name, names[ index ] );
			splits[ index ].m_ticks = no_time;
		}

		// a coop pair is one checkpoint.
		return fold_checkpoints( splits.data( ), count, route, capacity );
	}

	void Timer::improve_golds( const split_t* run, std::size_t count, std::int32_t ticks ) noexcept {
		std::array< split_t, max_store_splits > route{ };
		const std::size_t                       route_count = set_route( route.data( ), route.size( ) );

		// the splits' segments.
		std::array< split_t, max_store_splits > checkpoints{ };

		const std::size_t folded = fold_checkpoints( run, count, checkpoints.data( ), checkpoints.size( ) );
		m_gold_count             = fold_golds( checkpoints.data( ), folded, m_golds.data( ), m_gold_count, m_golds.size( ),
		                                       route.data( ), route_count );

		// and the one from the last split to the finish.
		const std::int32_t finish = finish_segment( checkpoints.data( ), folded, ticks, route.data( ), route_count );
		if( beats_gold( finish, m_finish_gold ) )
			m_finish_gold = finish;
	}

	void Timer::pick_pb( ) {
		// the player's own run as the boards know it now (time, and splits
		// once known); while they know none, the store's board time.
		board_run_t own{ };
		own.m_ticks            = no_time;
		own.m_splits           = m_own_splits.data( );
		own.m_split_capacity   = m_own_splits.size( );
		std::int32_t board     = m_stored_board_ticks;
		std::size_t  own_count = 0;

		const bool can_ask = m_sources.m_board_run && m_map[ 0 ];
		const bool known   = can_ask &&
		                   m_sources.m_board_run( m_sources.m_context, m_map, comparison_t::personal_best, own );

		if( known && own.m_ticks != no_time ) {
			board     = own.m_ticks;
			own_count = std::min( own.m_split_count, own.m_split_capacity );
		}

		// its segments are golds too.
		improve_golds( m_own_splits.data( ), own_count, own.m_ticks );

		// a local PB counts only when it beats the board run.
		m_pb_from_board = board_pb_wins( m_local_pb_ticks, board );
		m_pb_ticks      = m_pb_from_board ? board : m_local_pb_ticks;

		const split_t*    from       = m_pb_from_board ? m_own_splits.data( ) : m_local_pb_splits.data( );
		const std::size_t from_count = m_pb_from_board ? own_count : m_local_pb_split_count;
		std::copy_n( from, from_count, m_pb_splits.data( ) );
		m_pb_split_count = from_count;

		// splits already taken measure against the PB picked now.
		for( std::size_t index = 0; index < m_split_count; ++index ) {
			live_split_t&  live = m_splits[ index ];
			const split_t* pb   = find_split( m_pb_splits.data( ), m_pb_split_count, live.m_split.m_name );
			live.m_pb_delta     = pb ? delta( live.m_split.m_ticks, pb->m_ticks ) : no_time;
		}
	}

	namespace {
		// whether every split is one of the route's.
		bool route_has_all( const split_t* splits, std::size_t count, const split_t* route,
		                    std::size_t route_count ) noexcept {
			for( std::size_t index = 0; index < count; ++index ) {
				if( !find_split( route, route_count, splits[ index ].m_name ) )
					return false;
			}

			return true;
		}
	}

	void Timer::load_route( ) {
		m_route_revision = m_sources.m_triggers ? m_sources.m_triggers->revision( ) : 0;
		std::array< split_t, max_store_splits > pb{ };
		const std::size_t                       pb_count  = fold_checkpoints( m_pb_splits.data( ), m_pb_split_count, pb.data( ), pb.size( ) );
		const std::size_t                       set_count = set_route( m_route.data( ), m_route.size( ) );

		// a PB with splits the set doesn't have (another set's, a mod's) is the route. else the set's checkpoints are,
		// with the PB's times: a board run read with an older category lacks some of them, and the sum of best counts
		// every one.
		const bool within = set_count > 0 && route_has_all( pb.data( ), pb_count, m_route.data( ), set_count );

		if( pb_count > 0 && !within ) {
			std::copy_n( pb.data( ), pb_count, m_route.data( ) );
			m_route_count = pb_count;

			return;
		}

		// the set's checkpoints, with the PB's times where it has them.
		m_route_count = set_count;

		for( std::size_t index = 0; index < pb_count; ++index ) {
			const split_t* at = find_split( m_route.data( ), set_count, pb[ index ].m_name );

			m_route[ static_cast< std::size_t >( at - m_route.data( ) ) ].m_ticks = pb[ index ].m_ticks;
		}
	}

	// ---- what the splits are measured against --------------------------------------

	void Timer::add_compare_setting( Config& config ) {
		setting_info_t info{ };
		info.m_name         = compare_setting;
		info.m_owner        = "client";
		info.m_section      = "Timer";
		info.m_label        = "Compare against";
		info.m_description  = "What your splits and final time are measured against.";
		info.m_type         = setting_type_t::choice;
		info.m_default_text = comparison_id( comparison_t::personal_best );
		info.m_choices      = comparison_choices( );
		info.m_choice_count = comparison_count;

		// the config may have it from an earlier install.
		m_compare_setting = find_or_add( config, info );
		m_listening       = m_compare_setting != invalid_setting &&
		              config.add_listener( member_callback< &Timer::on_setting >, this );
	}

	void Timer::on_setting( setting_id_t setting ) {
		if( setting == m_compare_setting )
			load_comparison( );
	}

	void Timer::set_comparison( comparison_t comparison ) {
		if( !comparison_id( comparison ) )
			return;

		// saved in the setting, whose listener reloads the comparison.
		if( m_sources.m_config && m_compare_setting != invalid_setting ) {
			m_sources.m_config->set_text( m_compare_setting, comparison_id( comparison ) );
			return;
		}

		// without a config it is applied directly.
		m_chosen = comparison;
		load_comparison( );
	}

	comparison_t Timer::chosen_comparison( ) const {
		if( !m_sources.m_config || m_compare_setting == invalid_setting )
			return m_chosen;

		comparison_t chosen{ comparison_t::personal_best };
		comparison_named( m_sources.m_config->text( m_compare_setting ), chosen );

		return chosen;
	}

	void Timer::compare_with_record( bool always ) {
		if( always == m_record_only )
			return;

		m_record_only = always;
		load_comparison( );
	}

	comparison_source_t Timer::comparison_source( comparison_t comparison, board_run_t& run,
	                                              std::array< split_t, max_store_splits >& checkpoints,
	                                              bool                                     view ) const {
		// the board run as the boards know it now; asking never waits.
		const bool board = comparison == comparison_t::world_record || comparison == comparison_t::board_run;
		const auto ask   = view && m_sources.m_view_board_run ? m_sources.m_view_board_run : m_sources.m_board_run;
		const bool known = board && ask && m_map[ 0 ] && ask( m_sources.m_context, m_map, comparison, run );

		if( !known ) {
			run.m_ticks       = no_time;
			run.m_label[ 0 ]  = '\0';
			run.m_split_count = 0;
			run.m_path_count  = 0;
		}

		// its splits as checkpoints.
		const std::size_t run_count        = run.m_splits ? std::min( run.m_split_count, run.m_split_capacity ) : 0;
		const std::size_t checkpoint_count = fold_checkpoints( run.m_splits, run_count, checkpoints.data( ),
		                                                       checkpoints.size( ) );

		comparison_source_t source{ };

		// the PB's checkpoints are the route.
		source.m_pb_splits      = m_route.data( );
		source.m_pb_split_count = m_pb_split_count > 0 ? m_route_count : 0;
		source.m_pb_ticks       = m_pb_ticks;
		source.m_pb_hits        = m_pb_splits.data( );
		source.m_pb_hit_count   = m_pb_split_count;

		source.m_golds       = m_golds.data( );
		source.m_gold_count  = m_gold_count;
		source.m_finish_gold = m_finish_gold;

		source.m_route       = m_route.data( );
		source.m_route_count = m_route_count;

		source.m_board_run_ticks       = run.m_ticks;
		source.m_board_run_splits      = checkpoints.data( );
		source.m_board_run_split_count = checkpoint_count;
		source.m_board_run_hits        = run.m_splits;
		source.m_board_run_hit_count   = run_count;

		return source;
	}

	std::size_t Timer::comparison_splits( comparison_t comparison, split_t* splits, std::size_t capacity,
	                                      std::int32_t& final_ticks ) const {
		std::array< split_t, max_store_splits > run_splits{ };
		std::array< split_t, max_store_splits > checkpoints{ };
		board_run_t                             run{ };
		run.m_splits         = run_splits.data( );
		run.m_split_capacity = run_splits.size( );

		return build_comparison( comparison, comparison_source( comparison, run, checkpoints, true ), splits, capacity,
		                         final_ticks );
	}

	void Timer::load_comparison( ) {
		load_route( );

		// a takeover's, or the player's own pick?
		const comparison_t chosen = m_record_only ? comparison_t::world_record : chosen_comparison( );

		// where a board run's splits and path go.
		board_run_t run{ };
		run.m_splits         = m_board_run_splits.data( );
		run.m_split_capacity = m_board_run_splits.size( );
		run.m_path           = m_path.data( );
		run.m_path_capacity  = m_path.size( );

		if( m_sources.m_board_revision )
			m_board_revision = m_sources.m_board_revision( m_sources.m_context );

		std::array< split_t, max_store_splits > checkpoints{ };
		const comparison_source_t               source = comparison_source( chosen, run, checkpoints );

		// the splits it is measured against, each coop player's, and the name the HUD shows.
		m_comparison           = chosen;
		m_compare_split_count  = build_comparison( chosen, source, m_compare_splits.data( ), m_compare_splits.size( ),
		                                           m_compare_ticks );
		m_compare_player_count = build_player_comparison( chosen, source, m_compare_splits.data( ),
		                                                  m_compare_split_count, m_compare_players.data( ),
		                                                  m_compare_players.size( ) );

		const bool board = chosen == comparison_t::world_record || chosen == comparison_t::board_run;
		copy_text( m_compare_label, board && run.m_label[ 0 ] ? run.m_label : comparison_short_label( chosen ) );

		// a new path matches from its start (the whole path is searched when
		// the player is far past it); the same one keeps its place.
		const std::size_t path_count = std::min( run.m_path_count, run.m_path_capacity );
		if( path_count != m_path_count ) {
			m_path_count = path_count;
			m_path_match = 0;
			m_pace       = no_time;
		}

		update_checkpoints( );
		++m_revision;
	}

	// ---- the sum of best ------------------------------------------------------

	std::int32_t Timer::chamber_sum_of_best( ) const noexcept {
		if( !shows_golds( ) )
			return no_time;

		// this attempt's new golds count only while it does: one that
		// doesn't never sets a gold.
		const std::size_t counted = counts( ) ? m_checkpoint_count : 0;
		std::int32_t      finish  = m_finish_gold;

		if( m_state == timer_state_t::finished && counted > 0 ) {
			const std::int32_t segment = m_ticks - m_checkpoints[ counted - 1 ].m_split.m_ticks;

			if( beats_gold( segment, finish ) )
				finish = segment;
		}

		// over the route, when it is known.
		if( m_route_count > 0 ) {
			const std::int32_t sum = sum_of_best( m_route.data( ), m_route_count, m_golds.data( ), m_gold_count,
			                                      m_checkpoints.data( ), counted );

			return add_segment( sum, finish );
		}

		// else a finished attempt's own splits are the route.
		if( m_state != timer_state_t::finished )
			return no_time;

		return add_segment( finished_sum_of_best( m_golds.data( ), m_gold_count, m_checkpoints.data( ), counted ),
		                    finish );
	}
}
