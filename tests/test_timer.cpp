#include "events.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer_test_support.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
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
			volatile float rate     = ticks_per_second;
			const float    interval = 1.0f / rate;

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
			       timer::beats_gold( 270, 280 ) && !timer::beats_gold( 280, 280 ) &&
			       timer::beats_gold( 500, no_time ) && !timer::beats_gold( no_time, 280 );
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
			const split_t segments[]{ { "Ground", 135 }, { "Mid Room", 418 }, { "Stairs", 400 }, { "End Trigger", 54 }, { "Flags", 70 }, { "End", 1 } };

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

			store.import_board( timer::cm_category, { }, { }, { golds.data( ), golds.size( ) } );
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

		// a demo of sp_a1_intro3 in the index.
		void index_demo( Store& store, const std::string& file, std::int64_t recorded_at, bool pb ) {
			demo_t demo{ };
			copy_text( demo.m_file, file );
			copy_text( demo.m_map, "sp_a1_intro3" );
			demo.m_ticks       = 468;
			demo.m_recorded_at = recorded_at;
			demo.m_pb          = pb;
			store.record_demo( demo );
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
			index_demo( rig.m_store, "sp_a1_intro3_20261201-113522_7-80.dem", rig_t::fixed_clock( ), true );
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

		// the history line of sp_a1_intro3, once every queued write has landed.
		std::string history_line( Store& store ) {
			std::string  body;
			std::int64_t fetched_at{ };
			store.cached_response( "flush", body, fetched_at );

			char line[ 512 ]{ };
			timer::format_history( store, "sp_a1_intro3", line, sizeof( line ) );

			return line;
		}

		// the PB demo it names is the chamber's own, also behind 200 resets, and never a run's.
		bool test_timer_history_pb_demo( ) {
			TempFolder folder{ "timer_pb_demo" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			index_demo( store, "fullgame/sp/a_26-08/03_sp_a1_intro3.dem", 1000, true );
			const std::string run_only = history_line( store );

			// the chamber's PB and its demo, then the resets and another run's.
			attempt_t attempt{ };
			copy_text( attempt.m_map, "sp_a1_intro3" );
			copy_text( attempt.m_category, "cm" );
			attempt.m_result = attempt_result_t::finished;
			attempt.m_ticks  = 468;
			store.record_attempt( attempt, nullptr, 0 );
			index_demo( store, "pb.dem", 1001, true );

			for( int reset = 0; reset < 200; ++reset )
				index_demo( store, "reset_" + std::to_string( reset ) + ".dem", 1002 + reset, false );

			index_demo( store, "fullgame/sp/b_25-00/03_sp_a1_intro3.dem", 2000, true );
			const std::string both = history_line( store );

			const bool passed = run_only.find( "PB demo none" ) != std::string::npos &&
			                    both.find( "PB demo pb.dem" ) != std::string::npos;

			if( !passed )
				std::printf( "  %s\n  %s\n", run_only.c_str( ), both.c_str( ) );

			return passed;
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

		constexpr test_t tests[]{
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
		    { "timer history PB demo", test_timer_history_pb_demo },
		    { "timer lifecycle", test_timer_lifecycle },
		    { "timer events", test_timer_events },
		};
	}

	test_table_t timer_tests( ) noexcept {
		return make_table( tests );
	}
}
