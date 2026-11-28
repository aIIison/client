#include "attempts/attempts.h"
#include "events.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer/timer.h"

#include <cstring>

namespace p2sr::tests {
	namespace {
		// odd and even counts (halves round up), ties, and the bounds.
		bool test_median( ) {
			const std::int32_t odd[]{ 900, 300, 600 };
			const std::int32_t even[]{ 103, 100, 200, 90 };
			const std::int32_t exact[]{ 100, 102 };
			const std::int32_t ties[]{ 500, 500, 400, 500 };
			std::int32_t       many[ max_store_history + 1 ]{ };

			return attempts::median_ticks( odd, 3 ) == 600 && attempts::median_ticks( even, 4 ) == 102 && attempts::median_ticks( exact, 2 ) == 101 &&
			       attempts::median_ticks( ties, 4 ) == 500 && attempts::median_ticks( odd, 1 ) == 900 && attempts::median_ticks( odd, 0 ) == no_time &&
			       attempts::median_ticks( nullptr, 3 ) == no_time && attempts::median_ticks( many, max_store_history ) == 0 &&
			       attempts::median_ticks( many, max_store_history + 1 ) == no_time;
		}

		bool test_graph_empty_and_single( ) {
			attempts::history_graph_t graph;
			const std::int32_t        single[]{ 565 };
			const bool                empty = !attempts::build_graph( single, 0, 565, graph ) && graph.m_count == 0 && graph.m_median_ticks == no_time &&
			                   !attempts::build_graph( nullptr, 1, 565, graph );

			// one attempt is the PB, the fastest and the slowest: height 0.
			return empty && attempts::build_graph( single, 1, 565, graph ) && graph.m_count == 1 && graph.m_bars[ 0 ].m_ticks == 565 && graph.m_bars[ 0 ].m_height == 0.0f &&
			       graph.m_bars[ 0 ].m_pb && graph.m_median_ticks == 565;
		}

		// heights from the PB to the slowest shown, and the median of the bars.
		bool test_graph_scale( ) {
			attempts::history_graph_t graph;
			const std::int32_t        times[]{ 700, 600, 800, 650 };
			if( !attempts::build_graph( times, 4, 600, graph ) )
				return false;

			const bool scaled = graph.m_count == 4 && graph.m_bars[ 0 ].m_height == 0.5f && graph.m_bars[ 1 ].m_height == 0.0f && graph.m_bars[ 2 ].m_height == 1.0f &&
			                    graph.m_bars[ 3 ].m_height == 0.25f && graph.m_bars[ 1 ].m_pb && !graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 2 ].m_pb && !graph.m_bars[ 3 ].m_pb &&
			                    graph.m_median_ticks == 675;

			// a PB older than the bars is still the floor, and no bar is marked.
			const std::int32_t later[]{ 700, 800 };
			const bool         older = attempts::build_graph( later, 2, 600, graph ) && graph.m_bars[ 0 ].m_height == 0.5f && graph.m_bars[ 1 ].m_height == 1.0f &&
			                   !graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 1 ].m_pb && graph.m_median_ticks == 750;

