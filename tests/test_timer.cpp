#include "bridge/bridge_logic.h"
#include "checkpoints.h"
#include "events.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"
#include "triggers/triggers.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace p2sr::tests {
	namespace {
		namespace fs = std::filesystem;

		bool formats( std::size_t ( *format )( std::int32_t, char*, std::size_t, float ), std::int32_t ticks,
		              const char* expected ) {
			char text[ 32 ]{ };
			return format( ticks, text, sizeof( text ), default_interval_per_tick ) == std::strlen( expected ) &&
			       std::strcmp( text, expected ) == 0;
		}

		bool formats_delta( std::int32_t current, std::int32_t reference, const char* expected ) {
			std::int64_t centiseconds{ };
			char         text[ 32 ]{ };

			return timer::delta_centiseconds( current, reference, centiseconds ) &&
			       timer::format_delta_centiseconds( centiseconds, text, sizeof( text ) ) == std::strlen( expected ) &&
			       std::strcmp( text, expected ) == 0;
		}

		// times truncate to hundredths like the game; deltas are the difference
		// of the times as shown.
		bool test_format( ) {
			// a buffer too small gets nothing.
			char small[ 4 ]{ 'x', 'x', 'x', 'x' };
			if( !( timer::format_time( 5708, small, sizeof( small ) ) == 0 && small[ 0 ] == '\0' ) )
				return false;

			// times, then deltas of two times or of ticks.
			std::int64_t unused{ };
			return formats( timer::format_time, 565, "9.41" ) && formats( timer::format_time, 5708, "1:35.13" ) &&
			       formats( timer::format_time, 223407, "1:02:03.45" ) && formats( timer::format_time, 0, "0.00" ) &&
			       formats( timer::format_time, 3600, "1:00.00" ) && formats( timer::format_time, -60, "-1.00" ) &&
			       formats( timer::format_time, 1, "0.01" ) && formats( timer::format_time, -2, "-0.03" ) &&
			       formats( timer::format_time, no_time, "-" ) && formats_delta( 565, 530, "+0.58" ) &&
			       formats_delta( 557, 565, "-0.13" ) && formats_delta( 565, 565, "0.00" ) &&
			       formats_delta( 6000, 2400, "+1:00.00" ) && formats( timer::format_delta, -3, "-0.05" ) &&
			       formats( timer::format_delta, -4, "-0.06" ) && formats( timer::format_delta, 0, "0.00" ) &&
			       formats( timer::format_delta, no_time, "-" ) && !timer::delta_centiseconds( 565, no_time, unused );
		}

		// the game's value for every tick count: the whole ticks times the
		// interval times 100, truncated. the float interval 1/60 sits just off
		// 1/60, and an exact multiple must not lose a cent to it.
		bool test_ticks_to_centiseconds( ) {
			// the interval as the engine hands it over, a float worked out at run time.
			volatile float ticks_per_second = 60.0f;
			const float    interval         = 1.0f / ticks_per_second;

			for( std::int64_t ticks = 0; ticks <= 1000000; ++ticks ) {
				const std::int64_t expected = ticks * 100 / 60;
				if( ticks_to_centiseconds( ticks, interval ) != expected ||
				    ticks_to_centiseconds( ticks, default_interval_per_tick ) != expected ||
				    ticks_to_centiseconds( -ticks, interval ) != -expected )
					return false;
			}

			return ticks_to_centiseconds( 1, interval ) == 1 && ticks_to_centiseconds( 2, interval ) == 3 &&
			       ticks_to_centiseconds( 3, interval ) == 5 && ticks_to_centiseconds( 120, 1.0f / 30.0f ) == 400 &&
			       ticks_to_centiseconds( 1, 1.0f / 30.0f ) == 3 && ticks_to_centiseconds( 100, 0.0f ) == 0 &&
			       ticks_to_centiseconds( 2, 0.0125f ) == 2;
		}

		bool test_comparisons( ) {
			const split_t splits[]{ { "a", 300 }, { "b", 600 }, { "c", no_time } };

			return timer::segment_ticks( splits, 3, 0 ) == 300 && timer::segment_ticks( splits, 3, 1 ) == 300 &&
			       timer::segment_ticks( splits, 3, 2 ) == no_time && timer::segment_ticks( splits, 3, 3 ) == no_time &&
			       timer::find_split( splits, 3, "b" ) == &splits[ 1 ] &&
			       timer::find_split( splits, 3, "z" ) == nullptr && timer::find_split( splits, 3, "" ) == nullptr &&
			       timer::delta( 300, 280 ) == 20 && timer::delta( 300, no_time ) == no_time &&
			       timer::is_gold( 270, 280 ) && !timer::is_gold( 280, 280 ) && timer::is_gold( 500, no_time ) &&
			       !timer::is_gold( no_time, 280 );
		}

		// the sum of best needs a gold for every split of the route:
		// none, one or two of three leave it unknown, and the best segments
		// comparison's final with it.
		bool test_route_sum( ) {
			// three splits of a route; the golds also hold an old name.
			const split_t route[]{ { "a", no_time }, { "b", no_time }, { "c", no_time } };
			const split_t golds[]{ { "a", 280 }, { "b", 290 }, { "c", 310 }, { "old name", 5 } };
			if( !( timer::sum_of_best( route, 0, golds, 4 ) == no_time &&
			       timer::sum_of_best( nullptr, 0, golds, 4 ) == no_time ) )
				return false;

			// a route with a gold missing has no sum.
			for( std::size_t known = 0; known < 3; ++known ) {
				if( !( timer::sum_of_best( route, 3, golds, known ) == no_time ) )
					return false;
			}

			// best segments: unknown with two golds, known with all.
			split_t                          splits[ 4 ]{ };
			std::int32_t                     final_ticks{ };
			const timer::comparison_source_t two{ nullptr, 0, no_time, golds, 2, no_time, nullptr, 0, route, 3 };
			if( !( timer::build_comparison( timer::comparison_t::best_segments, two, splits, 4, final_ticks ) == 3 &&
			       final_ticks == no_time && splits[ 1 ].m_ticks == 570 && splits[ 2 ].m_ticks == no_time ) )
				return false;

			const timer::comparison_source_t all{ nullptr, 0, no_time, golds, 4, no_time, nullptr, 0, route, 3 };
			if( !( timer::build_comparison( timer::comparison_t::best_segments, all, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 880 && splits[ 2 ].m_ticks == 880 ) )
				return false;

			return timer::sum_of_best( route, 3, golds, 4 ) == 880;
		}

		// the sum of best with an attempt's new golds, with and
		// without history.
		bool test_golds_sum( ) {
			const split_t pb[]{ { "a", 300 }, { "b", 650 }, { "c", no_time } };
			const split_t golds[]{ { "a", 280 }, { "b", 300 } };

			// an attempt: a 290 (not a gold), b 290 (a gold), c 400 (no gold yet).
			timer::live_split_t live[ 3 ]{ { { "a", 290 }, 290, no_time, 280, false },
			                               { { "b", 580 }, 290, no_time, 300, true },
			                               { { "c", 980 }, 400, no_time, no_time, true } };
			if( !( timer::sum_of_best( pb, 2, golds, 2, live, 0 ) == 580 &&
			       timer::sum_of_best( pb, 2, golds, 2, live, 2 ) == 570 &&
			       timer::sum_of_best( pb, 3, golds, 2, live, 2 ) == no_time &&
			       timer::sum_of_best( pb, 3, golds, 2, live, 3 ) == 970 ) )
				return false;

			// no history: the finished first attempt's segments are the sum of
			// best, and there is no gold before them.
			timer::live_split_t first[ 2 ]{ { { "a", 300 }, 300, no_time, no_time, true },
			                                { { "b", 650 }, 350, no_time, no_time, true } };
			return timer::finished_sum_of_best( nullptr, 0, first, 2 ) == 650 &&
			       timer::finished_sum_of_best( nullptr, 0, first, 0 ) == no_time &&
			       timer::finished_sum_of_best( nullptr, 0, nullptr, 0 ) == no_time && first[ 0 ].m_gold == no_time;
		}

		// hands a canned run's splits to the timer, as many as it has room for.
		void give_splits( timer::board_run_t& run, const split_t* splits, std::size_t count ) {
			run.m_split_count = run.m_split_capacity < count ? run.m_split_capacity : count;

			for( std::size_t index = 0; index < run.m_split_count; ++index )
				run.m_splits[ index ] = splits[ index ];
		}

		// drives a Timer with synthetic engine events the way the engine bridge will.
		struct rig_t {
			Events        m_events;
			Store         m_store;
			timer::Timer  m_timer;
			game_state_t  m_state{ };
			std::uint64_t m_frame{ };
			std::uint32_t m_not_legal{ };  // run mode's reasons right now

			static std::int64_t fixed_clock( ) {
				return 1700000000;
			}

			static std::uint32_t read_not_legal( void* context ) {
				return static_cast< rig_t* >( context )->m_not_legal;
			}

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				timer::timer_sources_t sources{ &m_events, &m_store, &fixed_clock };
				sources.m_not_legal = read_not_legal;
				sources.m_context   = this;

				return m_store.open( folder ) && m_timer.install( sources );
			}

			void load( const char* map ) {
				const std::size_t length = std::strlen( map ) < sizeof( m_state.m_map ) ? std::strlen( map )
				                                                                        : sizeof( m_state.m_map ) - 1;
				std::memcpy( m_state.m_map, map, length );
				m_state.m_map[ length ] = '\0';
				m_events.dispatch( map_loaded_event_t{ map } );
				m_events.dispatch( level_start_event_t{ map, m_state.m_tick } );
			}

			// a frame at this tick; the wall-clock frame time is deliberately
			// nonsense, since the timer must never use it.
			void frame( std::int32_t tick ) {
				m_state.m_tick = tick;
				m_events.dispatch( frame_event_t{ ++m_frame, 123.0f, &m_state } );
			}

			void start( std::int32_t tick ) {
				frame( tick );
				m_events.dispatch( cm_timer_start_event_t{ tick } );
			}

			void stop( std::int32_t tick, std::int32_t ticks, bool finished ) {
				frame( tick );
				m_events.dispatch( cm_timer_stop_event_t{ tick, ticks, finished } );
			}

			// the store's writes land on its worker; reopening waits for them.
			bool flush( const char* folder ) {
				m_store.close( );
				return m_store.open( folder );
			}
		};

		bool test_timer_run( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_column_blocker" );

			// first attempt: two splits, then the chamber is finished.
			rig.start( 1000 );
			rig.frame( 1060 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 60 &&
			       rig.m_timer.pb_ticks( ) == no_time ) )
				return false;

			if( !( rig.m_timer.split( "a", 1300 ) && rig.m_timer.split( "b", 1600 ) &&
			       rig.m_timer.split_count( ) == 2 && rig.m_timer.splits( )[ 1 ].m_segment == 300 &&
			       rig.m_timer.splits( )[ 0 ].m_new_gold && rig.m_timer.splits( )[ 0 ].m_pb_delta == no_time ) )
				return false;

			rig.stop( 1900, 900, true );

			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 900 &&
			       !rig.m_timer.split( "late", 2000 ) ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// second attempt compares against the PB and golds just written.
			rig.start( 3000 );
			if( !( rig.m_timer.pb_ticks( ) == 900 && rig.m_timer.pb_split_count( ) == 2 &&
			       rig.m_timer.pb_splits( )[ 1 ].m_ticks == 600 && rig.m_timer.split( "a", 3250 ) &&
			       rig.m_timer.splits( )[ 0 ].m_pb_delta == -50 && rig.m_timer.splits( )[ 0 ].m_gold == 300 &&
			       rig.m_timer.splits( )[ 0 ].m_new_gold && rig.m_timer.split( "b", 3600 ) &&
			       rig.m_timer.splits( )[ 1 ].m_pb_delta == 0 && rig.m_timer.splits( )[ 1 ].m_segment == 350 &&
			       !rig.m_timer.splits( )[ 1 ].m_new_gold && rig.m_timer.chamber_sum_of_best( ) == 850 ) )
				return false;

			// a restart ends it as a reset.
			rig.frame( 3700 );
			rig.m_events.dispatch( restart_event_t{ "sp_a2_column_blocker", 3700 } );

			if( !( rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0 ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// both attempts are in the store; the reset still left a gold for a.
			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a2_column_blocker", timer::cm_category, golds,
			                                                        max_store_splits );

			return rig.m_store.chamber( "sp_a2_column_blocker", timer::cm_category, stats ) && stats.m_attempts == 2 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 900 && gold_count == 3 &&
			       timer::find_split( golds, gold_count, "a" )->m_ticks == 250 &&
			       timer::find_split( golds, gold_count, "b" )->m_ticks == 300;
		}

		// no history: no sum of best until the finish, whose splits are it.
		bool sums_first_attempt( rig_t& rig, const char* folder ) {
			// no sum and no golds yet.
			rig.start( 1000 );
			if( !( rig.m_timer.chamber_sum_of_best( ) == no_time && rig.m_timer.gold_count( ) == 0 ) )
				return false;

			rig.m_timer.split( "a", 1300 );
			rig.m_timer.split( "b", 1650 );
			const timer::live_split_t* splits = rig.m_timer.splits( );
			if( !( rig.m_timer.chamber_sum_of_best( ) == no_time && splits[ 1 ].m_new_gold &&
			       splits[ 1 ].m_gold == no_time ) )
				return false;

			// the finish makes the sum.
			rig.stop( 1900, 900, true );

			if( !( rig.m_timer.chamber_sum_of_best( ) == 900 ) )
				return false;

			return rig.flush( folder );
		}

		// cheats on: a faster a is marked, but sets no gold.
		bool marks_cheated_split( rig_t& rig, const char* folder ) {
			const timer::live_split_t* splits = rig.m_timer.splits( );

			// a faster a with cheats on.
			rig.m_not_legal = 1;
			rig.start( 3000 );
			rig.m_timer.split( "a", 3200 );
			if( !( rig.m_timer.gold_count( ) == 2 && splits[ 0 ].m_new_gold &&
			       rig.m_timer.chamber_sum_of_best( ) == 900 ) )
				return false;

			rig.stop( 3900, 900, true );
			rig.m_not_legal = 0;

			return rig.flush( folder );
		}

		// a counts again at 2.50 (a gold against its 3.00), b 4.00 against its gold 3.50, and the
		// sum of best is 8.50, with the 2.50 from b to the finish. the PB's b is its gold.
		bool sets_counting_gold( rig_t& rig, const char* folder ) {
			const timer::live_split_t* splits = rig.m_timer.splits( );

			// the faster a counts now.
			rig.start( 5000 );
			rig.m_timer.split( "a", 5250 );
			rig.m_timer.split( "b", 5650 );
			const split_t* b_gold = timer::find_split( rig.m_timer.golds( ), rig.m_timer.gold_count( ), "b" );
			if( !( splits[ 0 ].m_new_gold && splits[ 0 ].m_segment == 250 && splits[ 0 ].m_gold == 300 &&
			       !splits[ 1 ].m_new_gold && splits[ 1 ].m_segment == 400 && splits[ 1 ].m_gold == 350 &&
			       rig.m_timer.chamber_sum_of_best( ) == 850 && b_gold && b_gold->m_ticks == 350 ) )
				return false;

			rig.stop( 5900, 900, true );

			return rig.flush( folder );
		}

		// the chamber's sum of best and each split's time save live:
		// a first attempt with no history, one that doesn't count (its golds
		// never are), and one that sets a gold, which is stored.
		bool test_timer_sum_of_best( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			if( !( sums_first_attempt( rig, folder.path( ) ) && marks_cheated_split( rig, folder.path( ) ) &&
			       sets_counting_gold( rig, folder.path( ) ) ) )
				return false;

			// the store has the three golds.
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds,
			                                                        max_store_splits );

			return gold_count == 3 && golds[ 0 ].m_ticks == 250 && golds[ 1 ].m_ticks == 350 &&
			       std::strcmp( golds[ 2 ].m_name, "Finish" ) == 0 && golds[ 2 ].m_ticks == 250;
		}

		// unfinished stops, leaving the level and practice mode all end
		// attempts the right way; a start without a stop is the same attempt
		// counted from zero again.
		bool test_timer_endings( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			rig.start( 100 );
			rig.stop( 400, 300, false );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::idle ) )
				return false;

			rig.start( 500 );
			rig.start( 700 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 0 ) )
				return false;

			rig.frame( 750 );
			if( !( rig.m_timer.ticks( ) == 50 ) )
				return false;

			rig.frame( 800 );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 800 } );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::idle ) )
				return false;

			// switching to practice mid-run keeps the run from becoming a PB.
			rig.start( 1000 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.stop( 1100, 100, true );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 100 &&
			       rig.m_timer.practice( ) && !rig.m_timer.counts( ) && !rig.m_timer.saved( ) ) )
				return false;

			// the next run starts clean in run mode and sets the PB.
			rig.start( 2000 );
			rig.stop( 2400, 400, true );

			if( !( rig.m_timer.counts( ) && rig.m_timer.saved( ) ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// the practice attempt was never stored.
			chamber_stats_t stats{ };
			return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_attempts == 3 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 400;
		}

		// the player's board run as the golds' baseline: it fills the
		// missing ones, beats slower ones, and leaves faster ones; a split
		// without a time gives none, nor does the one after it.
		bool test_fold_golds( ) {
			const split_t run[]{ { "a", 300 }, { "b", 550 }, { "c", 900 } };
			const split_t gaps[]{ { "a", 290 }, { "b", no_time }, { "c", 800 }, { "d", 900 } };
			const split_t faster[]{ { "a", 310 }, { "b", 500 }, { "c", 900 } };
			split_t       golds[ 4 ]{ { "b", 200 }, { "a", 320 } };

			std::size_t count = timer::fold_golds( nullptr, 0, golds, 2, 4 );
			if( !( count == 2 && golds[ 1 ].m_ticks == 320 ) )
				return false;

			count = timer::fold_golds( run, 3, golds, count, 4 );
			if( !( count == 3 && golds[ 0 ].m_ticks == 200 && golds[ 1 ].m_ticks == 300 &&
			       std::strcmp( golds[ 2 ].m_name, "c" ) == 0 && golds[ 2 ].m_ticks == 350 ) )
				return false;

			count = timer::fold_golds( gaps, 4, golds, count, 4 );
			if( !( count == 4 && golds[ 1 ].m_ticks == 290 && golds[ 2 ].m_ticks == 350 && golds[ 3 ].m_ticks == 100 ) )
				return false;

			// a new PB's faster segment replaces the old one's.
			count = timer::fold_golds( faster, 3, golds, count, 4 );
			if( !( count == 4 && golds[ 0 ].m_ticks == 190 && golds[ 1 ].m_ticks == 290 ) )
				return false;

			// against a route: a run without "a" has a "b" segment
			// from the start, over a and b both, which is no gold; nor is the
			// way from its last split to the finish while the route goes on.
			const split_t route[]{ { "a", no_time }, { "b", no_time }, { "c", no_time } };
			const split_t skipped[]{ { "b", 100 }, { "c", 150 } };
			split_t       fresh[ 4 ]{ };
			count = timer::fold_golds( skipped, 2, fresh, 0, 4, route, 3 );
			if( !( count == 1 && std::strcmp( fresh[ 0 ].m_name, "c" ) == 0 && fresh[ 0 ].m_ticks == 50 &&
			       timer::fold_golds( skipped, 2, fresh, 0, 4 ) == 2 ) )
				return false;

			if( !( timer::route_segment( route, 3, run, 0 ) && timer::route_segment( route, 3, run, 2 ) &&
			       !timer::route_segment( route, 3, skipped, 0 ) && timer::route_segment( route, 3, skipped, 1 ) &&
			       timer::route_segment( nullptr, 0, skipped, 0 ) ) )
				return false;

			return timer::finish_segment( run, 3, 950, route, 3 ) == 50 &&
			       timer::finish_segment( run, 2, 950, route, 3 ) == no_time &&
			       timer::finish_segment( run, 2, 950 ) == 400;
		}

		struct set_run_t {
			split_t m_splits[ 5 ];
		};

		bool set_board_run( void* context, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			const auto* board = static_cast< set_run_t* >( context );

			if( comparison != timer::comparison_t::personal_best )
				return false;

			run.m_ticks = 1097;
			give_splits( run, board->m_splits, 5 );

			return true;
		}

		// stores a board gold for each split of Lasers, the finish's ("End") among them.
		bool import_set_golds( Store& store, const char* folder ) {
			const split_t segments[]{ { "Ground", 135 },     { "Mid Room", 418 }, { "Stairs", 400 },
			                          { "End Trigger", 54 }, { "Flags", 70 },     { "End", 1 } };

			// a board gold per segment.
			std::vector< board_gold_t > golds;

			for( const split_t& segment : segments ) {
				board_gold_t gold{ };
				copy_text( gold.m_map, "mp_coop_laser_2" );
				gold.m_segment = segment;
				golds.push_back( gold );
			}

			// into the store.
			if( !store.open( folder ) )
				return false;

			store.import_board( timer::cm_category, nullptr, 0, nullptr, 0, golds.data( ), golds.size( ) );
			store.close( );

			return true;
		}

		// the route is the set's, and the sum of best counts every checkpoint of it.
		bool keeps_set_route( timer::Timer& timer ) {
			const split_t* route = timer.route( );
			if( !( timer.pb_from_board( ) && timer.route_count( ) == 5 &&
			       std::strcmp( route[ 0 ].m_name, "Ground" ) == 0 && route[ 0 ].m_ticks == no_time &&
			       std::strcmp( route[ 1 ].m_name, "Mid Room" ) == 0 && route[ 1 ].m_ticks == 562 &&
			       std::strcmp( route[ 4 ].m_name, "Flags" ) == 0 && route[ 4 ].m_ticks == no_time ) )
				return false;

			if( !( timer.chamber_sum_of_best( ) == 1078 ) )
				return false;

			const split_t* mid = timer::find_split( timer.golds( ), timer.gold_count( ), "Mid Room" );

			// Mid Room has no segment of its own (Ground has no time); Stairs is
			// 8 ticks slower than its gold.
			const split_t* stairs      = timer::find_split( route, timer.route_count( ), "Stairs" );
			const split_t* stairs_gold = timer::find_split( timer.golds( ), timer.gold_count( ), "Stairs" );
			if( !( mid && mid->m_ticks == 418 && timer::segment_ticks( route, timer.route_count( ), 1 ) == no_time &&
			       stairs && stairs_gold &&
			       timer::segment_ticks( route, timer.route_count( ), static_cast< std::size_t >( stairs - route ) ) -
			               stairs_gold->m_ticks ==
			           8 ) )
				return false;

			timer.set_comparison( timer::comparison_t::best_segments );
			return timer.compare_split_count( ) == 5 && timer.compare_splits( )[ 0 ].m_ticks == 135 &&
			       timer.compare_ticks( ) == 1078;
		}

		// the PB is a board run read with an older category without Ground. the sum of best still counts every
		// checkpoint of the set at its gold, and the run's segments over two of them are no golds.
		bool test_timer_route_from_set( ) {
			// the shipped split set of Lasers, matched in challenge mode.
			TempFolder              folder{ "timer_route" };
			triggers::trigger_set_t set;
			std::string             error;
			const std::string       text =
			    read_text( fixture_path( "../src/features/triggers/base/mp_coop_laser_2.triggers.json" ) );
			triggers::Matcher matcher;

			if( !triggers::read_set( text.data( ), text.size( ), set, error ) ||
			    !matcher.set( set, true, timer::cm_category ) )
				return false;

			Store store;
			if( !import_set_golds( store, folder.path( ) ) )
				return false;

			// the WR's board segments, matched by name: no Ground, no Flags.
			// the WR's board segments, matched by name: no Ground, no Flags.
			set_run_t              own{ { { "Mid Room Blue", 518 },
			                              { "Mid Room Orange", 562 },
			                              { "Stairs", 970 },
			                              { "End Trigger Blue", 1005 },
			                              { "End Trigger Orange", 1026 } } };
			Events                 events;
			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_board_run = set_board_run;
			sources.m_triggers  = &matcher;
			sources.m_context   = &own;

			// the timer reads the board run as the PB.
			timer::Timer timer;

			if( !store.open( folder.path( ) ) || !timer.install( sources ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_laser_2" } );
			if( !keeps_set_route( timer ) )
				return false;

			timer.remove( );

			return true;
		}

		// an attempt with splits a and b, on disk when it returns.
		bool attempt_stored( rig_t& rig, const char* folder, std::int32_t start, std::int32_t length, bool finished ) {
			rig.start( start );
			rig.m_timer.split( "a", start + length / 3 );
			rig.m_timer.split( "b", start + length / 2 );
			rig.stop( start + length, length, finished );

			return rig.flush( folder );
		}

		// intro 3's PB, attempt count and golds of a and b as stored.
		bool stored_is( rig_t& rig, std::int32_t pb, std::uint32_t attempts, std::int32_t a, std::int32_t b ) {
			chamber_stats_t stats{ };
			split_t         golds[ max_store_splits ]{ };

			return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_pb_ticks == pb &&
			       stats.m_attempts == attempts &&
			       rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds, max_store_splits ) == 3 &&
			       golds[ 0 ].m_ticks == a && golds[ 1 ].m_ticks == b;
		}

		// a practice attempt changes no gold, PB or history, however
		// fast; the same attempt in run mode does.
		bool test_timer_practice_golds( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			// a run sets the PB and golds.
			rig.load( "sp_a1_intro3" );

			if( !( attempt_stored( rig, folder.path( ), 1000, 600, true ) && stored_is( rig, 600, 1, 200, 100 ) ) )
				return false;

			// faster in practice, finished or not: nothing changes.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			if( !( attempt_stored( rig, folder.path( ), 2000, 300, true ) &&
			       attempt_stored( rig, folder.path( ), 3000, 300, false ) && stored_is( rig, 600, 1, 200, 100 ) ) )
				return false;

			// the same in run mode counts.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			return attempt_stored( rig, folder.path( ), 4000, 300, true ) && stored_is( rig, 300, 2, 100, 50 );
		}

		// starts an attempt and takes its splits a and b.
		void take_two_splits( rig_t& rig, std::int32_t start ) {
			rig.start( start );
			rig.m_timer.split( "a", start + 100 );
			rig.m_timer.split( "b", start + 150 );
		}

		bool golds_shown( rig_t& rig ) {
			const timer::live_split_t& a = rig.m_timer.splits( )[ 0 ];

			return rig.m_timer.shows_golds( ) && a.m_gold != no_time && rig.m_timer.chamber_sum_of_best( ) != no_time;
		}

		bool golds_hidden( rig_t& rig ) {
			const timer::live_split_t& a = rig.m_timer.splits( )[ 0 ];

			return !rig.m_timer.shows_golds( ) && !a.m_new_gold && a.m_gold == no_time &&
			       rig.m_timer.chamber_sum_of_best( ) == no_time;
		}

		void change_mode( rig_t& rig, run_mode_t mode ) {
			const run_mode_t from = mode == run_mode_t::run ? run_mode_t::practice : run_mode_t::run;
			rig.m_events.dispatch( mode_changed_event_t{ mode, from } );
		}

		// practice hides the golds until the next attempt, and saves none.
		bool hides_practice_golds( rig_t& rig, const char* folder ) {
			// running.
			change_mode( rig, run_mode_t::practice );
			take_two_splits( rig, 2000 );
			if( !( golds_hidden( rig ) ) )
				return false;

			// finished, still in practice.
			rig.stop( 2300, 300, true );
			if( !rig.flush( folder ) )
				return false;

			if( !( golds_hidden( rig ) ) )
				return false;

			// back in run mode.
			change_mode( rig, run_mode_t::run );
			return golds_hidden( rig );
		}

		// the mode an attempt started in holds until the next one.
		bool keeps_starting_mode( rig_t& rig, const char* folder ) {
			take_two_splits( rig, 3000 );
			if( !( golds_shown( rig ) && rig.m_timer.splits( )[ 0 ].m_gold == 200 &&
			       rig.m_timer.splits( )[ 0 ].m_new_gold ) )
				return false;

			rig.stop( 3300, 300, false );
			if( !rig.flush( folder ) )
				return false;

			// to practice mid-attempt: the attempt started in run mode.
			take_two_splits( rig, 4000 );
			change_mode( rig, run_mode_t::practice );
			if( !( golds_shown( rig ) ) )
				return false;

			rig.stop( 4300, 300, false );

			// to run mid-attempt: hidden until the next attempt starts.
			take_two_splits( rig, 5000 );
			change_mode( rig, run_mode_t::run );
			if( !( golds_hidden( rig ) ) )
				return false;

			rig.stop( 5300, 300, false );
			take_two_splits( rig, 6000 );
			if( !( golds_shown( rig ) ) )
				return false;

			rig.stop( 6300, 300, false );

			return rig.flush( folder );
		}

		// practice shows no golds, time save or sum of best; run mode does. the mode an attempt starts in
		// decides until the next one starts.
		bool test_timer_practice_shows_no_golds( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// before any attempt, the mode now decides.
			change_mode( rig, run_mode_t::practice );
			if( !( !rig.m_timer.shows_golds( ) ) )
				return false;

			change_mode( rig, run_mode_t::run );
			if( !( rig.m_timer.shows_golds( ) ) )
				return false;

			// golds 200 and 100 from a run.
			rig.start( 1000 );
			rig.m_timer.split( "a", 1200 );
			rig.m_timer.split( "b", 1300 );
			rig.stop( 1600, 600, true );
			if( !( rig.flush( folder.path( ) ) ) )
				return false;

			return hides_practice_golds( rig, folder.path( ) ) && keeps_starting_mode( rig, folder.path( ) );
		}

		// the legality gate: an attempt counts only when the setup was
		// legal from its start to its end. one that wasn't, even for a single
		// frame, is never stored: no PB, no gold, no finished attempt.
		bool test_timer_legality( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// cheats on for one frame in the middle, off again before the end.
			constexpr std::uint32_t cheats    = 1u << 1;
			constexpr std::uint32_t timescale = 1u << 2;
			rig.start( 100 );
			rig.m_timer.split( "a", 150 );
			rig.m_not_legal = cheats;
			rig.frame( 200 );
			rig.m_not_legal = 0;
			rig.frame( 250 );
			rig.stop( 300, 200, true );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 200 &&
			       !rig.m_timer.counts( ) && !rig.m_timer.saved( ) && rig.m_timer.not_legal( ) == cheats ) )
				return false;

			// illegal from the start.
			rig.m_not_legal = timescale;
			rig.start( 400 );
			rig.m_not_legal = 0;
			rig.stop( 500, 100, true );
			if( !( !rig.m_timer.counts( ) && rig.m_timer.not_legal( ) == timescale ) )
				return false;

			// illegal only as it ends, with no frame in between.
			rig.start( 600 );
			rig.m_not_legal = cheats | timescale;
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 90, true } );
			rig.m_not_legal = 0;
			if( !( !rig.m_timer.counts( ) && rig.m_timer.not_legal( ) == ( cheats | timescale ) ) )
				return false;

			// a legal attempt after them starts clean, counts and is the PB.
			rig.start( 1000 );
			rig.frame( 1100 );
			rig.stop( 1400, 400, true );

			if( !( rig.m_timer.counts( ) && rig.m_timer.saved( ) && rig.m_timer.not_legal( ) == 0 ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// only the legal attempt is stored; the cheated one's split left no gold.
			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds,
			                                                        max_store_splits );

			return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_attempts == 1 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 400 && gold_count == 0;
		}

		// p2sr_status's run history line: what the store holds for the
		// session and the chamber. a store that isn't open is said plainly,
		// and the timer never claims it saved an attempt into one.
		bool test_timer_history( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.m_store.begin_session( rig_t::fixed_clock( ) );
			rig.load( "sp_a1_intro3" );
			rig.start( 100 );
			rig.m_timer.split( "Portal Entry", 300 );
			rig.m_timer.split( "Portal Passthrough", 400 );
			rig.stop( 568, 468, true );
			demo_t demo{ };
			std::snprintf( demo.m_file, sizeof( demo.m_file ), "sp_a1_intro3_20261201-113522_7-80.dem" );
			std::snprintf( demo.m_map, sizeof( demo.m_map ), "sp_a1_intro3" );
			demo.m_ticks       = 468;
			demo.m_recorded_at = rig_t::fixed_clock( );
			demo.m_pb          = true;
			rig.m_store.record_demo( demo );
			if( !( rig.m_timer.saved( ) ) )
				return false;

			// cached_response returns once every queued write has landed.
			std::string  body;
			std::int64_t fetched_at{ };
			rig.m_store.cached_response( "flush", body, fetched_at );

			char              line[ 512 ]{ };
			const std::size_t length = timer::format_history( rig.m_store, "sp_a1_intro3", line, sizeof( line ) );
			if( !( length == std::strlen( line ) &&
			       std::strcmp( line, "[p2sr]   run history: this session 1 attempt, 1 PB; sp_a1_intro3: "
			                          "1 attempt, 1 finished, PB 7.80 with 2 splits, "
			                          "PB demo sp_a1_intro3_20261201-113522_7-80.dem" ) == 0 ) )
				return false;

			char session[ 512 ]{ };
			if( !( timer::format_history( rig.m_store, "", session, sizeof( session ) ) > 0 &&
			       std::strcmp( session, "[p2sr]   run history: this session 1 attempt, 1 PB" ) == 0 ) )
				return false;

			char small[ 24 ]{ };
			if( !( timer::format_history( rig.m_store, "sp_a1_intro3", small, sizeof( small ) ) ==
			           sizeof( small ) - 1 &&
			       small[ sizeof( small ) - 1 ] == '\0' ) )
				return false;

			// the store goes away: the next finish isn't saved, and the line says why.
			rig.m_store.close( );
			rig.start( 1000 );
			rig.stop( 1400, 400, true );
			char closed[ 128 ]{ };
			return !rig.m_timer.saved( ) && rig.m_timer.counts( ) &&
			       timer::format_history( rig.m_store, "sp_a1_intro3", closed, sizeof( closed ) ) > 0 &&
			       std::strcmp( closed, "[p2sr]   run history: unavailable, so no attempt is saved" ) == 0;
		}

		// no events without install, none after remove, and a timer without
		// a store still times.
		bool test_timer_lifecycle( ) {
			Events       events;
			timer::Timer timer;

			// install needs events, and listens once.
			if( timer.install( { nullptr, nullptr, nullptr } ) || !timer.install( { &events, nullptr, nullptr } ) ||
			    events.listener_count( event_t::frame ) != 1 )
				return false;

			// a second of a run without a store.
			game_state_t state{ };
			state.m_tick = 10;
			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			events.dispatch( cm_timer_start_event_t{ 10 } );
			state.m_tick = 70;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			if( !( timer.ticks( ) == 60 && std::strcmp( timer.map( ), "mp_coop_doors" ) == 0 &&
			       timer.interval_per_tick( ) == default_interval_per_tick ) )
				return false;

			// removed, it hears nothing.
			timer.remove( );
			events.dispatch( cm_timer_start_event_t{ 100 } );

			return events.listener_count( event_t::frame ) == 0 && timer.state( ) == timer::timer_state_t::idle;
		}

		// what a mod sees of the client's timers, as text.
		struct timer_events_t {
			std::string m_seen;

			static void on_start( void* context, const timer_start_event_t& event ) {
				static_cast< timer_events_t* >( context )->add( "start %d %s %s %d",
				                                                static_cast< int >( event.m_timer ), event.m_map,
				                                                event.m_category, event.m_tick );
			}

			static void on_split( void* context, const timer_split_event_t& event ) {
				static_cast< timer_events_t* >( context )->add(
				    "split %d %s %d %d %d %d", static_cast< int >( event.m_timer ), event.m_name, event.m_index,
				    event.m_ticks, event.m_segment, event.m_trigger ? 1 : 0 );
			}

			static void on_reset( void* context, const timer_reset_event_t& event ) {
				static_cast< timer_events_t* >( context )->add( "reset %d %d", static_cast< int >( event.m_timer ),
				                                                event.m_ticks );
			}

			static void on_finish( void* context, const timer_finish_event_t& event ) {
				static_cast< timer_events_t* >( context )->add(
				    "finish %d %d %.2f", static_cast< int >( event.m_timer ), event.m_ticks, event.m_seconds );
			}

			void listen( Events& events ) {
				events.add_listener< timer_start_event_t >( on_start, this );
				events.add_listener< timer_split_event_t >( on_split, this );
				events.add_listener< timer_reset_event_t >( on_reset, this );
				events.add_listener< timer_finish_event_t >( on_finish, this );
			}

			template < typename... arguments_t >
			void add( const char* format, arguments_t... arguments ) {
				char line[ 160 ];
				std::snprintf( line, sizeof( line ), format, arguments... );
				m_seen += std::string( line ) + ";";
			}
		};

		// the CM timer reports its start, trigger splits, resets and finish,
		// with the time before a reset zeroes it.
		bool test_timer_events( ) {
			Events         events;
			timer::Timer   timer;
			timer_events_t seen;
			game_state_t   state{ };

			// listen to what the timer sends.
			if( !timer.install( { &events, nullptr, nullptr } ) )
				return false;

			seen.listen( events );

			// a run with a split, a restart, then a finished one.
			events.dispatch( map_loaded_event_t{ "sp_a2_laser_intro" } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			timer.split( "door", 400 );
			state.m_tick = 450;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( restart_event_t{ "sp_a2_laser_intro", 450 } );
			events.dispatch( cm_timer_start_event_t{ 500 } );
			events.dispatch( cm_timer_stop_event_t{ 1100, 600, true } );

			// every event, in order.
			const char* expected = "start 0 sp_a2_laser_intro cm 100;split 0 door 0 300 300 1;reset 0 350;start 0 "
			                       "sp_a2_laser_intro cm 500;finish 0 600 10.00;";
			if( seen.m_seen != expected ) {
				std::printf( "  saw %s\n", seen.m_seen.c_str( ) );
				return false;
			}

			return true;
		}

		// a better board time is the PB: with the boards knowing
		// no run of it, its splits are unknown, never the slower local PB's.
		bool test_timer_board_pb( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_column_blocker" );

			rig.start( 1000 );
			rig.m_timer.split( "a", 1300 );
			rig.stop( 1900, 900, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			const board_pb_t pbs[]{ { "sp_a2_column_blocker", 850, 1700000000 },
			                        { "sp_a2_laser_intro", 700, 1700000000 } };
			rig.m_store.set_board_pbs( timer::cm_category, pbs, 2 );
			rig.start( 3000 );
			if( !( rig.m_timer.pb_ticks( ) == 850 && rig.m_timer.pb_from_board( ) &&
			       rig.m_timer.pb_split_count( ) == 0 && rig.m_timer.local_pb_ticks( ) == 900 ) )
				return false;

			rig.stop( 3950, 950, true );

			// a chamber with only a board time.
			rig.load( "sp_a2_laser_intro" );
			rig.start( 5000 );
			if( !( rig.m_timer.pb_ticks( ) == 700 && rig.m_timer.pb_split_count( ) == 0 ) )
				return false;

			rig.stop( 5100, 100, false );

			// without the board times, the local PB again.
			rig.m_store.set_board_pbs( timer::cm_category, nullptr, 0 );
			rig.load( "sp_a2_column_blocker" );
			rig.start( 7000 );
			return rig.m_timer.pb_ticks( ) == 900 && !rig.m_timer.pb_from_board( ) &&
			       rig.m_timer.pb_split_count( ) == 1;
		}

		struct own_board_t {
			std::int32_t  m_ticks;  // no_time: the boards know no run
			split_t       m_splits[ 2 ];
			std::uint32_t m_revision;
		};

		bool own_board_run( void* context, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			const auto* board = static_cast< own_board_t* >( context );

			if( comparison != timer::comparison_t::personal_best || board->m_ticks == no_time )
				return false;

			run.m_ticks = board->m_ticks;
			give_splits( run, board->m_splits, 2 );

			return true;
		}

		std::uint32_t own_board_revision( void* context ) {
			return static_cast< own_board_t* >( context )->m_revision;
		}

		void frame_at( Events& events, game_state_t& state, std::int32_t tick ) {
			state.m_tick = tick;
			events.dispatch( frame_event_t{ static_cast< std::uint32_t >( tick ), 0.0f, &state } );
		}

		// the board run of 850 arrives mid-attempt: it is the PB, the split taken is measured
		// against its split, and so is the comparison.
		bool takes_faster_board_run( timer::Timer& timer, Events& events, game_state_t& state, own_board_t& own ) {
			// the boards answer on the next frame.
			own.m_ticks                = 850;
			own.m_revision             = 2;
			const std::uint32_t before = timer.revision( );
			frame_at( events, state, 1320 );
			if( !( timer.pb_ticks( ) == 850 && timer.pb_from_board( ) && timer.local_pb_ticks( ) == 900 &&
			       timer.pb_split_count( ) == 2 && timer.splits( )[ 0 ].m_pb_delta == 30 &&
			       timer.compare_ticks( ) == 850 && timer.compare_splits( )[ 1 ].m_ticks == 560 &&
			       timer.revision( ) != before ) )
				return false;

			// the status line names both PBs.
			char line[ 300 ];
			timer::format_comparison( timer, line, sizeof( line ) );

			return std::strstr( line, "your PB 14.16 from your board run with 2 splits, the client's 15.00" ) !=
			       nullptr;
		}

		// a slower board run leaves the local PB; a tie is the same run.
		bool keeps_local_pb( timer::Timer& timer, Events& events, game_state_t& state, own_board_t& own ) {
			own.m_ticks    = 950;
			own.m_revision = 3;
			frame_at( events, state, 1330 );
			if( !( timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) && timer.splits( )[ 0 ].m_pb_delta == 10 ) )
				return false;

			return !timer::board_pb_wins( 900, 900 ) && timer::board_pb_wins( no_time, 900 ) &&
			       !timer::board_pb_wins( 900, no_time );
		}

		// the player's own board run is the PB when it beats the local one, with its splits, as soon as the
		// boards answer, mid-attempt too. a slower one, or none, leaves the local PB.
		bool test_timer_own_board_run( ) {
			TempFolder             folder{ "timer" };
			Events                 events;
			Store                  store;
			own_board_t            own{ no_time, { { "a", 280 }, { "b", 560 } }, 1 };
			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_board_run      = own_board_run;
			sources.m_board_revision = own_board_revision;
			sources.m_context        = &own;
			timer::Timer timer;

			if( !store.open( folder.path( ) ) || !timer.install( sources ) )
				return false;

			// a local PB of 900 with splits at 300 and 600.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( cm_timer_start_event_t{ 0 } );
			timer.split( "a", 300 );
			timer.split( "b", 600 );
			events.dispatch( cm_timer_stop_event_t{ 900, 900, true } );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			// the boards unknown: the local PB.

			// the boards unknown: the local PB.
			game_state_t state{ };
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			timer.split( "a", 1310 );
			if( !( timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) && timer.compare_ticks( ) == 900 &&
			       timer.splits( )[ 0 ].m_pb_delta == 10 ) )
				return false;

			if( !( takes_faster_board_run( timer, events, state, own ) &&
			       keeps_local_pb( timer, events, state, own ) ) )
				return false;

			timer.remove( );

			return true;
		}

		// a finished attempt's splits stay through a restart of the same
		// chamber and go when another map loads.
		bool test_timer_map_change( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_column_blocker" );

			rig.start( 1000 );
			rig.m_timer.split( "a", 1300 );
			rig.m_timer.split( "b", 1600 );
			rig.stop( 1900, 900, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			// the second attempt loads the PB as its comparison, then resets.
			rig.start( 3000 );
			rig.m_timer.split( "a", 3250 );
			rig.stop( 3400, 400, false );
			rig.m_timer.split( "x", 3500 );
			const std::uint32_t before = rig.m_timer.revision( );

			// a restart reloads the same map: the splits and comparison stay.
			rig.load( "sp_a2_column_blocker" );
			if( !( rig.m_timer.split_count( ) == 1 && rig.m_timer.compare_split_count( ) == 2 &&
			       rig.m_timer.pb_split_count( ) == 2 && rig.m_timer.revision( ) == before ) )
				return false;

			// a finished attempt, then another map: nothing of it is left.
			rig.start( 5000 );
			rig.m_timer.split( "a", 5300 );
			rig.stop( 5800, 800, true );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.split_count( ) == 1 ) )
				return false;

			rig.load( "sp_a2_laser_intro" );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0 &&
			       rig.m_timer.split_count( ) == 0 && rig.m_timer.pb_split_count( ) == 0 &&
			       rig.m_timer.pb_ticks( ) == no_time && rig.m_timer.compare_split_count( ) == 0 &&
			       rig.m_timer.compare_ticks( ) == no_time && rig.m_timer.revision( ) != before &&
			       std::strcmp( rig.m_timer.map( ), "sp_a2_laser_intro" ) == 0 ) )
				return false;

			// a map change during an attempt ends it as a reset first.
			rig.start( 7000 );
			rig.m_timer.split( "c", 7100 );
			rig.frame( 7200 );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a2_column_blocker" } );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.split_count( ) == 0 ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			chamber_stats_t stats{ };

			return rig.m_store.chamber( "sp_a2_laser_intro", timer::cm_category, stats ) && stats.m_attempts == 1 &&
			       stats.m_finished == 0;
		}

		// the PB's splits, the golds added up, and the WR's time with the route's names.
		bool builds_from_runs( const timer::comparison_source_t& source ) {
			split_t      splits[ 4 ]{ };
			std::int32_t final_ticks{ };

			// the PB as it is.
			if( !( timer::build_comparison( timer::comparison_t::personal_best, source, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 565 && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0 &&
			       splits[ 1 ].m_ticks == 301 ) )
				return false;

			// the golds add up.
			if( !( timer::build_comparison( timer::comparison_t::best_segments, source, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 530 && splits[ 0 ].m_ticks == 110 && splits[ 1 ].m_ticks == 280 &&
			       splits[ 2 ].m_ticks == 530 && std::strcmp( splits[ 2 ].m_name, "Exit" ) == 0 ) )
				return false;

			// the WR has a time and no split times.
			return timer::build_comparison( timer::comparison_t::world_record, source, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 520 && std::strcmp( splits[ 0 ].m_name, "Entry" ) == 0 &&
			       splits[ 0 ].m_ticks == no_time && splits[ 2 ].m_ticks == no_time;
		}

		// a missing gold leaves the splits after it, and the final, unknown; a WR without a PB
		// takes the golds' names.
		bool builds_with_gap( ) {
			split_t      splits[ 4 ]{ };
			std::int32_t final_ticks{ };

			// golds without a Button.
			const split_t                    gap[]{ { "Entry", 110 }, { "Button", no_time }, { "Exit", 250 } };
			const timer::comparison_source_t partial{ nullptr, 0, no_time, gap, 3, no_time, nullptr, 0 };
			if( !( timer::build_comparison( timer::comparison_t::best_segments, partial, splits, 4, final_ticks ) ==
			           3 &&
			       final_ticks == no_time && splits[ 0 ].m_ticks == 110 && splits[ 1 ].m_ticks == no_time &&
			       splits[ 2 ].m_ticks == no_time ) )
				return false;

			return timer::build_comparison( timer::comparison_t::world_record, partial, splits, 4, final_ticks ) == 3 &&
			       final_ticks == no_time && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0;
		}

		// the WR's own splits, from its demo, replace the route's names; its final stays the
		// boards' time.
		bool builds_with_wr_splits( const split_t* pb, const split_t* golds ) {
			split_t      splits[ 4 ]{ };
			std::int32_t final_ticks{ };

			// a WR with two splits.
			const split_t                    wr[]{ { "Entry", 100 }, { "Button", 250 } };
			const timer::comparison_source_t timed{ pb, 3, 565, golds, 3, 520, wr, 2 };
			return timer::build_comparison( timer::comparison_t::world_record, timed, splits, 4, final_ticks ) == 2 &&
			       final_ticks == 520 && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0 &&
			       splits[ 0 ].m_ticks == 100 && splits[ 1 ].m_ticks == 250 &&
			       timer::build_comparison( timer::comparison_t::world_record, timed, splits, 1, final_ticks ) == 1;
		}

		// a chosen board run is built the same way: its replayed splits and its time, or
		// without them its time and "-" splits.
		bool builds_board_run( const split_t* pb, const split_t* golds ) {
			split_t      splits[ 4 ]{ };
			std::int32_t final_ticks{ };

			// replayed.
			const split_t                    chosen[]{ { "Entry", 105 }, { "Button", 260 }, { "Exit", 530 } };
			const timer::comparison_source_t picked{ pb, 3, 565, golds, 3, 540, chosen, 3 };
			if( !( timer::build_comparison( timer::comparison_t::board_run, picked, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 540 && splits[ 1 ].m_ticks == 260 &&
			       std::strcmp( splits[ 2 ].m_name, "Exit" ) == 0 ) )
				return false;

			// not replayed.
			const timer::comparison_source_t unreplayed{ pb, 3, 565, golds, 3, 540, nullptr, 0 };
			return timer::build_comparison( timer::comparison_t::board_run, unreplayed, splits, 4, final_ticks ) == 3 &&
			       final_ticks == 540 && std::strcmp( splits[ 0 ].m_name, "Entry" ) == 0 &&
			       splits[ 0 ].m_ticks == no_time && splits[ 2 ].m_ticks == no_time;
		}

		// capacity holds, and nothing at all is nothing.
		bool caps_at_capacity( const timer::comparison_source_t& source ) {
			split_t      splits[ 4 ]{ };
			std::int32_t final_ticks{ };

			return timer::build_comparison( timer::comparison_t::personal_best, source, splits, 2, final_ticks ) == 2 &&
			       timer::build_comparison( timer::comparison_t::personal_best, timer::comparison_source_t{ }, splits,
			                                4, final_ticks ) == 0 &&
			       final_ticks == 0 &&
			       timer::build_comparison( timer::comparison_t::best_segments, timer::comparison_source_t{ }, splits,
			                                4, final_ticks ) == 0 &&
			       final_ticks == no_time;
		}

		// ids round-trip; anything else is refused.
		bool names_round_trip( ) {
			timer::comparison_t named{ };
			return timer::comparison_named( "best", named ) && named == timer::comparison_t::best_segments &&
			       timer::comparison_named( "wr", named ) && named == timer::comparison_t::world_record &&
			       timer::comparison_named( "run", named ) && named == timer::comparison_t::board_run &&
			       !timer::comparison_named( "golds", named ) && !timer::comparison_named( nullptr, named ) &&
			       std::strcmp( timer::comparison_id( timer::comparison_t::personal_best ), "pb" ) == 0 &&
			       !timer::comparison_id( timer::comparison_t::count );
		}

		// each comparison's splits and final time from fixed PB splits, golds and a board run.
		bool test_build_comparison( ) {
			// a PB, golds and a WR time over three splits.
			const split_t                    pb[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
			const split_t                    golds[]{ { "Entry", 110 }, { "Button", 170 }, { "Exit", 250 } };
			const timer::comparison_source_t source{ pb, 3, 565, golds, 3, 520, nullptr, 0, pb, 3 };

			return builds_from_runs( source ) && builds_with_gap( ) && builds_with_wr_splits( pb, golds ) &&
			       builds_board_run( pb, golds ) && caps_at_capacity( source ) && names_round_trip( );
		}

		// the boards: a WR without splits, and a chosen run whose splits came from its demo.
		struct board_runs_t {
			std::int32_t m_world_record;
			std::int32_t m_run;
			split_t      m_run_splits[ 2 ];
		};

		bool picked_board_run( void* context, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			const auto* runs = static_cast< board_runs_t* >( context );

			if( comparison == timer::comparison_t::personal_best )
				return false;

			if( comparison == timer::comparison_t::world_record ) {
				run.m_ticks = runs->m_world_record;
				copy_text( run.m_label, "Kendal (WR)" );

				return true;
			}

			// the chosen run.
			run.m_ticks = runs->m_run;
			give_splits( run, runs->m_run_splits, 2 );

			return true;
		}

		// the view's own board downloads: the same WR, and a board run the timer never gets.
		bool view_board_run( void* context, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			if( comparison == timer::comparison_t::personal_best )
				return false;

			run.m_ticks = comparison == timer::comparison_t::world_record
			                  ? static_cast< board_runs_t* >( context )->m_world_record
			                  : 777;

			return true;
		}

		// the console's pick goes through the setting and reloads at once; the next attempt
		// compares against the golds added up, and the PB is still the PB.
		bool picks_best_segments( timer::Timer& timer, Config& config, Events& events, setting_id_t setting ) {
			char                line[ 300 ]{ };
			const std::uint32_t before = timer.revision( );
			if( !( timer::compare_command( timer, "best", line, sizeof( line ) ) &&
			       std::strcmp( config.text( setting ), "best" ) == 0 &&
			       timer.comparison( ) == timer::comparison_t::best_segments && timer.revision( ) != before ) )
				return false;

			if( !( !timer::compare_command( timer, "golds", line, sizeof( line ) ) && std::strstr( line, "unknown" ) &&
			       std::strstr( line, "run" ) && timer.comparison( ) == timer::comparison_t::best_segments ) )
				return false;

			// the next attempt compares against the golds added up; the PB is still the PB.
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			return timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 1 ].m_ticks == 600 &&
			       timer.compare_ticks( ) == 900 && timer.pb_ticks( ) == 900;
		}

		// switched mid-attempt to the WR, which has no split times.
		bool shows_world_record( timer::Timer& timer, Config& config, setting_id_t setting ) {
			char line[ 300 ]{ };

			// the comparison follows the setting.
			if( !( config.set_text( setting, "wr" ) && timer.comparison( ) == timer::comparison_t::world_record &&
			       timer.compare_ticks( ) == 800 && timer.compare_split_count( ) == 2 &&
			       timer.compare_splits( )[ 0 ].m_ticks == no_time && timer.pb_split_count( ) == 2 ) )
				return false;

			// the status line says what is compared.
			return timer::format_comparison( timer, line, sizeof( line ) ) > 0 &&
			       std::strcmp(
			           line,
			           "[p2sr] compare: wr (Kendal (WR)) on sp_a1_intro3, 2 splits, final 13.33, path 0 points, pace "
			           "-; "
			           "this attempt 0 splits; your PB 15.00 from the client with 2 splits, the client's 15.00" ) ==
			           0 &&
			       std::strcmp( timer.compare_label( ), "Kendal (WR)" ) == 0;
		}

		// the chosen board run, from the console: its splits and its time.
		bool shows_chosen_run( timer::Timer& timer, Config& config, setting_id_t setting ) {
			char line[ 300 ]{ };
			return timer::compare_command( timer, "run", line, sizeof( line ) ) &&
			       std::strcmp( config.text( setting ), "run" ) == 0 &&
			       timer.comparison( ) == timer::comparison_t::board_run && timer.compare_ticks( ) == 850 &&
			       timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 0 ].m_ticks == 280 &&
			       timer.compare_splits( )[ 1 ].m_ticks == 610;
		}

		// any comparison can be built without picking it, as the finish screen does.
		bool builds_unpicked( timer::Timer& timer, Config& config, setting_id_t setting ) {
			split_t      other[ max_store_splits ]{ };
			std::int32_t other_ticks{ };
			if( !( timer.comparison_splits( timer::comparison_t::world_record, other, max_store_splits, other_ticks ) ==
			           2 &&
			       other_ticks == 800 && other[ 0 ].m_ticks == no_time &&
			       timer.comparison_splits( timer::comparison_t::personal_best, other, max_store_splits,
			                                other_ticks ) == 2 &&
			       other_ticks == 900 && other[ 1 ].m_ticks == 600 &&
			       timer.comparison( ) == timer::comparison_t::board_run && timer.compare_ticks( ) == 850 &&
			       std::strcmp( config.text( setting ), "run" ) == 0 ) )
				return false;

			// best segments: at each split the golds up to it added up (300 + 300),
			// so its delta is against the gold pace; a board run from the
			// view's downloads, never the timer's.
			const std::size_t gold_count = timer.comparison_splits( timer::comparison_t::best_segments, other,
			                                                        max_store_splits, other_ticks );

			if( !( gold_count == 2 && other[ 0 ].m_ticks == 300 && other[ 1 ].m_ticks == 600 && other_ticks == 900 ) )
				return false;

			return timer.comparison_splits( timer::comparison_t::board_run, other, max_store_splits, other_ticks ) ==
			           2 &&
			       other_ticks == 777 && other[ 0 ].m_ticks == no_time && timer.compare_ticks( ) == 850;
		}

		// p2sr_compare lists the attempt's splits against the run's.
		bool lists_attempt_splits( timer::Timer& timer, Events& events ) {
			char line[ 300 ]{ };
			events.dispatch( cm_timer_start_event_t{ 3000 } );
			timer.split( "a", 3300 );
			timer.split( "c", 3400 );
			return timer::format_attempt_splits( timer, line, sizeof( line ) ) > 0 &&
			       text_is( line, "[p2sr] compare: a 5.00 (+0.34), c 6.66 (-)" );
		}

		// the setting picks the comparison, loaded at a start and when it
		// changes; the PB stays the PB's for everything else.
		bool test_timer_comparison_setting( ) {
			TempFolder folder{ "timer" };
			Events     events;
			Store      store;
			Config     config;

			if( !store.open( folder.path( ) ) )
				return false;

			board_runs_t           board{ 800, 850, { { "a", 280 }, { "b", 610 } } };
			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_config         = &config;
			sources.m_board_run      = picked_board_run;
			sources.m_view_board_run = view_board_run;
			sources.m_context        = &board;

			timer::Timer timer;

			if( !timer.install( sources ) )
				return false;

			// a choice of every comparison under Timer, on the PB.
			const setting_id_t    setting = config.find( timer::compare_setting );
			const setting_info_t* info    = config.info( setting );
			if( !( info && info->m_type == setting_type_t::choice && info->m_choice_count == timer::comparison_count &&
			       std::strcmp( info->m_section, "Timer" ) == 0 && std::strcmp( config.text( setting ), "pb" ) == 0 &&
			       timer.comparison( ) == timer::comparison_t::personal_best ) )
				return false;

			// a PB with two splits.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( cm_timer_start_event_t{ 0 } );
			timer.split( "a", 300 );
			timer.split( "b", 600 );
			events.dispatch( cm_timer_stop_event_t{ 900, 900, true } );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			if( !( picks_best_segments( timer, config, events, setting ) &&
			       shows_world_record( timer, config, setting ) && shows_chosen_run( timer, config, setting ) &&
			       builds_unpicked( timer, config, setting ) && lists_attempt_splits( timer, events ) ) )
				return false;

			// the config refuses a value that isn't an entry, so the comparison stays.
			if( !( !config.set_text( setting, "golds" ) && timer.comparison( ) == timer::comparison_t::board_run ) )
				return false;

			// removed, it no longer listens to the setting.
			timer.remove( );
			return config.set_text( setting, "pb" ) && timer.comparison( ) == timer::comparison_t::board_run;
		}

		// a route out along x to 300 and back, a point every second tick,
		// 10 units apart: point i is at tick 2i.
		std::vector< timer::path_point_t > out_and_back( ) {
			std::vector< timer::path_point_t > path;

			for( std::int32_t index = 0; index <= 60; ++index )
				path.push_back(
				    { index * 2,
				      { static_cast< float >( index <= 30 ? index * 10 : ( 60 - index ) * 10 ), 0.0f, 0.0f } } );

			return path;
		}

		// where on a run's path the player is: the nearest point at first,
		// then the pass the player is on where the route crosses itself;
		// nothing when far from it.
		bool test_match_path( ) {
			const auto        path  = out_and_back( );
			const std::size_t count = path.size( );
			if( !( timer::match_path( path.data( ), count, { 98.0f, 5.0f, 0.0f }, count ) == 10 ) )
				return false;

			if( !( timer::match_path( path.data( ), count, { 131.0f, 0.0f, 0.0f }, 10 ) == 13 ) )
				return false;

			if( !( timer::match_path( path.data( ), count, { 100.0f, 0.0f, 0.0f }, 48 ) == 50 &&
			       timer::match_path( path.data( ), count, { 100.0f, 0.0f, 0.0f }, 9 ) == 10 ) )
				return false;

			if( !( timer::match_path( path.data( ), count, { 100.0f, 500.0f, 0.0f }, 10 ) == count &&
			       timer::match_path( nullptr, 0, { }, 0 ) == 0 ) )
				return false;

			// a hint the player left behind: the whole path is searched again.
			return timer::match_path( path.data( ), count, { 290.0f, 0.0f, 0.0f }, 0 ) == 29;
		}

		struct path_run_t {
			std::vector< timer::path_point_t > m_path;
			std::uint32_t                      m_revision;
		};

		// a run of 120 ticks, its path known from the second revision on.
		bool path_board_run( void* context, const char*, timer::comparison_t comparison, timer::board_run_t& run ) {
			const auto* board = static_cast< path_run_t* >( context );

			if( comparison == timer::comparison_t::personal_best )
				return false;

			run.m_ticks = 120;
			copy_text( run.m_label, "Rex (#2)" );

			// no path yet.
			if( board->m_revision < 2 )
				return true;

			run.m_path_count = board->m_path.size( ) < run.m_path_capacity ? board->m_path.size( )
			                                                               : run.m_path_capacity;

			for( std::size_t index = 0; index < run.m_path_count; ++index )
				run.m_path[ index ] = board->m_path[ index ];

			return true;
		}

		std::uint32_t path_revision( void* context ) {
			return static_cast< path_run_t* >( context )->m_revision;
		}

		void frame_at_x( Events& events, game_state_t& state, std::int32_t tick, float x ) {
			state.m_tick                  = tick;
			state.m_player.m_position.m_x = x;
			events.dispatch( frame_event_t{ static_cast< std::uint32_t >( tick ), 0.0f, &state } );
		}

		// the pace says how far behind or ahead of the run the player is where they are.
		bool paces_along_path( timer::Timer& timer, Events& events, game_state_t& state, path_run_t& board ) {
			frame_at_x( events, state, 1010, 50.0f );
			if( !( timer.pace( ) == no_time && timer.compare_path_count( ) == 0 &&
			       text_is( timer.compare_label( ), "Rex (#2)" ) && timer.compare_ticks( ) == 120 ) )
				return false;

			// the path arrives: the timer asks again by itself.
			board.m_revision = 2;
			frame_at_x( events, state, 1020, 50.0f );
			if( !( timer.compare_path_count( ) == 61 ) )
				return false;

			// at x 100, the run was there at tick 20: 40 ticks in, 20 behind.
			frame_at_x( events, state, 1040, 100.0f );
			if( !( timer.pace( ) == 20 ) )
				return false;

			// standing still there falls further behind.
			frame_at_x( events, state, 1046, 100.0f );
			if( !( timer.pace( ) == 26 ) )
				return false;

			// on the way back at x 200 (the run: tick 80) at 70 ticks in: 10 ahead.
			frame_at_x( events, state, 1050, 300.0f );
			frame_at_x( events, state, 1070, 200.0f );
			return timer.pace( ) == -10;
		}

		// off the route the pace holds; a new attempt starts from the run's first point again.
		bool holds_and_restarts( timer::Timer& timer, Events& events, game_state_t& state ) {
			state.m_player.m_position.m_y = 900.0f;
			frame_at_x( events, state, 1080, 200.0f );
			if( !( timer.pace( ) == -10 ) )
				return false;

			state.m_player.m_position.m_y = 0.0f;

			// a new attempt starts from the run's first point again.
			events.dispatch( cm_timer_stop_event_t{ 1990, 990, false } );
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			if( !( timer.pace( ) == no_time ) )
				return false;

			frame_at_x( events, state, 2010, 100.0f );
			return timer.pace( ) == -10;
		}

		// against a board run with a path and no splits, the timer's pace
		// says how far behind or ahead of the run the player is where they
		// are; a new attempt starts it again; the HUD's label names the run.
		bool test_timer_pace( ) {
			Events                 events;
			path_run_t             board{ out_and_back( ), 1 };
			timer::timer_sources_t sources{ &events, nullptr, nullptr };
			sources.m_board_run      = path_board_run;
			sources.m_board_revision = path_revision;
			sources.m_context        = &board;
			timer::Timer timer;

			if( !timer.install( sources ) )
				return false;

			// compare against the board run during an attempt.
			timer.set_comparison( timer::comparison_t::board_run );
			events.dispatch( map_loaded_event_t{ "sp_a2_ricochet" } );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			game_state_t state{ };
			state.m_player.m_known = true;
			if( !( paces_along_path( timer, events, state, board ) && holds_and_restarts( timer, events, state ) ) )
				return false;

			// the status line names the run, its path and the pace.
			char line[ 300 ];
			timer::format_comparison( timer, line, sizeof( line ) );

			if( !( std::strstr( line, "run (Rex (#2))" ) && std::strstr( line, "path 61 points, pace -0.16" ) ) )
				return false;

			timer.remove( );
			return true;
		}

		// loading a savestate brings back the attempt's time and splits; it is practice from then on and never
		// stored. a snapshot of another map changes nothing.
		bool test_timer_snapshot( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_column_blocker" );

			rig.start( 1000 );
			rig.frame( 1300 );
			timer::timer_snapshot_t saved{ };
			if( !( rig.m_timer.split( "a", 1300 ) ) )
				return false;

			rig.frame( 1400 );
			rig.m_timer.save_state( saved );

			// played on past a split to the end: a stored finish.
			if( !( rig.m_timer.split( "b", 1600 ) ) )
				return false;

			rig.stop( 1900, 900, true );

			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.counts( ) ) )
				return false;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// loaded: running again with one split, at the saved time.
			if( !( rig.m_timer.restore_state( saved ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			       rig.m_timer.split_count( ) == 1 && rig.m_timer.ticks( ) == 400 && rig.m_timer.practice( ) &&
			       !rig.m_timer.counts( ) ) )
				return false;

			rig.frame( 1450 );
			if( !( rig.m_timer.ticks( ) == 450 && rig.m_timer.split( "b", 1700 ) && rig.m_timer.split_count( ) == 2 &&
			       rig.m_timer.splits( )[ 1 ].m_split.m_ticks == 700 && rig.m_timer.splits( )[ 1 ].m_segment == 400 ) )
				return false;

			rig.stop( 1950, 950, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			// only the first finish was stored, and the PB is still its time.
			chamber_stats_t stats{ };
			if( !( rig.m_store.chamber( "sp_a2_column_blocker", timer::cm_category, stats ) && stats.m_attempts == 1 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 900 ) )
				return false;

			// another map's snapshot is refused and nothing changes.
			rig.load( "sp_a2_laser_intro" );
			if( !( !rig.m_timer.restore_state( saved ) && rig.m_timer.state( ) == timer::timer_state_t::idle &&
			       rig.m_timer.split_count( ) == 0 ) )
				return false;

			const timer::timer_snapshot_t never{ };

			return !rig.m_timer.restore_state( never );
		}

		// the demo plays from the menu: its map loads, then playback. the run was 5 ticks in at
		// the demo's first tick and finished at 850.
		bool starts_watched_run( rig_t& rig ) {
			const split_t splits[]{ { "a", 290 }, { "b", 590 } };
			if( !( rig.m_timer.watch( "sp_a1_intro3" ) && rig.m_timer.watching( ) &&
			       rig.m_timer.state( ) == timer::timer_state_t::idle &&
			       rig.m_timer.set_watched_run( { 5, 850, splits, 2 } ) && rig.m_timer.pb_ticks( ) == 900 &&
			       !rig.m_timer.counts( ) ) )
				return false;

			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_loading        = true;
			rig.frame( 0 );
			rig.load( "sp_a1_intro3" );
			rig.m_state.m_loading       = false;
			rig.m_state.m_demo_playback = true;
			rig.frame( 5000 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 5 &&
			       rig.m_timer.split_count( ) == 0 ) )
				return false;

			// forward: a is reached at the demo's tick, 10 ticks ahead of the PB.
			rig.frame( 5284 );
			if( !( rig.m_timer.ticks( ) == 289 && rig.m_timer.split_count( ) == 0 ) )
				return false;

			rig.frame( 5285 );
			if( !( rig.m_timer.ticks( ) == 290 && rig.m_timer.split_count( ) == 1 &&
			       rig.m_timer.splits( )[ 0 ].m_pb_delta == -10 &&
			       std::strcmp( rig.m_timer.splits( )[ 0 ].m_split.m_name, "a" ) == 0 &&
			       !rig.m_timer.split( "live", 5290 ) ) )
				return false;

			rig.frame( 5400 );

			return true;
		}

		// a seek back: playback stops, the map loads again, and the demo resumes at an earlier
		// tick of its own.
		bool rewinds( rig_t& rig ) {
			// playback stops and the level ends.
			rig.m_state.m_demo_playback = false;
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 5400 } );

			for( std::int32_t frame = 0; frame < 20; ++frame )
				rig.frame( 5400 );

			// the map loads and the demo resumes earlier.
			rig.m_state.m_loading = true;
			rig.frame( 5400 );
			rig.load( "sp_a1_intro3" );
			rig.m_state.m_loading       = false;
			rig.m_state.m_demo_playback = true;
			rig.frame( 5100 );
			return rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			       rig.m_timer.ticks( ) == 105 && rig.m_timer.split_count( ) == 0;
		}

		// 2x gives both splits at their own times, and a pause holds the run.
		bool keeps_demo_pace( rig_t& rig ) {
			std::int32_t tick = 5100;
			while( tick < 5590 ) {
				tick += 2;
				rig.frame( tick );
			}

			if( !( rig.m_timer.ticks( ) == 595 && rig.m_timer.split_count( ) == 2 &&
			       rig.m_timer.splits( )[ 0 ].m_split.m_ticks == 290 &&
			       rig.m_timer.splits( )[ 1 ].m_split.m_ticks == 590 && rig.m_timer.splits( )[ 1 ].m_segment == 300 &&
			       rig.m_timer.splits( )[ 1 ].m_pb_delta == -10 ) )
				return false;

			// paused: the tick holds and so does the run.
			rig.frame( tick );
			rig.frame( tick );
			return rig.m_timer.ticks( ) == 595 && rig.m_timer.split_count( ) == 2;
		}

		// the demo stops on its last tick without showing it, and a frame can show every second
		// tick, so the run is finished from two ticks before its end.
		bool finishes_with_demo( rig_t& rig ) {
			rig.frame( 5842 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 847 ) )
				return false;

			rig.frame( 5843 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 850 ) )
				return false;

			// the finish holds the final time; a seek back from it runs again.
			rig.frame( 6000 );
			if( !( rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 850 &&
			       rig.m_timer.split_count( ) == 2 ) )
				return false;

			rig.frame( 5200 );
			return rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 205 &&
			       rig.m_timer.split_count( ) == 0;
		}

		// the demo ends at the game's menu, and the watch with it.
		bool ends_at_menu( rig_t& rig ) {
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';

			for( std::int32_t frame = 0; frame <= timer::watch_gap_frames; ++frame )
				rig.frame( 5200 );

			return !rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::idle &&
			       rig.m_timer.split_count( ) == 0;
		}

		// a watched demo's run follows the demo's ticks forward, back, at 2x and paused, against the PB,
		// and none of it is stored or sent as a timer event.
		bool test_timer_watch( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// the PB: a at 300, b at 600, finished at 900.
			rig.start( 100 );
			rig.m_timer.split( "a", 400 );
			rig.m_timer.split( "b", 700 );
			rig.stop( 1000, 900, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			// from here on, every timer event is noted.
			timer_events_t seen;
			seen.listen( rig.m_events );

			if( !( starts_watched_run( rig ) && rewinds( rig ) && keeps_demo_pace( rig ) && finishes_with_demo( rig ) &&
			       ends_at_menu( rig ) ) )
				return false;

			// nothing was stored or announced: still the one attempt and its PB.
			chamber_stats_t stats{ };
			if( !( rig.flush( folder.path( ) ) && rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) &&
			       stats.m_attempts == 1 && stats.m_pb_ticks == 900 ) )
				return false;

			if( !( seen.m_seen.empty( ) ) )
				return false;

			// a live attempt ends a watch at once.
			rig.m_timer.watch( "sp_a1_intro3" );
			rig.m_state.m_demo_playback = true;
			rig.frame( 9000 );
			rig.m_state.m_demo_playback = false;
			rig.start( 9100 );
			return !rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			       rig.m_timer.ticks( ) == 0;
		}

		// what the timer and the game's own timer read after an attempt with a pause in it.
		struct paused_attempt_t {
			std::int32_t m_ticks{ };
			std::int32_t m_game_ticks{ };
			std::int32_t m_resets{ };
			bool         m_running{ };
		};

		// the engine bridge: one sample per simulated server tick.
		void server_tick( rig_t& rig, CmTimerTracker& game, std::int32_t base, std::int32_t at, std::int32_t& resets ) {
			constexpr float         interval = 1.0f / 60.0f;
			const cm_timer_change_t change   = game.sample( true, static_cast< float >( at - base ) * interval, at,
			                                                interval );

			// the frame, then what the game's timer did at it.
			rig.frame( at );

			if( change.m_stopped ) {
				rig.m_events.dispatch( cm_timer_stop_event_t{ change.m_stop_tick, change.m_ticks, change.m_finished } );
				++resets;
			}

			if( change.m_started )
				rig.m_events.dispatch( cm_timer_start_event_t{ change.m_start_tick } );
		}

		// a hundred ticks, a pause, sixty more; reset has the game count from zero again during the pause.
		bool attempt_across_pause( bool reset, paused_attempt_t& result ) {
			constexpr float interval = 1.0f / 60.0f;
			TempFolder      folder{ "timer" };
			rig_t           rig;
			CmTimerTracker  game;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "mp_coop_doors" );
			std::int32_t base = 1000;

			for( std::int32_t at = 1000; at <= 1100; ++at )
				server_tick( rig, game, base, at, result.m_resets );

			// the hold: frames go on, the server's tick doesn't.
			for( int frame = 0; frame < 300; ++frame )
				rig.frame( 1100 );

			// the game counted from zero again during the pause.
			if( reset )
				base = 1100;

			for( std::int32_t at = 1101; at <= 1160; ++at )
				server_tick( rig, game, base, at, result.m_resets );

			result.m_ticks      = rig.m_timer.ticks( );
			result.m_game_ticks = ticks_from_seconds( static_cast< float >( 1160 - base ) * interval, interval );
			result.m_running    = rig.m_timer.state( ) == timer::timer_state_t::running;

			return true;
		}

		// the coop spawn fix's hold: the host's server pauses and its tick stands still. the timer keeps
		// no time across the pause, so the game's count going back to zero during it restarts the time.
		bool test_timer_coop_pause( ) {
			// without a reset of the game's count the attempt carries on.
			paused_attempt_t carried;
			if( !( attempt_across_pause( false, carried ) && carried.m_running && carried.m_ticks == 160 &&
			       carried.m_game_ticks == 160 && carried.m_resets == 0 ) )
				return false;

			// with one, the new count is the time, without a stop.
			paused_attempt_t restarted;

			return attempt_across_pause( true, restarted ) && restarted.m_running && restarted.m_ticks == 60 &&
			       restarted.m_game_ticks == 60 && restarted.m_resets == 0;
		}

		// Doors as a coop chamber's trigger set has it, with a button only
		// Orange presses.
		constexpr const char* doors_rules[]{ "Ground Blue",   "Ground Orange", "Portal",
		                                     "Button Orange", "Flags Blue",    "Flags Orange" };

		bool pill_is( const timer::player_pill_t& pill, const char* split, std::int32_t ticks, std::int32_t compare,
		              bool gold ) {
			return std::strcmp( pill.m_split, split ) == 0 && pill.m_ticks == ticks && pill.m_compare == compare &&
			       pill.m_gold == gold;
		}

		// a player split's ticks, or -2 when it isn't listed.
		std::int32_t listed_ticks( const split_t* players, std::size_t count, const char* name ) {
			const split_t* found = timer::find_split( players, count, name );

			return found ? found->m_ticks : -2;
		}

		// a comparison's player splits; returns how many.
		std::size_t build_players( timer::comparison_t comparison, const timer::comparison_source_t& source,
		                           split_t ( &players )[ 16 ] ) {
			split_t           compare[ 8 ]{ };
			std::int32_t      final_ticks{ };
			const std::size_t count = timer::build_comparison( comparison, source, compare, 8, final_ticks );

			return timer::build_player_comparison( comparison, source, compare, count, players, 16 );
		}

		// the PB, the WR and the board run give each player's own hits.
		bool compares_runs( const timer::comparison_source_t& source ) {
			split_t players[ 16 ]{ };

			// the PB has both players' hits.
			std::size_t count = build_players( timer::comparison_t::personal_best, source, players );
			if( !( count == 5 && listed_ticks( players, count, "Ground Blue" ) == 141 &&
			       listed_ticks( players, count, "Ground Orange" ) == 149 &&
			       listed_ticks( players, count, "Button Orange" ) == 290 &&
			       listed_ticks( players, count, "Flags Blue" ) == 374 &&
			       listed_ticks( players, count, "Portal" ) == -2 ) )
				return false;

			// the WR takes the board run's.
			count = build_players( timer::comparison_t::world_record, source, players );
			if( !( count == 4 && listed_ticks( players, count, "Ground Orange" ) == 130 &&
			       listed_ticks( players, count, "Ground Blue" ) == 136 &&
			       listed_ticks( players, count, "Flags Blue" ) == -2 ) )
				return false;

			// the board run itself.
			count = build_players( timer::comparison_t::board_run, source, players );
			return count == 4 && listed_ticks( players, count, "Flags Orange" ) == 360;
		}

		// best segments: the checkpoint before plus the player's gold; the button, Orange's own
		// checkpoint, as the comparison has it.
		bool compares_best( const timer::comparison_source_t& source ) {
			split_t     players[ 16 ]{ };
			std::size_t count{ };

			// golds on top of the checkpoint before.
			count = build_players( timer::comparison_t::best_segments, source, players );
			return count == 5 && listed_ticks( players, count, "Ground Blue" ) == 132 &&
			       listed_ticks( players, count, "Ground Orange" ) == 128 &&
			       listed_ticks( players, count, "Button Orange" ) == 275 &&
			       listed_ticks( players, count, "Flags Blue" ) == 350 &&
			       listed_ticks( players, count, "Flags Orange" ) == 345;
		}

		// against the board run, Blue's flags pill has nothing to compare with.
		bool shows_missing_split( const timer::comparison_source_t& source ) {
			split_t     players[ 16 ]{ };
			std::size_t count{ };

			count = build_players( timer::comparison_t::world_record, source, players );

			// three hits against the board run's players.
			const timer::live_split_t hits[]{ { { "Ground Blue", 138 }, 138, no_time, 132, false },
			                                  { { "Ground Orange", 152 }, 152, no_time, 128, false },
			                                  { { "Flags Blue", 370 }, 75, no_time, 75, false } };
			timer::row_players_t      flags{ };
			timer::row_players( "Flags", doors_rules, 6, hits, 3, players, count, flags );

			return pill_is( flags.m_players[ 0 ], "Flags Blue", 370, no_time, false ) &&
			       pill_is( flags.m_players[ 1 ], "Flags Orange", no_time, 360, false );
		}

		// each player's splits compare against the same player's in the PB,
		// the WR, a board run and the best segments.
		bool test_player_comparison( ) {
			// every player's hits and the checkpoints of the PB, a board run and the golds.
			const split_t pb_hits[]{ { "Ground Blue", 141 },   { "Ground Orange", 149 }, { "Portal", 241 },
			                         { "Button Orange", 290 }, { "Flags Orange", 371 },  { "Flags Blue", 374 } };
			const split_t pb[]{ { "Ground", 149 }, { "Portal", 241 }, { "Button Orange", 290 }, { "Flags", 374 } };

			// the board run lacks Blue's flags split, as one read with an older category.
			const split_t board_hits[]{ { "Ground Orange", 130 },
			                            { "Ground Blue", 136 },
			                            { "Portal", 230 },
			                            { "Button Orange", 280 },
			                            { "Flags Orange", 360 } };
			const split_t board[]{
			    { "Ground", 136 }, { "Portal", 230 }, { "Button Orange", 280 }, { "Flags Orange", 360 } };
			const split_t              golds[]{ { "Ground", 140 },    { "Portal", 90 },       { "Button Orange", 45 },
			                                    { "Flags", 80 },      { "Ground Blue", 132 }, { "Ground Orange", 128 },
			                                    { "Flags Blue", 75 }, { "Flags Orange", 70 } };
			timer::comparison_source_t source{ pb, 4, 380, golds, 8, 365, board, 4, pb, 4, no_time };
			source.m_pb_hits             = pb_hits;
			source.m_pb_hit_count        = 6;
			source.m_board_run_hits      = board_hits;
			source.m_board_run_hit_count = 5;

			return compares_runs( source ) && compares_best( source ) && shows_missing_split( source );
		}

		// a row's players: both reached against one reached, a split only
		// one player has, and a solo chamber's split named after a colour,
		// which has none.
		bool test_row_players( ) {
			const split_t compare[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Button Orange", 290 } };
			const timer::live_split_t one[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true } };
			const timer::live_split_t both[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true },
			                                  { { "Ground Orange", 152 }, 152, no_time, 149, false } };

			timer::row_players_t row{ };
			timer::row_players( "Ground", doors_rules, 6, one, 1, compare, 3, row );
			if( !( std::strcmp( row.m_name, "Ground" ) == 0 &&
			       pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			       pill_is( row.m_players[ 1 ], "Ground Orange", no_time, 149, false ) ) )
				return false;

			timer::row_players( "Ground", doors_rules, 6, both, 2, compare, 3, row );
			if( !( pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			       pill_is( row.m_players[ 1 ], "Ground Orange", 152, 149, false ) ) )
				return false;

			// Orange's button: one pill, the row named without the colour.
			timer::row_players( "Button Orange", doors_rules, 6, both, 2, compare, 3, row );
			if( !( std::strcmp( row.m_name, "Button" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			       pill_is( row.m_players[ 1 ], "Button Orange", no_time, 290, false ) ) )
				return false;

			timer::row_players( "Portal", doors_rules, 6, both, 2, compare, 3, row );
			if( !( std::strcmp( row.m_name, "Portal" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			       !row.m_players[ 1 ].m_split[ 0 ] ) )
				return false;

			// Funnel Catapult's "Blue Gel" is a solo split: no pills, its name kept.
			const char*               solo_rules[]{ "Blue Gel", "Exit" };
			const timer::live_split_t solo_hits[]{ { { "Blue Gel", 300 }, 300, no_time, 290, false } };
			timer::row_players( "Blue Gel", solo_rules, 2, solo_hits, 1, nullptr, 0, row );

			return std::strcmp( row.m_name, "Blue Gel" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			       !row.m_players[ 1 ].m_split[ 0 ];
		}

		// a segment's ticks, or -2 when there is none of that name.
		std::int32_t segment_named( const split_t* segments, std::size_t count, const char* name ) {
			std::int32_t found = -2;

			for( std::size_t index = 0; index < count; ++index ) {
				if( std::strcmp( segments[ index ].m_name, name ) == 0 )
					found = segments[ index ].m_ticks;
			}

			return found;
		}

		// a player's own segment starts at the last checkpoint both passed,
		// whoever got to the pair first; a solo chamber's colour-named split
		// keeps the segment from the split before.
		bool test_player_segments( ) {
			// the same pair hit in both orders.
			constexpr split_t blue_first[]{ { "Ground Blue", 141 },
			                                { "Ground Orange", 149 },
			                                { "Portal", 241 },
			                                { "Flags Orange", 371 },
			                                { "Flags Blue", 374 } };
			constexpr split_t orange_first[]{ { "Ground Orange", 120 }, { "Ground Blue", 139 }, { "Portal", 230 } };
			if( !( player_segment_start( blue_first, 5, 1 ) == 0 && player_segment_start( blue_first, 5, 3 ) == 241 &&
			       player_segment_start( blue_first, 5, 4 ) == 241 &&
			       player_segment_start( orange_first, 3, 1 ) == 0 ) )
				return false;

			// each player's segments of the run.
			split_t           segments[ max_run_segments ]{ };
			const split_t     finish{ "End", 380 };
			const std::size_t count = run_segments( blue_first, 5, finish, segments, max_run_segments );
			if( !( count == 8 && segment_named( segments, count, "Ground Blue" ) == 141 &&
			       segment_named( segments, count, "Ground Orange" ) == 149 &&
			       segment_named( segments, count, "Flags Orange" ) == 130 &&
			       segment_named( segments, count, "Flags Blue" ) == 133 ) )
				return false;

			// "Blue Gel" has no partner: a checkpoint of its own, once.
			constexpr split_t solo[]{ { "Entry", 100 }, { "Blue Gel", 250 }, { "Exit", 400 } };
			const std::size_t solo_count = run_segments( solo, 3, split_t{ "End", 420 }, segments, max_run_segments );

			return solo_count == 4 && std::strcmp( segments[ 1 ].m_name, "Blue Gel" ) == 0 &&
			       segments[ 1 ].m_ticks == 150 && player_segment_start( solo, 3, 2 ) == 250;
		}

		bool live_is( const timer::live_split_t& live, const char* name, std::int32_t ticks, std::int32_t segment ) {
			return std::strcmp( live.m_split.m_name, name ) == 0 && live.m_split.m_ticks == ticks &&
			       live.m_segment == segment;
		}

		// a run played here: Blue first at the ground, Orange first at the flags.
		bool merges_pairs( rig_t& rig, const char* folder ) {
			constexpr split_t hits[]{ { "Ground Blue", 141 },
			                          { "Ground Orange", 149 },
			                          { "Portal", 241 },
			                          { "Flags Orange", 371 },
			                          { "Flags Blue", 374 } };

			// play the run.
			rig.start( 1000 );

			for( const split_t& hit : hits )
				rig.m_timer.split( hit.m_name, 1000 + hit.m_ticks );

			// five hits make three checkpoints.
			if( !( rig.m_timer.split_count( ) == 5 && rig.m_timer.checkpoint_count( ) == 3 &&
			       live_is( rig.m_timer.checkpoints( )[ 0 ], "Ground", 149, 149 ) &&
			       live_is( rig.m_timer.checkpoints( )[ 1 ], "Portal", 241, 92 ) &&
			       live_is( rig.m_timer.checkpoints( )[ 2 ], "Flags", 374, 133 ) ) )
				return false;

			// finished, the sum of best is the run.
			rig.stop( 1374, 374, true );
			if( !( rig.m_timer.chamber_sum_of_best( ) == 374 ) )
				return false;

			return rig.flush( folder );
		}

		// the next attempt is a host's, followed; each player compares against the same player
		// in the PB.
		bool follows_host( rig_t& rig ) {
			if( !( rig.m_timer.follow_start( 3000 ) && rig.m_timer.compare_split_count( ) == 3 &&
			       rig.m_timer.compare_splits( )[ 2 ].m_ticks == 374 && rig.m_timer.chamber_sum_of_best( ) == 374 &&
			       rig.m_timer.follow_split( "Ground Orange", 120 ) &&
			       rig.m_timer.follow_split( "Ground Blue", 139 ) ) )
				return false;

			if( !( rig.m_timer.checkpoint_count( ) == 1 &&
			       live_is( rig.m_timer.checkpoints( )[ 0 ], "Ground", 139, 139 ) &&
			       rig.m_timer.checkpoints( )[ 0 ].m_pb_delta == -10 && rig.m_timer.checkpoints( )[ 0 ].m_new_gold &&
			       rig.m_timer.chamber_sum_of_best( ) == 364 ) )
				return false;

			// each player against the same player in the PB, with their own
			// golds: each beats theirs at the ground, Orange arriving first.
			timer::row_players_t ground{ };
			rig.m_timer.players( "Ground", ground );

			return pill_is( ground.m_players[ 0 ], "Ground Blue", 139, 141, true ) &&
			       pill_is( ground.m_players[ 1 ], "Ground Orange", 120, 149, true ) &&
			       rig.m_timer.compare_player_count( ) == 4;
		}

		// a coop pair of splits is one checkpoint at the later hit: for
		// a run played here in both orders, compared against its PB, and for a
		// guest that gets the host's splits by name.
		bool test_timer_checkpoints( ) {
			TempFolder folder{ "timer_checkpoints" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "mp_coop_doors" );

			return merges_pairs( rig, folder.path( ) ) && follows_host( rig );
		}

		bool player_pill_is( const timer::player_pill_t& player, const char* split, std::int32_t ticks,
		                     std::int32_t compare ) {
			return std::strcmp( player.m_split, split ) == 0 && player.m_ticks == ticks && player.m_compare == compare;
		}

		// the demo's run, Orange first at the ground and ahead of the PB; a seek back takes its
		// splits back, one ahead again.
		bool follows_demo( rig_t& rig ) {
			// watch the demo.
			constexpr split_t    run[]{ { "Ground Orange", 120 }, { "Ground Blue", 139 }, { "Portal", 230 } };
			timer::watched_run_t watched{ 0, 290, run, 3 };
			if( !( rig.m_timer.watch( "mp_coop_doors" ) && rig.m_timer.set_watched_run( watched ) &&
			       rig.m_timer.pb_ticks( ) == 300 ) )
				return false;

			// Orange is at the ground, Blue is not yet.
			rig.m_state.m_demo_playback = true;
			rig.frame( 5000 );
			rig.frame( 5130 );
			timer::row_players_t ground{ };
			rig.m_timer.players( "Ground", ground );
			if( !( rig.m_timer.split_count( ) == 1 && rig.m_timer.checkpoint_count( ) == 0 &&
			       player_pill_is( ground.m_players[ 0 ], "Ground Blue", no_time, 141 ) &&
			       player_pill_is( ground.m_players[ 1 ], "Ground Orange", 120, 149 ) ) )
				return false;

			// both, and the portal.
			rig.frame( 5240 );
			rig.m_timer.players( "Ground", ground );
			if( !( rig.m_timer.checkpoint_count( ) == 2 && rig.m_timer.checkpoints( )[ 0 ].m_pb_delta == -10 &&
			       rig.m_timer.checkpoints( )[ 1 ].m_pb_delta == -11 &&
			       player_pill_is( ground.m_players[ 0 ], "Ground Blue", 139, 141 ) &&
			       player_pill_is( ground.m_players[ 1 ], "Ground Orange", 120, 149 ) ) )
				return false;

			// back and ahead again.
			rig.frame( 5100 );
			if( !( rig.m_timer.split_count( ) == 0 && rig.m_timer.checkpoint_count( ) == 0 ) )
				return false;

			rig.frame( 5300 );

			return rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 290 &&
			       rig.m_timer.checkpoint_count( ) == 2 && !rig.m_timer.counts( );
		}

		// a watched coop demo compares like a live attempt: rows against the PB and a pill per player,
		// taken back by a seek back.
		bool test_timer_watched_coop( ) {
			TempFolder folder{ "timer_watched_coop" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "mp_coop_doors" );

			// the PB: Blue first at the ground.
			constexpr split_t pb[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Portal", 241 } };
			rig.start( 1000 );

			for( const split_t& hit : pb )
				rig.m_timer.split( hit.m_name, 1000 + hit.m_ticks );

			rig.stop( 1300, 300, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			return follows_demo( rig );
		}

		constexpr test_t tests[]{
		    { "timer checkpoints", test_timer_checkpoints },
		    { "timer watched coop demo", test_timer_watched_coop },
		    { "timer player comparison", test_player_comparison },
		    { "timer row players", test_row_players },
		    { "timer player segments", test_player_segments },
		    { "timer coop pause", test_timer_coop_pause },
		    { "timer format", test_format },
		    { "ticks to centiseconds", test_ticks_to_centiseconds },
		    { "timer comparisons", test_comparisons },
		    { "timer golds sum", test_golds_sum },
		    { "timer sum of best", test_timer_sum_of_best },
		    { "timer route sum", test_route_sum },
		    { "timer fold golds", test_fold_golds },
		    { "timer route from the split set", test_timer_route_from_set },
		    { "timer practice golds", test_timer_practice_golds },
		    { "timer practice shows no golds", test_timer_practice_shows_no_golds },
		    { "timer run", test_timer_run },
		    { "timer endings", test_timer_endings },
		    { "timer legality", test_timer_legality },
		    { "timer history", test_timer_history },
		    { "timer lifecycle", test_timer_lifecycle },
		    { "timer events", test_timer_events },
		    { "timer board pb", test_timer_board_pb },
		    { "timer own board run", test_timer_own_board_run },
		    { "timer map change", test_timer_map_change },
		    { "timer build comparison", test_build_comparison },
		    { "timer comparison setting", test_timer_comparison_setting },
		    { "timer match path", test_match_path },
		    { "timer pace", test_timer_pace },
		    { "timer watch", test_timer_watch },
		    { "timer snapshot", test_timer_snapshot },
		};
	}

	// timer tests go here, in this file only.
	test_table_t timer_tests( ) noexcept {
		return make_table( tests );
	}
}
