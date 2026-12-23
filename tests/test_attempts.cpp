#include "run/attempt_stats.h"
#include "run/attempts.h"
#include "display_format.h"
#include "events.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"

#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// odd and even counts (halves round up), ties, and the bounds.
		bool test_median( ) {
			const std::int32_t odd[]{ 900, 300, 600 };
			const std::int32_t even[]{ 103, 100, 200, 90 };
			const std::int32_t exact[]{ 100, 102 };
			const std::int32_t ties[]{ 500, 500, 400, 500 };
			std::int32_t       many[ max_store_history + 1 ]{ };

			// the middle of the times, then the inputs that have none.
			return attempts::median_ticks( odd, 3 ) == 600 && attempts::median_ticks( even, 4 ) == 102 &&
			       attempts::median_ticks( exact, 2 ) == 101 && attempts::median_ticks( ties, 4 ) == 500 &&
			       attempts::median_ticks( odd, 1 ) == 900 && attempts::median_ticks( odd, 0 ) == no_time &&
			       attempts::median_ticks( nullptr, 3 ) == no_time &&
			       attempts::median_ticks( many, max_store_history ) == 0 &&
			       attempts::median_ticks( many, max_store_history + 1 ) == no_time;
		}

		bool test_graph_empty_and_single( ) {
			attempts::history_graph_t graph;
			const std::int32_t        single[]{ 565 };

			// no times make no graph.
			if( attempts::build_graph( single, 0, 565, graph ) || graph.m_count != 0 ||
			    graph.m_median_ticks != no_time )
				return false;

			if( attempts::build_graph( nullptr, 1, 565, graph ) )
				return false;

			// one attempt is the PB, the fastest and the slowest: height 0.
			return attempts::build_graph( single, 1, 565, graph ) && graph.m_count == 1 &&
			       graph.m_bars[ 0 ].m_ticks == 565 && graph.m_bars[ 0 ].m_height == 0.0f && graph.m_bars[ 0 ].m_pb &&
			       graph.m_median_ticks == 565;
		}

		// heights from the PB to the slowest shown, and the median of the bars.
		bool test_graph_scale( ) {
			attempts::history_graph_t graph;
			const std::int32_t        times[]{ 700, 600, 800, 650 };

			// with the PB among the bars.
			if( !attempts::build_graph( times, 4, 600, graph ) )
				return false;

			const bool scaled = graph.m_count == 4 && graph.m_bars[ 0 ].m_height == 0.5f &&
			                    graph.m_bars[ 1 ].m_height == 0.0f && graph.m_bars[ 2 ].m_height == 1.0f &&
			                    graph.m_bars[ 3 ].m_height == 0.25f && graph.m_bars[ 1 ].m_pb &&
			                    !graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 2 ].m_pb && !graph.m_bars[ 3 ].m_pb &&
			                    graph.m_median_ticks == 675;

			if( !scaled )
				return false;

			// a PB older than the bars is still the floor, and no bar is marked.
			const std::int32_t later[]{ 700, 800 };
			const bool older = attempts::build_graph( later, 2, 600, graph ) && graph.m_bars[ 0 ].m_height == 0.5f &&
			                   graph.m_bars[ 1 ].m_height == 1.0f && !graph.m_bars[ 0 ].m_pb &&
			                   !graph.m_bars[ 1 ].m_pb && graph.m_median_ticks == 750;

			if( !older )
				return false;

			// without a PB the fastest bar is the floor and none is marked.
			const bool no_pb = attempts::build_graph( later, 2, no_time, graph ) &&
			                   graph.m_bars[ 0 ].m_height == 0.0f && graph.m_bars[ 1 ].m_height == 1.0f &&
			                   !graph.m_bars[ 0 ].m_pb && !graph.m_bars[ 1 ].m_pb;

			return no_pb;
		}

		// a tie with the PB doesn't beat it: only the oldest such bar is marked.
		bool test_graph_ties( ) {
			attempts::history_graph_t graph;
			const std::int32_t        times[]{ 650, 600, 700, 600 };

			// two attempts with the PB's time.
			const bool tied = attempts::build_graph( times, 4, 600, graph ) && graph.m_bars[ 1 ].m_pb &&
			                  !graph.m_bars[ 3 ].m_pb && graph.m_bars[ 1 ].m_height == 0.0f &&
			                  graph.m_bars[ 3 ].m_height == 0.0f && graph.m_median_ticks == 625;

			if( !tied )
				return false;

			// every attempt with the PB's time.
			const std::int32_t same[]{ 600, 600, 600 };
			const bool         flat = attempts::build_graph( same, 3, 600, graph ) && graph.m_bars[ 0 ].m_pb &&
			                  !graph.m_bars[ 1 ].m_pb && !graph.m_bars[ 2 ].m_pb &&
			                  graph.m_bars[ 2 ].m_height == 0.0f && graph.m_median_ticks == 600;

			return flat;
		}

		// more than 16 times: the newest 16, oldest first.
		bool test_graph_window( ) {
			// 20 attempts, each a tick slower than the one before.
			std::int32_t times[ 20 ]{ };

			for( std::int32_t index = 0; index < 20; ++index )
				times[ index ] = 1000 + index;

			attempts::history_graph_t graph;

			return attempts::build_graph( times, 20, 1000, graph ) && graph.m_count == attempts::max_graph_bars &&
			       graph.m_bars[ 0 ].m_ticks == 1004 && graph.m_bars[ 15 ].m_ticks == 1019 &&
			       graph.m_bars[ 15 ].m_height == 1.0f && graph.m_bars[ 0 ].m_height > 0.0f &&
			       graph.m_median_ticks == 1012;
		}

		// an attempt on sp_a1_intro3 in the store, with a "Door" split when one is counted.
		void record_attempt( Store& store, attempt_result_t result, std::int32_t ticks, bool practice,
		                     std::size_t split_count = 0 ) {
			attempt_t attempt{ };
			copy_text( attempt.m_map, sizeof( attempt.m_map ), "sp_a1_intro3" );
			copy_text( attempt.m_category, sizeof( attempt.m_category ), timer::cm_category );
			attempt.m_result   = result;
			attempt.m_ticks    = ticks;
			attempt.m_practice = practice;

			split_t door{ };
			copy_text( door.m_name, "Door" );
			door.m_ticks = 300;
			store.record_attempt( attempt, split_count ? &door : nullptr, split_count );
		}

		// the writes land on the worker; reopening waits for them.
		bool reopen( Store& store, const TempFolder& folder ) {
			store.close( );

			return store.open( folder.path( ) );
		}

		// the store's history and PB: practice and reset attempts make no bars.
		bool test_graph_from_store( ) {
			TempFolder folder{ "attempts" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			// three finished runs among a practice finish and a reset.
			record_attempt( store, attempt_result_t::finished, 700, false );
			record_attempt( store, attempt_result_t::finished, 400, true );
			record_attempt( store, attempt_result_t::reset, 100, false );
			record_attempt( store, attempt_result_t::finished, 600, false );
			record_attempt( store, attempt_result_t::finished, 900, false );

			if( !reopen( store, folder ) )
				return false;

			// the graph shows the three, and another chamber has none.
			attempts::history_graph_t graph;

			return attempts::chamber_graph( store, "sp_a1_intro3", timer::cm_category, graph ) && graph.m_count == 3 &&
			       graph.m_bars[ 0 ].m_ticks == 700 && graph.m_bars[ 1 ].m_pb && graph.m_bars[ 1 ].m_ticks == 600 &&
			       graph.m_bars[ 2 ].m_height == 1.0f && graph.m_median_ticks == 700 &&
			       !attempts::chamber_graph( store, "sp_a1_intro4", timer::cm_category, graph );
		}

		// counts, finish rate, best and median, and resets per segment.
		bool test_counts( ) {
			attempts::chamber_session_t chamber;

			// nothing counted yet.
			const bool none = attempts::finish_rate( chamber.m_counts ) == 0 &&
			                  attempts::median_ticks( chamber ) == no_time && chamber.m_best_ticks == no_time;

			if( !none )
				return false;

			// four resets, one past the last segment, and two finishes.
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 0 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 2 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 2 );
			attempts::count_attempt( chamber, attempt_result_t::reset, 250, 500 );
			attempts::count_attempt( chamber, attempt_result_t::finished, 600, 3 );
			attempts::count_attempt( chamber, attempt_result_t::finished, 501, 3 );
			const bool counted = chamber.m_counts.m_attempts == 6 && chamber.m_counts.m_finished == 2 &&
			                     chamber.m_counts.m_resets[ 0 ] == 1 && chamber.m_counts.m_resets[ 2 ] == 2 &&
			                     chamber.m_counts.m_resets[ attempts::reset_segment_count - 1 ] == 1 &&
			                     attempts::finish_rate( chamber.m_counts ) == 33 && chamber.m_best_ticks == 501 &&
			                     attempts::median_ticks( chamber ) == 551;

			if( !counted )
				return false;

			// the median keeps the newest times; the best keeps all.
			attempts::chamber_session_t long_session;

			for( std::int32_t index = 0; index < 70; ++index )
				attempts::count_attempt( long_session, attempt_result_t::finished, index < 6 ? 10 : 1000 + index, 0 );

			return long_session.m_timed == 70 && long_session.m_best_ticks == 10 &&
			       attempts::median_ticks( long_session ) == 1038 &&
			       attempts::finish_rate( long_session.m_counts ) == 100;
		}

		// a timer and the session stats on the same events, as in the client:
		// the stats installed first.
		struct rig_t {
			Events                 m_events;
			attempts::SessionStats m_stats;
			timer::Timer           m_timer;
			game_state_t           m_state{ };

			bool install( ) {
				m_state.m_interval_per_tick = default_interval_per_tick;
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

			void stop( std::int32_t tick, std::int32_t ticks, bool finished ) {
				m_events.dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
			}

			// a level restart as the bridge reports it (restart_level, or
			// mp_restart_level for both coop players): the game's timer stops
			// unfinished at the shutdown, the level ends, the same map comes
			// back and the timer counts from zero again.
			void restart_level( const char* map, std::int32_t tick, std::int32_t ticks ) {
				stop( tick, ticks, false );
				m_events.dispatch( level_end_event_t{ map, tick } );
				load( map );
				restart( );
				m_events.dispatch( level_start_event_t{ map, tick + 30 } );
			}

			// both robots (re)spawning: each player's own event.
			void spawn_both( std::int32_t tick ) {
				m_events.dispatch( player_spawn_event_t{ 0, tick } );
				m_events.dispatch( player_spawn_event_t{ 1, tick } );
			}

			std::uint32_t attempts( ) const {
				return m_stats.session( false ).m_attempts;
			}

			std::uint32_t resets( ) const {
				const attempts::attempt_counts_t& counts = m_stats.session( false );
				return counts.m_attempts - counts.m_finished;
			}
		};

		// five attempts in run mode: a reset in the second segment, an unfinished stop in the first, leaving the level
		// and two finishes.
		bool session_counts_attempts( rig_t& rig ) {
			// a reset after a split.
			rig.start( 100 );
			rig.m_timer.split( "a", 200 );
			rig.restart( );

			// an unfinished stop.
			rig.start( 300 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 350, 50, false } );

			// a start without a stop is the same attempt counted from zero again (no reset), then the level is left.
			rig.start( 400 );
			rig.start( 500 );
			rig.m_timer.split( "a", 550 );
			rig.m_timer.split( "b", 600 );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 650 } );

			// two finishes.
			rig.start( 700 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1300, 600, true } );
			rig.start( 1400 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1900, 500, true } );

			const attempts::chamber_session_t* run     = rig.m_stats.chamber( "sp_a1_intro3", false );
			const attempts::attempt_counts_t&  session = rig.m_stats.session( false );

			return run && run->m_counts.m_attempts == 5 && run->m_counts.m_finished == 2 &&
			       run->m_counts.m_resets[ 0 ] == 1 && run->m_counts.m_resets[ 1 ] == 1 &&
			       run->m_counts.m_resets[ 2 ] == 1 && run->m_best_ticks == 500 &&
			       attempts::median_ticks( *run ) == 550 && session.m_attempts == 5 && session.m_finished == 2 &&
			       rig.m_stats.revision( ) == 5;
		}

		// an attempt that touches practice mode counts apart, even after it switches back; the next one starts in run
		// mode again.
		bool session_counts_practice_apart( rig_t& rig ) {
			rig.start( 2000 );
			rig.mode( run_mode_t::practice, run_mode_t::run );
			rig.mode( run_mode_t::run, run_mode_t::practice );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2100, 100, true } );

			rig.start( 2200 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2600, 400, true } );

			const attempts::chamber_session_t* run      = rig.m_stats.chamber( "sp_a1_intro3", false );
			const attempts::chamber_session_t* practice = rig.m_stats.chamber( "sp_a1_intro3", true );

			return run && practice && practice->m_counts.m_attempts == 1 && practice->m_best_ticks == 100 &&
			       rig.m_stats.session( true ).m_finished == 1 && run->m_counts.m_attempts == 6 &&
			       run->m_best_ticks == 400;
		}

		bool test_session( ) {
			rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.load( "sp_a1_intro3" );

			if( !session_counts_attempts( rig ) || !session_counts_practice_apart( rig ) )
				return false;

			// a map outside the challenge mode list counts for the session only.
			const attempts::attempt_counts_t& session = rig.m_stats.session( false );
			rig.load( "workshop_map" );
			rig.start( 3000 );
			rig.restart( );

			if( rig.m_stats.chamber( "workshop_map", false ) || session.m_attempts != 7 || session.m_resets[ 0 ] != 2 )
				return false;

			// with the timer off nothing starts, so nothing is counted.
			rig.m_timer.set_enabled( false );
			rig.start( 4000 );
			rig.restart( );

			return session.m_attempts == 7 && rig.m_stats.revision( ) == 8;
		}

		// single player: a restart, a death's reload and a chamber
		// left for another each end the attempt once; the reload's own
		// restart and the next map's load add nothing.
		bool test_reset_once_single_player( ) {
			rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// a restart.
			rig.start( 100 );
			rig.restart_level( "sp_a1_intro3", 400, 300 );

			if( rig.attempts( ) != 1 || rig.resets( ) != 1 || rig.m_stats.revision( ) != 1 )
				return false;

			// a death's reload.
			rig.start( 500 );
			rig.restart_level( "sp_a1_intro3", 700, 200 );
			rig.spawn_both( 730 );

			if( rig.attempts( ) != 2 || rig.resets( ) != 2 )
				return false;

			// a chamber left for another.
			rig.start( 800 );
			rig.stop( 900, 100, false );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 900 } );
			rig.load( "sp_a1_intro4" );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro4", 930 } );

			if( rig.attempts( ) != 3 || rig.resets( ) != 3 || rig.m_stats.revision( ) != 3 )
				return false;

			// a finish, then the next map: one finished attempt.
			rig.start( 1000 );
			rig.stop( 1500, 500, true );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro4", 1600 } );
			rig.load( "sp_a2_intro" );

			return rig.attempts( ) == 4 && rig.resets( ) == 3 && rig.m_stats.session( false ).m_finished == 1;
		}

		// a coop host, and Solo Co-op (one client driving both robots in a
		// splitscreen game, the host of its own): the game's timer is player
		// 0's, so a restart of both players is one reset, and a robot's death
		// and respawn (either one's) or the level's transition is none.
		bool reset_once_coop( bool splitscreen ) {
			rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_state.m_coop_role   = coop_role_t::host;
			rig.m_state.m_splitscreen = splitscreen;
			rig.load( "mp_coop_doors" );

			// the game counts the attempt from zero again at the players'
			// full update, a few ticks in (seen in Solo Co-op): no reset.
			rig.start( 100 );
			rig.start( 114 );
			rig.spawn_both( 150 );
			rig.m_events.dispatch( player_spawn_event_t{ 1, 300 } );  // the partner died and respawned
			rig.m_events.dispatch( player_spawn_event_t{ 0, 320 } );  // and the host

			if( rig.attempts( ) != 0 || rig.m_timer.state( ) != timer::timer_state_t::running )
				return false;

			// three restarts in a row, each with both robots spawning again.
			for( std::int32_t attempt = 0; attempt < 3; ++attempt ) {
				const std::int32_t at = 400 + attempt * 1000;

				if( attempt > 0 ) {
					rig.start( at - 300 );
					rig.start( at - 286 );
				}

				rig.restart_level( "mp_coop_doors", at, 300 );
				rig.spawn_both( at + 30 );
			}

			if( rig.attempts( ) != 3 || rig.resets( ) != 3 )
				return false;

			// a finish, the level's transition and the next map.
			rig.start( 4000 );
			rig.stop( 4400, 400, true );
			rig.m_events.dispatch( coop_level_transition_event_t{ "mp_coop_doors", 4450 } );
			rig.m_events.dispatch( level_end_event_t{ "mp_coop_doors", 4500 } );
			rig.load( "mp_coop_race_2" );

			return rig.attempts( ) == 4 && rig.resets( ) == 3 && rig.m_stats.revision( ) == 4;
		}

		bool test_reset_once_coop_host( ) {
			return reset_once_coop( false );
		}

		bool test_reset_once_solo_coop( ) {
			return reset_once_coop( true );
		}

		// a coop guest whose timer follows the host's attempt over the coop
		// link: its own game events and the host's both reach it, and each
		// attempt still counts once.
		bool test_reset_once_coop_guest( ) {
			rig_t rig;

			if( !rig.install( ) )
				return false;

			rig.m_state.m_coop_role = coop_role_t::guest;
			rig.load( "mp_coop_doors" );

			// the host's start comes first; the guest's own start of the same
			// attempt a snapshot later is no reset. the host's reset ends it,
			// and the guest's own stop, level end and reload then add nothing.
			if( !rig.m_timer.follow_start( 100 ) )
				return false;

			rig.start( 103 );

			if( rig.attempts( ) != 0 || rig.m_timer.state( ) != timer::timer_state_t::running )
				return false;

			rig.m_timer.follow_stop( 300, false );
			rig.restart_level( "mp_coop_doors", 400, 297 );

			if( rig.attempts( ) != 1 || rig.resets( ) != 1 )
				return false;

			// the guest's own start first, then the host's: one attempt. the
			// guest's finish waits for the host's stop; a restart before it
			// comes ends the attempt finished, once, and the late stop adds nothing.
			rig.start( 500 );
			rig.m_timer.follow_start( 498 );
			rig.stop( 900, 402, true );
			rig.restart_level( "mp_coop_doors", 950, 402 );
			const bool late = !rig.m_timer.follow_stop( 400, true );

			if( rig.attempts( ) != 2 || rig.resets( ) != 1 || rig.m_stats.session( false ).m_finished != 1 || !late )
				return false;

			// the host's next attempt while the last one still runs here ends
			// that one as a reset, once.
			rig.start( 1000 );
			rig.m_timer.follow_start( 1000 );
			rig.m_timer.follow_start( 1200 );
			rig.start( 1201 );

			return rig.attempts( ) == 3 && rig.resets( ) == 2 &&
			       rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_stats.revision( ) == 3;
		}

		// no install without its sources, and no counting after remove.
		bool test_session_lifecycle( ) {
			Events                 events;
			timer::Timer           timer;
			attempts::SessionStats stats;

			// a source missing: no install.
			if( stats.install( { nullptr, &timer } ) || stats.install( { &events, nullptr } ) ||
			    stats.chamber( "sp_a1_intro3", false ) )
				return false;

			if( !stats.install( { &events, &timer } ) || events.listener_count( event_t::timer_reset ) != 1 ||
			    !timer.install( { &events, nullptr, nullptr } ) )
				return false;

			// removed, it no longer listens.
			stats.remove( );
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( cm_timer_start_event_t{ 10 } );
			events.dispatch( restart_event_t{ "sp_a1_intro3", 20 } );

			return events.listener_count( event_t::timer_reset ) == 0 && stats.revision( ) == 0 &&
			       stats.session( false ).m_attempts == 0 && stats.chamber( "sp_a1_intro3", false ) &&
			       stats.chamber( "sp_a1_intro3", false )->m_counts.m_attempts == 0;
		}

		// ---- the stats view --------------------------------------------------

		// a time as every screen shows it.
		std::string shown_time( std::int32_t ticks ) {
			char text[ 16 ]{ };
			display::format_time( ticks, text, sizeof( text ) );

			return text;
		}

		chamber_stats_t chamber_counts( std::uint32_t attempts, std::uint32_t finished, std::int32_t best ) {
			chamber_stats_t chamber{ no_time, attempts, finished, 0, 0, no_time, best, no_time };
			chamber.m_pb_ticks = best;

			return chamber;
		}

		std::string shown_share( std::uint64_t part, std::uint64_t whole ) {
			char text[ 8 ]{ };
			display::format_share( part, whole, text, sizeof( text ) );

			return std::string{ text };
		}

		// the finish rate and the reset shares: whole percent, rounded, and a share that rounds to nothing or
		// everything says it isn't.
		bool test_stats_shares( ) {
			return shown_share( 3, 1000 ) == "<1%" && shown_share( 5, 1000 ) == "1%" && shown_share( 4, 6 ) == "67%" &&
			       shown_share( 999, 1000 ) == ">99%" && shown_share( 1000, 1000 ) == "100%" &&
			       shown_share( 0, 1000 ) == "0%" && shown_share( 0, 0 ) == "0%" && shown_share( 1, 1 ) == "100%";
		}

		// no attempts: counts of 0, every time missing, an empty reset map;
		// without a source there is no reset map at all.
		bool test_stats_none( ) {
			// without a reset source, then with one that has no segments.
			attempts::stats_input_t input{ };
			input.m_chamber = chamber_counts( 0, 0, no_time );
			attempts::stats_view_t unknown;
			attempts::build_stats( input, unknown );

			const std::uint32_t counts[ 1 ]{ };
			input.m_resets         = counts;
			input.m_reset_segments = 0;
			attempts::stats_view_t view;
			attempts::build_stats( input, view );

			// neither has anything to show.
			return !unknown.m_has_reset_map && text_is( view.m_attempts, "0" ) && !view.m_has_attempts &&
			       text_is( view.m_finished, display::missing_text ) && text_is( view.m_rate, display::missing_text ) &&
			       !view.m_has_median && text_is( view.m_median, display::missing_text ) &&
			       text_is( view.m_median_note, "" ) && !view.m_has_best &&
			       text_is( view.m_best, display::missing_text ) && !view.m_has_reset_map && view.m_resets == 0 &&
			       view.m_reset_row_count == 0 && text_is( view.m_reset_note, "" );
		}

		// one attempt: a finish, then a reset in a chamber without splits,
		// which is one segment and has no reset map.
		bool test_stats_one( ) {
			// one finished run.
			const std::int32_t      history[]{ 600 };
			attempts::stats_input_t input{ };
			input.m_chamber       = chamber_counts( 1, 1, 600 );
			input.m_history       = history;
			input.m_history_count = 1;
			attempts::stats_view_t finished;
			attempts::build_stats( input, finished );
			const bool one_finish = text_is( finished.m_attempts, "1" ) && text_is( finished.m_finished, "1 / 1" ) &&
			                        text_is( finished.m_rate, "100%" ) && finished.m_has_median &&
			                        text_is( finished.m_median, shown_time( 600 ).c_str( ) ) &&
			                        text_is( finished.m_median_note, "Median of 1 finished run" ) &&
			                        text_is( finished.m_best, shown_time( 600 ).c_str( ) ) && !finished.m_has_reset_map;

			// one reset, in one segment.
			const std::uint32_t counts[]{ 1 };
			input                  = { };
			input.m_chamber        = chamber_counts( 1, 0, no_time );
			input.m_resets         = counts;
			input.m_reset_segments = 1;
			attempts::stats_view_t reset;
			attempts::build_stats( input, reset );
			const bool one_segment = text_is( reset.m_finished, "0 / 1" ) && text_is( reset.m_rate, "0%" ) &&
			                         !reset.m_has_median && text_is( reset.m_median_note, "No finished runs yet" ) &&
			                         !reset.m_has_reset_map && reset.m_reset_row_count == 0;

			// with a split, the same reset is broken down by segment.
			split_t door{ };
			copy_text( door.m_name, "Door" );
			input.m_splits      = &door;
			input.m_split_count = 1;
			attempts::stats_view_t split;
			attempts::build_stats( input, split );
			const attempts::reset_map_row_t& row = split.m_reset_rows[ 0 ];

			return one_finish && one_segment && split.m_has_reset_map && split.m_resets == 1 &&
			       split.m_reset_row_count == 1 && text_is( row.m_name, "Door" ) && text_is( row.m_count, "1" ) &&
			       text_is( row.m_share, "100%" ) && row.m_width == 100 && row.m_most &&
			       text_is( split.m_reset_note, "Most resets: Door \xC2\xB7 100%" );
		}

		// the reset map of the 1000 attempts: the rows with a reset, the most first named in the note.
		bool many_reset_map( const attempts::stats_view_t& view ) {
			const auto& rows = view.m_reset_rows;

			return view.m_resets == 997 && view.m_reset_row_count == 4 && text_is( rows[ 0 ].m_name, "Door" ) &&
			       text_is( rows[ 0 ].m_count, "400" ) && text_is( rows[ 0 ].m_share, "40%" ) &&
			       rows[ 0 ].m_width == 100 && rows[ 0 ].m_most && text_is( rows[ 1 ].m_name, "Fling" ) &&
			       text_is( rows[ 1 ].m_share, "35%" ) && rows[ 1 ].m_width == 87 && !rows[ 1 ].m_most &&
			       text_is( rows[ 2 ].m_name, "Exit" ) && text_is( rows[ 2 ].m_share, "25%" ) &&
			       text_is( rows[ 3 ].m_name, "End" ) && text_is( rows[ 3 ].m_count, "1" ) &&
			       text_is( rows[ 3 ].m_share, "<1%" ) && rows[ 3 ].m_width == 2 &&
			       text_is( view.m_reset_note, "Most resets: Door \xC2\xB7 40%" );
		}

		// segments past the last kept one count in it.
		bool far_segments_fold( const split_t* splits ) {
			std::uint32_t far[ attempts::reset_segment_count + 2 ]{ };
			far[ attempts::reset_segment_count - 1 ] = 1;
			far[ attempts::reset_segment_count + 1 ] = 2;

			attempts::stats_input_t input{ };
			input.m_chamber        = chamber_counts( 3, 0, no_time );
			input.m_resets         = far;
			input.m_reset_segments = attempts::reset_segment_count + 2;
			input.m_splits         = splits;
			input.m_split_count    = 4;
			attempts::stats_view_t folded;
			attempts::build_stats( input, folded );

			return folded.m_resets == 3 && folded.m_reset_row_count == 1 &&
			       text_is( folded.m_reset_rows[ 0 ].m_count, "3" );
		}

		// 1000 attempts over named splits: shares round to the nearest, a sliver still shows, segments without a reset
		// are left out, and a count past the last kept segment lands in it.
		bool test_stats_many( ) {
			split_t splits[ 4 ]{ };
			copy_text( splits[ 0 ].m_name, "Door" );
			copy_text( splits[ 1 ].m_name, "Button" );
			copy_text( splits[ 2 ].m_name, "Fling" );
			copy_text( splits[ 3 ].m_name, "Exit" );

			const std::uint32_t counts[]{ 400, 0, 350, 246, 1 };
			std::int32_t        history[ max_store_history ]{ };

			for( std::size_t index = 0; index < max_store_history; ++index )
				history[ index ] = 1000 + static_cast< std::int32_t >( index );

			attempts::stats_input_t input{ };
			input.m_chamber        = chamber_counts( 1000, 3, 990 );
			input.m_history        = history;
			input.m_history_count  = max_store_history;
			input.m_resets         = counts;
			input.m_reset_segments = 5;
			input.m_splits         = splits;
			input.m_split_count    = 4;
			attempts::stats_view_t view;
			attempts::build_stats( input, view );

			// the numbers above the map.
			const bool numbers = text_is( view.m_attempts, "1000" ) && text_is( view.m_finished, "3 / 1000" ) &&
			                     text_is( view.m_rate, "<1%" ) &&
			                     text_is( view.m_median, shown_time( 1032 ).c_str( ) ) &&
			                     text_is( view.m_median_note, "Median of the last 64 finished runs" ) &&
			                     text_is( view.m_best, shown_time( 990 ).c_str( ) );

			return numbers && many_reset_map( view ) && far_segments_fold( splits );
		}

		// the numbers match a seeded store: practice counts as an attempt but has no time, resets have none either, and
		// the PB's splits name the reset map's segments.
		bool test_stats_from_store( ) {
			TempFolder folder{ "attempt_stats" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			// six attempts, the last argument being how many splits each got.
			record_attempt( store, attempt_result_t::finished, 700, false, 1 );
			record_attempt( store, attempt_result_t::finished, 400, true, 1 );
			record_attempt( store, attempt_result_t::reset, 100, false, 0 );
			record_attempt( store, attempt_result_t::finished, 600, false, 1 );
			record_attempt( store, attempt_result_t::reset, 350, false, 1 );
			record_attempt( store, attempt_result_t::finished, 900, false, 1 );

			if( !reopen( store, folder ) )
				return false;

			// one reset before the door, one after it.
			attempts::stats_view_t view;
			attempts::read_stats( &store, "sp_a1_intro3", timer::cm_category, view );

			const bool chamber = text_is( view.m_attempts, "6" ) && text_is( view.m_finished, "4 / 6" ) &&
			                     text_is( view.m_rate, "67%" ) &&
			                     text_is( view.m_median, shown_time( 700 ).c_str( ) ) &&
			                     text_is( view.m_median_note, "Median of 3 finished runs" ) &&
			                     text_is( view.m_best, shown_time( 600 ).c_str( ) ) && view.m_reset_row_count == 2 &&
			                     text_is( view.m_reset_rows[ 0 ].m_name, "Door" ) &&
			                     text_is( view.m_reset_rows[ 1 ].m_name, "End" ) && view.m_reset_rows[ 0 ].m_most &&
			                     text_is( view.m_reset_rows[ 1 ].m_share, "50%" );

			// a chamber never played, and no store at all.
			attempts::stats_view_t unplayed;
			attempts::read_stats( &store, "sp_a1_intro4", timer::cm_category, unplayed );
			attempts::stats_view_t closed;
			attempts::read_stats( nullptr, "sp_a1_intro3", timer::cm_category, closed );

			return chamber && text_is( unplayed.m_attempts, "0" ) && !unplayed.m_has_best && unplayed.m_resets == 0 &&
			       unplayed.m_reset_row_count == 0 && text_is( closed.m_attempts, "0" ) && !closed.m_has_reset_map;
		}

		// Best time counts imported finished runs: an imported PB
		// or a faster kept finish beats the local PB, a board time doesn't.
		bool test_stats_imported_best( ) {
			// a local PB of 900, an imported one of 650 and kept runs of 800 and 700.
			const std::int32_t      history[]{ 800, 700 };
			attempts::stats_input_t input{ };
			input.m_chamber            = chamber_counts( 3, 2, 900 );
			input.m_chamber.m_pb_ticks = 650;
			input.m_history            = history;
			input.m_history_count      = 2;
			attempts::stats_view_t imported;
			attempts::build_stats( input, imported );

			// the same time from the board.
			input.m_chamber.m_board_pb_ticks = 650;
			attempts::stats_view_t board;
			attempts::build_stats( input, board );

			// no PB at all.
			input.m_chamber = chamber_counts( 3, 2, no_time );
			attempts::stats_view_t kept;
			attempts::build_stats( input, kept );

			return text_is( imported.m_best, shown_time( 650 ).c_str( ) ) &&
			       text_is( board.m_best, shown_time( 700 ).c_str( ) ) && kept.m_has_best &&
			       text_is( kept.m_best, shown_time( 700 ).c_str( ) );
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
		    { "attempts reset once single player", test_reset_once_single_player },
		    { "attempts reset once coop host", test_reset_once_coop_host },
		    { "attempts reset once coop guest", test_reset_once_coop_guest },
		    { "attempts reset once solo coop", test_reset_once_solo_coop },
		    { "attempts stats shares", test_stats_shares },
		    { "attempts stats none", test_stats_none },
		    { "attempts stats one", test_stats_one },
		    { "attempts stats many", test_stats_many },
		    { "attempts stats imported best", test_stats_imported_best },
		    { "attempts stats from store", test_stats_from_store },
		};
	}

	// attempts tests go here, in this file only.
	test_table_t attempts_tests( ) noexcept {
		return make_table( tests );
	}
}