			// without a PB the fastest bar is the floor and none is marked.
			const bool no_pb = attempts::build_graph( later, 2, no_time, graph ) && graph.m_bars[ 0 ].m_height == 0.0f && graph.m_bars[ 1 ].m_height == 1.0f &&
			                   !graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 1 ].m_pb;

			return scaled && older && no_pb;
		}

		// a tie with the PB doesn't beat it: only the oldest such bar is marked.
		bool test_graph_ties( ) {
			attempts::history_graph_t graph;
			const std::int32_t        times[]{ 650, 600, 700, 600 };
			const bool                tied = attempts::build_graph( times, 4, 600, graph ) && graph.m_bars[ 1 ].m_pb && !graph.m_bars[ 3 ].m_pb &&
			                  graph.m_bars[ 1 ].m_height == 0.0f && graph.m_bars[ 3 ].m_height == 0.0f && graph.m_median_ticks == 625;

			const std::int32_t same[]{ 600, 600, 600 };
			const bool         flat = attempts::build_graph( same, 3, 600, graph ) && graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 1 ].m_pb && !graph.m_bars[ 2 ].m_pb &&
			                  graph.m_bars[ 2 ].m_height == 0.0f && graph.m_median_ticks == 600;

			return tied && flat;
		}

		// more than 16 times: the newest 16, oldest first.
		bool test_graph_window( ) {
			std::int32_t times[ 20 ]{ };
			for( std::int32_t index = 0; index < 20; ++index )
				times[ index ] = 1000 + index;

			attempts::history_graph_t graph;
			return attempts::build_graph( times, 20, 1000, graph ) && graph.m_count == attempts::max_graph_bars && graph.m_bars[ 0 ].m_ticks == 1004 &&
			       graph.m_bars[ 15 ].m_ticks == 1019 && graph.m_bars[ 15 ].m_height == 1.0f && graph.m_bars[ 0 ].m_height > 0.0f && graph.m_median_ticks == 1012;
		}

		// the store's history and PB: practice and reset attempts make no bars.
		bool test_graph_from_store( ) {
			TempFolder folder{ "attempts" };
			Store      store;
			if( !store.open( folder.path( ) ) )
				return false;

			const auto record = [ & ]( attempt_result_t result, std::int32_t ticks, bool practice ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, sizeof( attempt.m_map ), "sp_a1_intro3" );
				copy_text( attempt.m_category, sizeof( attempt.m_category ), timer::cm_category );
				attempt.m_result   = result;
				attempt.m_ticks    = ticks;
				attempt.m_practice = practice;
				store.record_attempt( attempt, nullptr, 0 );
			};
			record( attempt_result_t::finished, 700, false );
			record( attempt_result_t::finished, 400, true );
			record( attempt_result_t::reset, 100, false );
			record( attempt_result_t::finished, 600, false );
			record( attempt_result_t::finished, 900, false );

			// the writes land on the worker; reopening waits for them.
			store.close( );
			if( !store.open( folder.path( ) ) )
				return false;

			attempts::history_graph_t graph;
			return attempts::chamber_graph( store, "sp_a1_intro3", timer::cm_category, graph ) && graph.m_count == 3 && graph.m_bars[ 0 ].m_ticks == 700 &&
			       graph.m_bars[ 1 ].m_pb && graph.m_bars[ 1 ].m_ticks == 600 && graph.m_bars[ 2 ].m_height == 1.0f && graph.m_median_ticks == 700 &&
			       !attempts::chamber_graph( store, "sp_a1_intro4", timer::cm_category, graph );
		}

		// counts, finish rate, best, mean and median, and resets per segment.
		bool test_counts( ) {
			attempts::chamber_session_t chamber;
			const bool                  none = attempts::finish_rate( chamber.m_counts ) == 0 && attempts::mean_ticks( chamber ) == no_time &&
			                  attempts::median_ticks( chamber ) == no_time && chamber.m_best_ticks == no_time;

			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 0 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 2 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 2 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 500 );
			attempts::count_attempt( chamber, attempt_result_t::finished, 600, 3 );
			attempts::count_attempt( chamber, attempt_result_t::finished, 501, 3 );
			const bool counted = chamber.m_counts.m_attempts == 6 && chamber.m_counts.m_finished == 2 && chamber.m_counts.m_resets[ 0 ] == 1 &&
			                     chamber.m_counts.m_resets[ 2 ] == 2 && chamber.m_counts.m_resets[ attempts::reset_segment_count - 1 ] == 1 &&
			                     attempts::finish_rate( chamber.m_counts ) == 33 && chamber.m_best_ticks == 501 && attempts::mean_ticks( chamber ) == 551 &&
			                     attempts::median_ticks( chamber ) == 551;

			// the median keeps the newest times; the mean and the best keep all.
			attempts::chamber_session_t long_session;
			for( std::int32_t index = 0; index < 70; ++index )
				attempts::count_attempt( long_session, attempt_result_t::finished, index < 6 ? 10 : 1000 + index, 0 );
			const bool windowed = long_session.m_timed == 70 && long_session.m_best_ticks == 10 && attempts::median_ticks( long_session ) == 1038 &&
			                      attempts::mean_ticks( long_session ) == 949 && attempts::finish_rate( long_session.m_counts ) == 100;

			return none && counted && windowed;
		}

		// a timer and the session stats on the same events, as in the client:
		// the stats installed first.
		struct rig_t {
			Events                 m_events;
			attempts::SessionStats m_stats;
			timer::Timer           m_timer;
			game_state_t           m_state{ };

			bool install( ) {
				m_state.m_interval_per_tick = timer::default_interval_per_tick;
				return m_stats.install( { &m_events, &m_timer } ) && m_timer.install( { &m_events, nullptr, nullptr } );
			}

			void load( const char* map ) {
				m_events.dispatch( map_loaded_event_t{ map } );
			}

			void start( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ 0, 0.0f, &m_state } );
				m_events.dispatch( cm_timer_start_event_t{ tick } );
			}

			void restart( ) {
				m_events.dispatch( restart_event_t{ "", m_state.m_tick } );
			}

			void mode( run_mode_t mode, run_mode_t previous ) {
				m_events.dispatch( mode_changed_event_t{ mode, previous } );
			}
		};

		bool test_session( ) {
			rig_t rig;
			if( !rig.install( ) )
				return false;
			rig.load( "sp_a1_intro3" );

			// a reset in the second segment, an unfinished stop in the first,
			// a start without a stop, leaving the level, and two finishes.
			rig.start( 100 );
			rig.m_timer.split( "a", 200 );
			rig.restart( );
			rig.start( 300 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 350, 50, false } );
			rig.start( 400 );
			rig.start( 500 );
			rig.m_timer.split( "a", 550 );
			rig.m_timer.split( "b", 600 );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 650 } );
			rig.start( 700 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1300, 600, true } );
			rig.start( 1400 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1900, 500, true } );

			const attempts::chamber_session_t* run     = rig.m_stats.chamber( "sp_a1_intro3", false );
			const attempts::attempt_counts_t&  session = rig.m_stats.session( false );
			const bool                         counted = run && run->m_counts.m_attempts == 6 && run->m_counts.m_finished == 2 && run->m_counts.m_resets[ 0 ] == 2 &&
			                     run->m_counts.m_resets[ 1 ] == 1 && run->m_counts.m_resets[ 2 ] == 1 && run->m_best_ticks == 500 && attempts::mean_ticks( *run ) == 550 &&
			                     session.m_attempts == 6 && session.m_finished == 2 && rig.m_stats.revision( ) == 6;

			// an attempt that touches practice mode counts apart, even after it
			// switches back; the next one starts in run mode again.
			rig.start( 2000 );
			rig.mode( run_mode_t::practice, run_mode_t::run );
			rig.mode( run_mode_t::run, run_mode_t::practice );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2100, 100, true } );
			rig.start( 2200 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2600, 400, true } );
			const attempts::chamber_session_t* practice  = rig.m_stats.chamber( "sp_a1_intro3", true );
			const bool                         practiced = practice && practice->m_counts.m_attempts == 1 && practice->m_best_ticks == 100 &&
			                       rig.m_stats.session( true ).m_finished == 1 && run->m_counts.m_attempts == 7 && run->m_best_ticks == 400;

			// a map outside the challenge mode list counts for the session only.
			rig.load( "workshop_map" );
			rig.start( 3000 );
			rig.restart( );
			const bool other = !rig.m_stats.chamber( "workshop_map", false ) && session.m_attempts == 8 && session.m_resets[ 0 ] == 3;

			// with the timer off nothing starts, so nothing is counted.
			rig.m_timer.set_enabled( false );
			rig.start( 4000 );
			rig.restart( );
			const bool off = session.m_attempts == 8 && rig.m_stats.revision( ) == 9;

			return counted && practiced && other && off;
		}

		// no install without its sources, and no counting after remove.
		bool test_session_lifecycle( ) {
			Events                 events;
			timer::Timer           timer;
			attempts::SessionStats stats;
			if( stats.install( { nullptr, &timer } ) || stats.install( { &events, nullptr } ) || stats.chamber( "sp_a1_intro3", false ) ||
			    !stats.install( { &events, &timer } ) || events.listener_count( event_t::restart ) != 1 || !timer.install( { &events, nullptr, nullptr } ) )
				return false;

			stats.remove( );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( cm_timer_start_event_t{ 10 } );
			events.dispatch( restart_event_t{ "sp_a1_intro3", 20 } );

			return events.listener_count( event_t::restart ) == 1 && stats.revision( ) == 0 && stats.session( false ).m_attempts == 0 && stats.chamber( "sp_a1_intro3", false ) &&
			       stats.chamber( "sp_a1_intro3", false )->m_counts.m_attempts == 0;
		}

		constexpr test_t tests[]{
		    { "attempts median", test_median },
		    { "attempts graph empty and single", test_graph_empty_and_single },
		    { "attempts graph scale", test_graph_scale },
		    { "attempts graph ties", test_graph_ties },
		    { "attempts graph window", test_graph_window },
		    { "attempts graph from store", test_graph_from_store },
		    { "attempts counts", test_counts },
		    { "attempts session", test_session },
		    { "attempts session lifecycle", test_session_lifecycle },
		};
	}

	// attempts tests go here, in this file only.
	test_table_t attempts_tests( ) noexcept {
		return make_table( tests );
	}
}
