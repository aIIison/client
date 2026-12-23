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
			char       small[ 4 ]{ 'x', 'x', 'x', 'x' };
			const bool too_small = timer::format_time( 5708, small, sizeof( small ) ) == 0 && small[ 0 ] == '\0';

			std::int64_t unused{ };
			return formats( timer::format_time, 565, "9.41" ) && formats( timer::format_time, 5708, "1:35.13" ) &&
			       formats( timer::format_time, 223407, "1:02:03.45" ) && formats( timer::format_time, 0, "0.00" ) &&
			       formats( timer::format_time, 3600, "1:00.00" ) && formats( timer::format_time, -60, "-1.00" ) &&
			       formats( timer::format_time, 1, "0.01" ) && formats( timer::format_time, -2, "-0.03" ) &&
			       formats( timer::format_time, no_time, "-" ) && formats_delta( 565, 530, "+0.58" ) &&
			       formats_delta( 557, 565, "-0.13" ) && formats_delta( 565, 565, "0.00" ) &&
			       formats_delta( 6000, 2400, "+1:00.00" ) && formats( timer::format_delta, -3, "-0.05" ) &&
			       formats( timer::format_delta, -4, "-0.06" ) && formats( timer::format_delta, 0, "0.00" ) &&
			       formats( timer::format_delta, no_time, "-" ) && !timer::delta_centiseconds( 565, no_time, unused ) &&
			       too_small;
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

		// the sum of best needs a gold for every split of the route (#647):
		// none, one or two of three leave it unknown, and the best segments
		// comparison's final with it.
		bool test_route_sum( ) {
			const split_t route[]{ { "a", no_time }, { "b", no_time }, { "c", no_time } };
			const split_t golds[]{ { "a", 280 }, { "b", 290 }, { "c", 310 }, { "old name", 5 } };
			bool          partial = timer::sum_of_best( route, 0, golds, 4 ) == no_time &&
			               timer::sum_of_best( nullptr, 0, golds, 4 ) == no_time;

			for( std::size_t known = 0; known < 3; ++known )
				partial = partial && timer::sum_of_best( route, 3, golds, known ) == no_time;

			split_t                          splits[ 4 ]{ };
			std::int32_t                     final_ticks{ };
			const timer::comparison_source_t two{ nullptr, 0, no_time, golds, 2, no_time, nullptr, 0, route, 3 };
			const bool unknown = timer::build_comparison( timer::comparison_t::best_segments, two, splits, 4,
			                                              final_ticks ) == 3 &&
			                     final_ticks == no_time && splits[ 1 ].m_ticks == 570 && splits[ 2 ].m_ticks == no_time;
			const timer::comparison_source_t all{ nullptr, 0, no_time, golds, 4, no_time, nullptr, 0, route, 3 };
			const bool known = timer::build_comparison( timer::comparison_t::best_segments, all, splits, 4,
			                                            final_ticks ) == 3 &&
			                   final_ticks == 880 && splits[ 2 ].m_ticks == 880;

			return partial && unknown && known && timer::sum_of_best( route, 3, golds, 4 ) == 880;
		}

		// the sum of best with an attempt's new golds (#613), with and
		// without history.
		bool test_golds_sum( ) {
			const split_t pb[]{ { "a", 300 }, { "b", 650 }, { "c", no_time } };
			const split_t golds[]{ { "a", 280 }, { "b", 300 } };

			// an attempt: a 290 (not a gold), b 290 (a gold), c 400 (no gold yet).
			timer::live_split_t live[ 3 ]{ { { "a", 290 }, 290, no_time, 280, false },
			                               { { "b", 580 }, 290, no_time, 300, true },
			                               { { "c", 980 }, 400, no_time, no_time, true } };
			const bool          folded = timer::sum_of_best( pb, 2, golds, 2, live, 0 ) == 580 &&
			                    timer::sum_of_best( pb, 2, golds, 2, live, 2 ) == 570 &&
			                    timer::sum_of_best( pb, 3, golds, 2, live, 2 ) == no_time &&
			                    timer::sum_of_best( pb, 3, golds, 2, live, 3 ) == 970;

			// no history: the finished first attempt's segments are the sum of
			// best, and there is no gold before them.
			timer::live_split_t first[ 2 ]{ { { "a", 300 }, 300, no_time, no_time, true },
			                                { { "b", 650 }, 350, no_time, no_time, true } };
			const bool          fresh = timer::finished_sum_of_best( nullptr, 0, first, 2 ) == 650 &&
			                   timer::finished_sum_of_best( nullptr, 0, first, 0 ) == no_time &&
			                   timer::finished_sum_of_best( nullptr, 0, nullptr, 0 ) == no_time &&
			                   first[ 0 ].m_gold == no_time;

			return folded && fresh;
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

			bool install( const char* folder ) {
				m_state.m_interval_per_tick = 1.0f / 60.0f;
				m_state.m_challenge_mode    = true;
				timer::timer_sources_t sources{ &m_events, &m_store, &fixed_clock };
				sources.m_not_legal = []( void* context ) { return static_cast< rig_t* >( context )->m_not_legal; };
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
			const bool running = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 60 &&
			                     rig.m_timer.pb_ticks( ) == no_time;
			const bool first_splits = rig.m_timer.split( "a", 1300 ) && rig.m_timer.split( "b", 1600 ) &&
			                          rig.m_timer.split_count( ) == 2 && rig.m_timer.splits( )[ 1 ].m_segment == 300 &&
			                          rig.m_timer.splits( )[ 0 ].m_new_gold &&
			                          rig.m_timer.splits( )[ 0 ].m_pb_delta == no_time;
			rig.stop( 1900, 900, true );

			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 900 && !rig.m_timer.split( "late", 2000 );
			if( !running || !first_splits || !finished || !rig.flush( folder.path( ) ) )
				return false;

			// second attempt compares against the PB and golds just written.
			rig.start( 3000 );
			const bool compared = rig.m_timer.pb_ticks( ) == 900 && rig.m_timer.pb_split_count( ) == 2 &&
			                      rig.m_timer.pb_splits( )[ 1 ].m_ticks == 600 && rig.m_timer.split( "a", 3250 ) &&
			                      rig.m_timer.splits( )[ 0 ].m_pb_delta == -50 &&
			                      rig.m_timer.splits( )[ 0 ].m_gold == 300 && rig.m_timer.splits( )[ 0 ].m_new_gold &&
			                      rig.m_timer.split( "b", 3600 ) && rig.m_timer.splits( )[ 1 ].m_pb_delta == 0 &&
			                      rig.m_timer.splits( )[ 1 ].m_segment == 350 &&
			                      !rig.m_timer.splits( )[ 1 ].m_new_gold && rig.m_timer.chamber_sum_of_best( ) == 850;

			// a restart ends it as a reset.
			rig.frame( 3700 );
			rig.m_events.dispatch( restart_event_t{ "sp_a2_column_blocker", 3700 } );

			const bool reset = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0;
			if( !compared || !reset || !rig.flush( folder.path( ) ) )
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

		// the chamber's sum of best and each split's time save live (#613):
		// a first attempt with no history, one that doesn't count (its golds
		// never are), and one that sets a gold, which is stored.
		bool test_timer_sum_of_best( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// no history: no sum of best until the finish, whose splits are it.
			rig.start( 1000 );
			const bool empty = rig.m_timer.chamber_sum_of_best( ) == no_time && rig.m_timer.gold_count( ) == 0;
			rig.m_timer.split( "a", 1300 );
			rig.m_timer.split( "b", 1650 );
			const timer::live_split_t* splits = rig.m_timer.splits( );
			const bool first = rig.m_timer.chamber_sum_of_best( ) == no_time && splits[ 1 ].m_new_gold &&
			                   splits[ 1 ].m_gold == no_time;
			rig.stop( 1900, 900, true );

			const bool ended = rig.m_timer.chamber_sum_of_best( ) == 900;
			if( !ended || !rig.flush( folder.path( ) ) )
				return false;

			// cheats on: a faster a is marked, but sets no gold.
			rig.m_not_legal = 1;
			rig.start( 3000 );
			rig.m_timer.split( "a", 3200 );
			const bool cheated = rig.m_timer.gold_count( ) == 2 && splits[ 0 ].m_new_gold &&
			                     rig.m_timer.chamber_sum_of_best( ) == 900;
			rig.stop( 3900, 900, true );
			rig.m_not_legal = 0;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// a counts again at 2.50 (a gold against its 3.00), b 4.00 against
			// its gold 3.50, and the sum of best is 8.50, with the 2.50 from b
			// to the finish (#722). the PB's b is its gold.
			rig.start( 5000 );
			rig.m_timer.split( "a", 5250 );
			rig.m_timer.split( "b", 5650 );
			const split_t* b_gold = timer::find_split( rig.m_timer.golds( ), rig.m_timer.gold_count( ), "b" );
			const bool second = splits[ 0 ].m_new_gold && splits[ 0 ].m_segment == 250 && splits[ 0 ].m_gold == 300 &&
			                    !splits[ 1 ].m_new_gold && splits[ 1 ].m_segment == 400 && splits[ 1 ].m_gold == 350 &&
			                    rig.m_timer.chamber_sum_of_best( ) == 850 && b_gold && b_gold->m_ticks == 350;
			rig.stop( 5900, 900, true );

			if( !rig.flush( folder.path( ) ) )
				return false;

			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds,
			                                                        max_store_splits );

			const bool stored = gold_count == 3 && golds[ 0 ].m_ticks == 250 && golds[ 1 ].m_ticks == 350 &&
			                    std::strcmp( golds[ 2 ].m_name, "Finish" ) == 0 && golds[ 2 ].m_ticks == 250;
			if( !( empty && first && cheated && second && stored ) )
				std::printf( "  empty=%d first=%d cheated=%d second=%d stored=%d\n", empty, first, cheated, second,
				             stored );

			return empty && first && cheated && second && stored;
		}

		// unfinished stops, leaving the level and practice mode all end
		// attempts the right way; a start without a stop is the same attempt
		// counted from zero again (#1384).
		bool test_timer_endings( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			rig.start( 100 );
			rig.stop( 400, 300, false );
			const bool unfinished = rig.m_timer.state( ) == timer::timer_state_t::idle;

			rig.start( 500 );
			rig.start( 700 );
			const bool restarted = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 0;
			rig.frame( 750 );
			const bool rebased = rig.m_timer.ticks( ) == 50;
			rig.frame( 800 );
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 800 } );
			const bool left = rig.m_timer.state( ) == timer::timer_state_t::idle;

			// switching to practice mid-run keeps the run from becoming a PB.
			rig.start( 1000 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.stop( 1100, 100, true );
			const bool practiced = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                       rig.m_timer.ticks( ) == 100 && rig.m_timer.practice( ) && !rig.m_timer.counts( ) &&
			                       !rig.m_timer.saved( );

			// the next run starts clean in run mode and sets the PB.
			rig.start( 2000 );
			rig.stop( 2400, 400, true );

			const bool counted = rig.m_timer.counts( ) && rig.m_timer.saved( );
			if( !unfinished || !restarted || !rebased || !left || !practiced || !counted ||
			    !rig.flush( folder.path( ) ) )
				return false;

			// the practice attempt was never stored (#326).
			chamber_stats_t stats{ };
			return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_attempts == 3 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 400;
		}

		// the player's board run as the golds' baseline (#658): it fills the
		// missing ones, beats slower ones, and leaves faster ones; a split
		// without a time gives none, nor does the one after it.
		bool test_fold_golds( ) {
			const split_t run[]{ { "a", 300 }, { "b", 550 }, { "c", 900 } };
			const split_t gaps[]{ { "a", 290 }, { "b", no_time }, { "c", 800 }, { "d", 900 } };
			const split_t faster[]{ { "a", 310 }, { "b", 500 }, { "c", 900 } };
			split_t       golds[ 4 ]{ { "b", 200 }, { "a", 320 } };

			std::size_t count = timer::fold_golds( nullptr, 0, golds, 2, 4 );
			const bool  none  = count == 2 && golds[ 1 ].m_ticks == 320;
			count             = timer::fold_golds( run, 3, golds, count, 4 );
			const bool full   = count == 3 && golds[ 0 ].m_ticks == 200 && golds[ 1 ].m_ticks == 300 &&
			                  std::strcmp( golds[ 2 ].m_name, "c" ) == 0 && golds[ 2 ].m_ticks == 350;
			count              = timer::fold_golds( gaps, 4, golds, count, 4 );
			const bool partial = count == 4 && golds[ 1 ].m_ticks == 290 && golds[ 2 ].m_ticks == 350 &&
			                     golds[ 3 ].m_ticks == 100;

			// a new PB's faster segment replaces the old one's.
			count              = timer::fold_golds( faster, 3, golds, count, 4 );
			const bool renewed = count == 4 && golds[ 0 ].m_ticks == 190 && golds[ 1 ].m_ticks == 290;

			// against a route (#918): a run without "a" has a "b" segment
			// from the start, over a and b both, which is no gold; nor is the
			// way from its last split to the finish while the route goes on.
			const split_t route[]{ { "a", no_time }, { "b", no_time }, { "c", no_time } };
			const split_t skipped[]{ { "b", 100 }, { "c", 150 } };
			split_t       fresh[ 4 ]{ };
			count            = timer::fold_golds( skipped, 2, fresh, 0, 4, route, 3 );
			const bool spans = count == 1 && std::strcmp( fresh[ 0 ].m_name, "c" ) == 0 && fresh[ 0 ].m_ticks == 50 &&
			                   timer::fold_golds( skipped, 2, fresh, 0, 4 ) == 2;
			const bool routed = timer::route_segment( route, 3, run, 0 ) && timer::route_segment( route, 3, run, 2 ) &&
			                    !timer::route_segment( route, 3, skipped, 0 ) &&
			                    timer::route_segment( route, 3, skipped, 1 ) &&
			                    timer::route_segment( nullptr, 0, skipped, 0 );
			const bool to_end = timer::finish_segment( run, 3, 950, route, 3 ) == 50 &&
			                    timer::finish_segment( run, 2, 950, route, 3 ) == no_time &&
			                    timer::finish_segment( run, 2, 950 ) == 400;

			if( !( none && full && partial && renewed && spans && routed && to_end ) )
				std::printf( "  none=%d full=%d partial=%d renewed=%d spans=%d routed=%d to_end=%d\n", none, full,
				             partial, renewed, spans, routed, to_end );

			return none && full && partial && renewed && spans && routed && to_end;
		}

		// Lasers with best segments for every split (#918): the PB is the
		// player's board run, read with an older category that has no Ground
		// and names its flags otherwise. the sum of best still counts every
		// checkpoint of the chamber's set at its gold, and the board run's
		// segments over two of them (start to Mid Room, End Trigger to the
		// finish) are no golds. it read 15.71 (the board run's three
		// checkpoints and its way to the finish).
		bool test_timer_route_from_set( ) {
			TempFolder              folder{ "timer_route" };
			triggers::trigger_set_t set;
			std::string             error;
			const std::string       text =
			    read_text( fixture_path( "../src/features/triggers/base/mp_coop_laser_2.triggers.json" ) );
			triggers::Matcher matcher;

			if( !triggers::read_set( text.data( ), text.size( ), set, error ) ||
			    !matcher.set( set, true, timer::cm_category ) )
				return false;

			// the golds, the finish's ("End") among them.
			Store                       store;
			const split_t               segments[]{ { "Ground", 135 },     { "Mid Room", 418 }, { "Stairs", 400 },
			                                        { "End Trigger", 54 }, { "Flags", 70 },     { "End", 1 } };
			std::vector< board_gold_t > golds;

			for( const split_t& segment : segments ) {
				board_gold_t gold{ };
				copy_text( gold.m_map, "mp_coop_laser_2" );
				gold.m_segment = segment;
				golds.push_back( gold );
			}

			if( !store.open( folder.path( ) ) )
				return false;

			store.import_board( timer::cm_category, nullptr, 0, nullptr, 0, golds.data( ), golds.size( ) );
			store.close( );

			// the WR's board segments, matched by name: no Ground, no Flags.
			struct own_run_t {
				split_t m_splits[ 5 ];
			};

			own_run_t              own{ { { "Mid Room Blue", 518 },
			                              { "Mid Room Orange", 562 },
			                              { "Stairs", 970 },
			                              { "End Trigger Blue", 1005 },
			                              { "End Trigger Orange", 1026 } } };
			Events                 events;
			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_board_run = []( void* context, const char*, timer::comparison_t comparison,
			                          timer::board_run_t& run ) {
				const auto* board = static_cast< own_run_t* >( context );

				if( comparison != timer::comparison_t::personal_best )
					return false;

				run.m_ticks       = 1097;
				run.m_split_count = run.m_split_capacity < 5 ? run.m_split_capacity : 5;
				for( std::size_t index = 0; index < run.m_split_count; ++index )
					run.m_splits[ index ] = board->m_splits[ index ];

				return true;
			};

			sources.m_triggers = &matcher;
			sources.m_context  = &own;
			timer::Timer timer;

			if( !store.open( folder.path( ) ) || !timer.install( sources ) )
				return false;

			events.dispatch( map_loaded_event_t{ "mp_coop_laser_2" } );
			const split_t* route  = timer.route( );
			const bool     listed = timer.pb_from_board( ) && timer.route_count( ) == 5 &&
			                    std::strcmp( route[ 0 ].m_name, "Ground" ) == 0 && route[ 0 ].m_ticks == no_time &&
			                    std::strcmp( route[ 1 ].m_name, "Mid Room" ) == 0 && route[ 1 ].m_ticks == 562 &&
			                    std::strcmp( route[ 4 ].m_name, "Flags" ) == 0 && route[ 4 ].m_ticks == no_time;
			const bool     summed = timer.chamber_sum_of_best( ) == 1078;
			const split_t* mid    = timer::find_split( timer.golds( ), timer.gold_count( ), "Mid Room" );

			// Mid Room has no segment of its own (Ground has no time); Stairs is
			// 8 ticks slower than its gold.
			const split_t* stairs      = timer::find_split( route, timer.route_count( ), "Stairs" );
			const split_t* stairs_gold = timer::find_split( timer.golds( ), timer.gold_count( ), "Stairs" );
			const bool     kept =
			    mid && mid->m_ticks == 418 && timer::segment_ticks( route, timer.route_count( ), 1 ) == no_time &&
			    stairs && stairs_gold &&
			    timer::segment_ticks( route, timer.route_count( ), static_cast< std::size_t >( stairs - route ) ) -
			            stairs_gold->m_ticks ==
			        8;
			timer.set_comparison( timer::comparison_t::best_segments );
			const bool best = timer.compare_split_count( ) == 5 && timer.compare_splits( )[ 0 ].m_ticks == 135 &&
			                  timer.compare_ticks( ) == 1078;
			timer.remove( );

			if( !( listed && summed && kept && best ) )
				std::printf( "  listed=%d summed=%d (%d) kept=%d best=%d\n", listed, summed,
				             timer.chamber_sum_of_best( ), kept, best );

			return listed && summed && kept && best;
		}

		// a practice attempt (#656) changes no gold, PB or history, however
		// fast; the same attempt in run mode does.
		bool test_timer_practice_golds( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			const auto attempt = [ & ]( std::int32_t start, std::int32_t length, bool finished ) {
				rig.start( start );
				rig.m_timer.split( "a", start + length / 3 );
				rig.m_timer.split( "b", start + length / 2 );
				rig.stop( start + length, length, finished );

				return rig.flush( folder.path( ) );
			};

			const auto stored = [ & ]( std::int32_t pb, std::uint32_t attempts, std::int32_t a, std::int32_t b ) {
				chamber_stats_t stats{ };
				split_t         golds[ max_store_splits ]{ };

				return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_pb_ticks == pb &&
				       stats.m_attempts == attempts &&
				       rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds, max_store_splits ) == 3 &&
				       golds[ 0 ].m_ticks == a && golds[ 1 ].m_ticks == b;
			};

			const bool first = attempt( 1000, 600, true ) && stored( 600, 1, 200, 100 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			const bool practiced = attempt( 2000, 300, true ) && attempt( 3000, 300, false ) &&
			                       stored( 600, 1, 200, 100 );
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );

			const bool counted = attempt( 4000, 300, true ) && stored( 300, 2, 100, 50 );
			if( !( first && practiced && counted ) )
				std::printf( "  first=%d practiced=%d counted=%d\n", first, practiced, counted );

			return first && practiced && counted;
		}

		// practice shows no golds (#1111): a faster segment is no new gold,
		// a split has no gold or time save and there is no sum of best; run
		// mode shows them. the mode an attempt starts in decides, for the
		// whole attempt and until the next one starts.
		bool test_timer_practice_shows_no_golds( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a1_intro3" );

			const auto attempt = [ & ]( std::int32_t start ) {
				rig.start( start );
				rig.m_timer.split( "a", start + 100 );
				rig.m_timer.split( "b", start + 150 );
			};

			const auto shown = [ & ]( ) {
				const timer::live_split_t& a = rig.m_timer.splits( )[ 0 ];
				return rig.m_timer.shows_golds( ) && a.m_gold != no_time &&
				       rig.m_timer.chamber_sum_of_best( ) != no_time;
			};

			const auto hidden = [ & ]( ) {
				const timer::live_split_t& a = rig.m_timer.splits( )[ 0 ];
				return !rig.m_timer.shows_golds( ) && !a.m_new_gold && a.m_gold == no_time &&
				       rig.m_timer.chamber_sum_of_best( ) == no_time;
			};

			const auto to_mode = [ & ]( run_mode_t mode ) {
				rig.m_events.dispatch(
				    mode_changed_event_t{ mode, mode == run_mode_t::run ? run_mode_t::practice : run_mode_t::run } );
			};

			// before any attempt, the mode now decides.
			to_mode( run_mode_t::practice );
			const bool idle_practice = !rig.m_timer.shows_golds( );
			to_mode( run_mode_t::run );
			const bool idle_run = rig.m_timer.shows_golds( );

			// golds 200 and 100 from a run.
			rig.start( 1000 );
			rig.m_timer.split( "a", 1200 );
			rig.m_timer.split( "b", 1300 );
			rig.stop( 1600, 600, true );
			bool ok = rig.flush( folder.path( ) );

			// a faster attempt in practice: hidden while it runs and once it
			// has finished, even back in run mode, and no gold saved.
			to_mode( run_mode_t::practice );
			attempt( 2000 );
			const bool practice = hidden( );
			rig.stop( 2300, 300, true );
			ok                      = ok && rig.flush( folder.path( ) );
			const bool practice_end = hidden( );
			to_mode( run_mode_t::run );
			const bool finished_practice = hidden( );

			// the same in run mode: shown, a new gold.
			attempt( 3000 );
			const bool run = shown( ) && rig.m_timer.splits( )[ 0 ].m_gold == 200 &&
			                 rig.m_timer.splits( )[ 0 ].m_new_gold;
			rig.stop( 3300, 300, false );
			ok = ok && rig.flush( folder.path( ) );

			// to practice mid-attempt: the attempt started in run mode.
			attempt( 4000 );
			to_mode( run_mode_t::practice );
			const bool to_practice = shown( );
			rig.stop( 4300, 300, false );

			// to run mid-attempt: hidden until the next attempt starts.
			attempt( 5000 );
			to_mode( run_mode_t::run );
			const bool to_run = hidden( );
			rig.stop( 5300, 300, false );
			attempt( 6000 );
			const bool next = shown( );
			rig.stop( 6300, 300, false );
			ok = ok && rig.flush( folder.path( ) );

			if( !( ok && idle_practice && idle_run && practice && practice_end && finished_practice && run &&
			       to_practice && to_run && next ) )
				std::printf( "  ok=%d idle=%d,%d practice=%d,%d,%d run=%d to_practice=%d to_run=%d next=%d\n", ok,
				             idle_practice, idle_run, practice, practice_end, finished_practice, run, to_practice,
				             to_run, next );

			return ok && idle_practice && idle_run && practice && practice_end && finished_practice && run &&
			       to_practice && to_run && next;
		}

		// the legality gate (#326): an attempt counts only when the setup was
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
			const bool cheated = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                     rig.m_timer.ticks( ) == 200 && !rig.m_timer.counts( ) && !rig.m_timer.saved( ) &&
			                     rig.m_timer.not_legal( ) == cheats;

			// illegal from the start.
			rig.m_not_legal = timescale;
			rig.start( 400 );
			rig.m_not_legal = 0;
			rig.stop( 500, 100, true );
			const bool from_start = !rig.m_timer.counts( ) && rig.m_timer.not_legal( ) == timescale;

			// illegal only as it ends, with no frame in between.
			rig.start( 600 );
			rig.m_not_legal = cheats | timescale;
			rig.m_events.dispatch( cm_timer_stop_event_t{ 600, 90, true } );
			rig.m_not_legal       = 0;
			const bool at_the_end = !rig.m_timer.counts( ) && rig.m_timer.not_legal( ) == ( cheats | timescale );

			// a legal attempt after them starts clean, counts and is the PB.
			rig.start( 1000 );
			rig.frame( 1100 );
			rig.stop( 1400, 400, true );

			const bool legal = rig.m_timer.counts( ) && rig.m_timer.saved( ) && rig.m_timer.not_legal( ) == 0;
			if( !cheated || !from_start || !at_the_end || !legal || !rig.flush( folder.path( ) ) )
				return false;

			// only the legal attempt is stored; the cheated one's split left no gold.
			chamber_stats_t   stats{ };
			split_t           golds[ max_store_splits ]{ };
			const std::size_t gold_count = rig.m_store.gold_splits( "sp_a1_intro3", timer::cm_category, golds,
			                                                        max_store_splits );

			return rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) && stats.m_attempts == 1 &&
			       stats.m_finished == 1 && stats.m_pb_ticks == 400 && gold_count == 0;
		}

		// p2sr_status's run history line (#354): what the store holds for the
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
			const bool saved = rig.m_timer.saved( );

			// cached_response returns once every queued write has landed.
			std::string  body;
			std::int64_t fetched_at{ };
			rig.m_store.cached_response( "flush", body, fetched_at );

			char              line[ 512 ]{ };
			const std::size_t length = timer::format_history( rig.m_store, "sp_a1_intro3", line, sizeof( line ) );
			const bool        listed = length == std::strlen( line ) &&
			                    std::strcmp( line, "[p2sr]   run history: this session 1 attempt, 1 PB; sp_a1_intro3: "
			                                       "1 attempt, 1 finished, PB 7.80 with 2 splits, "
			                                       "PB demo sp_a1_intro3_20261201-113522_7-80.dem" ) == 0;
			char       session[ 512 ]{ };
			const bool no_map = timer::format_history( rig.m_store, "", session, sizeof( session ) ) > 0 &&
			                    std::strcmp( session, "[p2sr]   run history: this session 1 attempt, 1 PB" ) == 0;
			char       small[ 24 ]{ };
			const bool cut = timer::format_history( rig.m_store, "sp_a1_intro3", small, sizeof( small ) ) ==
			                     sizeof( small ) - 1 &&
			                 small[ sizeof( small ) - 1 ] == '\0';

			// the store goes away: the next finish isn't saved, and the line says why.
			rig.m_store.close( );
			rig.start( 1000 );
			rig.stop( 1400, 400, true );
			char       closed[ 128 ]{ };
			const bool unavailable =
			    !rig.m_timer.saved( ) && rig.m_timer.counts( ) &&
			    timer::format_history( rig.m_store, "sp_a1_intro3", closed, sizeof( closed ) ) > 0 &&
			    std::strcmp( closed, "[p2sr]   run history: unavailable, so no attempt is saved" ) == 0;

			return saved && listed && no_map && cut && unavailable;
		}

		// no events without install, none after remove, and a timer without
		// a store still times.
		bool test_timer_lifecycle( ) {
			Events       events;
			timer::Timer timer;

			if( timer.install( { nullptr, nullptr, nullptr } ) || !timer.install( { &events, nullptr, nullptr } ) ||
			    events.listener_count( event_t::frame ) != 1 )
				return false;

			game_state_t state{ };
			state.m_tick = 10;
			events.dispatch( map_loaded_event_t{ "mp_coop_doors" } );
			events.dispatch( cm_timer_start_event_t{ 10 } );
			state.m_tick = 70;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			const bool timed = timer.ticks( ) == 60 && std::strcmp( timer.map( ), "mp_coop_doors" ) == 0 &&
			                   timer.interval_per_tick( ) == default_interval_per_tick;

			timer.remove( );
			events.dispatch( cm_timer_start_event_t{ 100 } );

			return timed && events.listener_count( event_t::frame ) == 0 &&
			       timer.state( ) == timer::timer_state_t::idle;
		}

		// what a mod sees of the client's timers (#169), as text.
		struct timer_events_t {
			std::string m_seen;

			void listen( Events& events ) {
				events.add_listener< timer_start_event_t >(
				    []( void* context, const timer_start_event_t& event ) {
					    static_cast< timer_events_t* >( context )->add( "start %d %s %s %d",
					                                                    static_cast< int >( event.m_timer ),
					                                                    event.m_map, event.m_category, event.m_tick );
				    },
				    this );
				events.add_listener< timer_split_event_t >(
				    []( void* context, const timer_split_event_t& event ) {
					    static_cast< timer_events_t* >( context )->add(
					        "split %d %s %d %d %d %d", static_cast< int >( event.m_timer ), event.m_name, event.m_index,
					        event.m_ticks, event.m_segment, event.m_trigger ? 1 : 0 );
				    },
				    this );
				events.add_listener< timer_reset_event_t >(
				    []( void* context, const timer_reset_event_t& event ) {
					    static_cast< timer_events_t* >( context )->add(
					        "reset %d %d", static_cast< int >( event.m_timer ), event.m_ticks );
				    },
				    this );
				events.add_listener< timer_finish_event_t >(
				    []( void* context, const timer_finish_event_t& event ) {
					    static_cast< timer_events_t* >( context )->add(
					        "finish %d %d %.2f", static_cast< int >( event.m_timer ), event.m_ticks, event.m_seconds );
				    },
				    this );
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

			if( !timer.install( { &events, nullptr, nullptr } ) )
				return false;

			seen.listen( events );

			events.dispatch( map_loaded_event_t{ "sp_a2_laser_intro" } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			timer.split( "door", 400 );
			state.m_tick = 450;
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( restart_event_t{ "sp_a2_laser_intro", 450 } );
			events.dispatch( cm_timer_start_event_t{ 500 } );
			events.dispatch( cm_timer_stop_event_t{ 1100, 600, true } );

			const char* expected = "start 0 sp_a2_laser_intro cm 100;split 0 door 0 300 300 1;reset 0 350;start 0 "
			                       "sp_a2_laser_intro cm 500;finish 0 600 10.00;";
			if( seen.m_seen != expected ) {
				std::printf( "  saw %s\n", seen.m_seen.c_str( ) );
				return false;
			}

			return true;
		}

		// a better board time (#182) is the PB (#360): with the boards knowing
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
			const bool board = rig.m_timer.pb_ticks( ) == 850 && rig.m_timer.pb_from_board( ) &&
			                   rig.m_timer.pb_split_count( ) == 0 && rig.m_timer.local_pb_ticks( ) == 900;
			rig.stop( 3950, 950, true );

			// a chamber with only a board time.
			rig.load( "sp_a2_laser_intro" );
			rig.start( 5000 );
			const bool only = rig.m_timer.pb_ticks( ) == 700 && rig.m_timer.pb_split_count( ) == 0;
			rig.stop( 5100, 100, false );

			// without the board times, the local PB again.
			rig.m_store.set_board_pbs( timer::cm_category, nullptr, 0 );
			rig.load( "sp_a2_column_blocker" );
			rig.start( 7000 );
			const bool local = rig.m_timer.pb_ticks( ) == 900 && !rig.m_timer.pb_from_board( ) &&
			                   rig.m_timer.pb_split_count( ) == 1;

			return board && only && local;
		}

		// the player's own board run (#360): it is the PB when it beats the
		// local one, with its splits, and the switch comes when the boards
		// answer (their revision moves), mid-attempt too; a slower one leaves
		// the local PB; without the boards the local PB is used.
		bool test_timer_own_board_run( ) {
			TempFolder folder{ "timer" };
			Events     events;
			Store      store;
			struct own_run_t {
				std::int32_t  m_ticks;  // no_time: the boards know no run
				split_t       m_splits[ 2 ];
				std::uint32_t m_revision;
			};

			own_run_t              own{ no_time, { { "a", 280 }, { "b", 560 } }, 1 };
			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_board_run = []( void* context, const char*, timer::comparison_t comparison,
			                          timer::board_run_t& run ) {
				const auto* board = static_cast< own_run_t* >( context );
				if( comparison != timer::comparison_t::personal_best || board->m_ticks == no_time )
					return false;

				run.m_ticks       = board->m_ticks;
				run.m_split_count = run.m_split_capacity < 2 ? run.m_split_capacity : 2;
				for( std::size_t index = 0; index < run.m_split_count; ++index )
					run.m_splits[ index ] = board->m_splits[ index ];

				return true;
			};

			sources.m_board_revision = []( void* context ) { return static_cast< own_run_t* >( context )->m_revision; };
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
			game_state_t state{ };
			const auto   frame = [ & ]( std::int32_t tick ) {
                state.m_tick = tick;
                events.dispatch( frame_event_t{ static_cast< std::uint32_t >( tick ), 0.0f, &state } );
			};

			events.dispatch( cm_timer_start_event_t{ 1000 } );
			timer.split( "a", 1310 );
			const bool local = timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) && timer.compare_ticks( ) == 900 &&
			                   timer.splits( )[ 0 ].m_pb_delta == 10;

			// the board run of 850 arrives mid-attempt: it is the PB, the
			// split taken is measured against its split, and so is the comparison.
			own.m_ticks                = 850;
			own.m_revision             = 2;
			const std::uint32_t before = timer.revision( );
			frame( 1320 );
			const bool board = timer.pb_ticks( ) == 850 && timer.pb_from_board( ) && timer.local_pb_ticks( ) == 900 &&
			                   timer.pb_split_count( ) == 2 && timer.splits( )[ 0 ].m_pb_delta == 30 &&
			                   timer.compare_ticks( ) == 850 && timer.compare_splits( )[ 1 ].m_ticks == 560 &&
			                   timer.revision( ) != before;
			char line[ 300 ];
			timer::format_comparison( timer, line, sizeof( line ) );

			const bool listed =
			    std::strstr( line, "your PB 14.16 from your board run with 2 splits, the client's 15.00" ) != nullptr;
			if( !listed )
				std::printf( "  %s\n", line );

			// a slower board run leaves the local PB; a tie is the same run.
			own.m_ticks    = 950;
			own.m_revision = 3;
			frame( 1330 );
			const bool slower = timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) &&
			                    timer.splits( )[ 0 ].m_pb_delta == 10;
			const bool tie = !timer::board_pb_wins( 900, 900 ) && timer::board_pb_wins( no_time, 900 ) &&
			                 !timer::board_pb_wins( 900, no_time );
			timer.remove( );

			return local && board && listed && slower && tie;
		}

		// a finished attempt's splits stay through a restart of the same
		// chamber and go when another map loads (#250).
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
			const bool kept = rig.m_timer.split_count( ) == 1 && rig.m_timer.compare_split_count( ) == 2 &&
			                  rig.m_timer.pb_split_count( ) == 2 && rig.m_timer.revision( ) == before;

			// a finished attempt, then another map: nothing of it is left.
			rig.start( 5000 );
			rig.m_timer.split( "a", 5300 );
			rig.stop( 5800, 800, true );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.split_count( ) == 1;
			rig.load( "sp_a2_laser_intro" );
			const bool cleared = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.ticks( ) == 0 &&
			                     rig.m_timer.split_count( ) == 0 && rig.m_timer.pb_split_count( ) == 0 &&
			                     rig.m_timer.pb_ticks( ) == no_time && rig.m_timer.compare_split_count( ) == 0 &&
			                     rig.m_timer.compare_ticks( ) == no_time && rig.m_timer.revision( ) != before &&
			                     std::strcmp( rig.m_timer.map( ), "sp_a2_laser_intro" ) == 0;

			// a map change during an attempt ends it as a reset first.
			rig.start( 7000 );
			rig.m_timer.split( "c", 7100 );
			rig.frame( 7200 );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a2_column_blocker" } );
			const bool ended = rig.m_timer.state( ) == timer::timer_state_t::idle && rig.m_timer.split_count( ) == 0;

			if( !rig.flush( folder.path( ) ) )
				return false;

			chamber_stats_t stats{ };

			const bool recorded = rig.m_store.chamber( "sp_a2_laser_intro", timer::cm_category, stats ) &&
			                      stats.m_attempts == 1 && stats.m_finished == 0;
			if( !( kept && finished && cleared && ended && recorded ) )
				std::printf( "  kept=%d finished=%d cleared=%d ended=%d recorded=%d\n", kept, finished, cleared, ended,
				             recorded );

			return kept && finished && cleared && ended && recorded;
		}

		// each comparison's splits and final time from fixed PB splits, golds and a board run.
		bool test_build_comparison( ) {
			const split_t                    pb[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
			const split_t                    golds[]{ { "Entry", 110 }, { "Button", 170 }, { "Exit", 250 } };
			const timer::comparison_source_t source{ pb, 3, 565, golds, 3, 520, nullptr, 0, pb, 3 };
			split_t                          splits[ 4 ]{ };
			std::int32_t                     final_ticks{ };

			const bool personal =
			    timer::build_comparison( timer::comparison_t::personal_best, source, splits, 4, final_ticks ) == 3 &&
			    final_ticks == 565 && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0 && splits[ 1 ].m_ticks == 301;
			const bool best = timer::build_comparison( timer::comparison_t::best_segments, source, splits, 4,
			                                           final_ticks ) == 3 &&
			                  final_ticks == 530 && splits[ 0 ].m_ticks == 110 && splits[ 1 ].m_ticks == 280 &&
			                  splits[ 2 ].m_ticks == 530 && std::strcmp( splits[ 2 ].m_name, "Exit" ) == 0;
			const bool world = timer::build_comparison( timer::comparison_t::world_record, source, splits, 4,
			                                            final_ticks ) == 3 &&
			                   final_ticks == 520 && std::strcmp( splits[ 0 ].m_name, "Entry" ) == 0 &&
			                   splits[ 0 ].m_ticks == no_time && splits[ 2 ].m_ticks == no_time;

			// a missing gold leaves the splits after it, and the final, unknown;
			// a WR without a PB takes the golds' names.
			const split_t                    gap[]{ { "Entry", 110 }, { "Button", no_time }, { "Exit", 250 } };
			const timer::comparison_source_t partial{ nullptr, 0, no_time, gap, 3, no_time, nullptr, 0 };
			const bool missing = timer::build_comparison( timer::comparison_t::best_segments, partial, splits, 4,
			                                              final_ticks ) == 3 &&
			                     final_ticks == no_time && splits[ 0 ].m_ticks == 110 &&
			                     splits[ 1 ].m_ticks == no_time && splits[ 2 ].m_ticks == no_time;
			const bool route = timer::build_comparison( timer::comparison_t::world_record, partial, splits, 4,
			                                            final_ticks ) == 3 &&
			                   final_ticks == no_time && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0;

			// #256: the WR's own splits, from its demo, replace the route's
			// names; its final stays the boards' time.
			const split_t                    wr[]{ { "Entry", 100 }, { "Button", 250 } };
			const timer::comparison_source_t timed{ pb, 3, 565, golds, 3, 520, wr, 2 };
			const bool                       world_splits =
			    timer::build_comparison( timer::comparison_t::world_record, timed, splits, 4, final_ticks ) == 2 &&
			    final_ticks == 520 && std::strcmp( splits[ 1 ].m_name, "Button" ) == 0 && splits[ 0 ].m_ticks == 100 &&
			    splits[ 1 ].m_ticks == 250 &&
			    timer::build_comparison( timer::comparison_t::world_record, timed, splits, 1, final_ticks ) == 1;

			// #304: a chosen board run is built the same way: its replayed
			// splits and its time, or without them its time and "-" splits.
			const split_t                    chosen[]{ { "Entry", 105 }, { "Button", 260 }, { "Exit", 530 } };
			const timer::comparison_source_t picked{ pb, 3, 565, golds, 3, 540, chosen, 3 };
			const bool                       run_splits =
			    timer::build_comparison( timer::comparison_t::board_run, picked, splits, 4, final_ticks ) == 3 &&
			    final_ticks == 540 && splits[ 1 ].m_ticks == 260 && std::strcmp( splits[ 2 ].m_name, "Exit" ) == 0;
			const timer::comparison_source_t unreplayed{ pb, 3, 565, golds, 3, 540, nullptr, 0 };
			const bool run_final = timer::build_comparison( timer::comparison_t::board_run, unreplayed, splits, 4,
			                                                final_ticks ) == 3 &&
			                       final_ticks == 540 && std::strcmp( splits[ 0 ].m_name, "Entry" ) == 0 &&
			                       splits[ 0 ].m_ticks == no_time && splits[ 2 ].m_ticks == no_time;

			// capacity holds, and nothing at all is nothing.
			const bool capped = timer::build_comparison( timer::comparison_t::personal_best, source, splits, 2,
			                                             final_ticks ) == 2 &&
			                    timer::build_comparison( timer::comparison_t::personal_best,
			                                             timer::comparison_source_t{ }, splits, 4, final_ticks ) == 0 &&
			                    final_ticks == 0 &&
			                    timer::build_comparison( timer::comparison_t::best_segments,
			                                             timer::comparison_source_t{ }, splits, 4, final_ticks ) == 0 &&
			                    final_ticks == no_time;

			// ids round-trip; anything else is refused.
			timer::comparison_t named{ };
			const bool ids = timer::comparison_named( "best", named ) && named == timer::comparison_t::best_segments &&
			                 timer::comparison_named( "wr", named ) && named == timer::comparison_t::world_record &&
			                 timer::comparison_named( "run", named ) && named == timer::comparison_t::board_run &&
			                 !timer::comparison_named( "golds", named ) && !timer::comparison_named( nullptr, named ) &&
			                 std::strcmp( timer::comparison_id( timer::comparison_t::personal_best ), "pb" ) == 0 &&
			                 !timer::comparison_id( timer::comparison_t::count );

			return personal && best && world && world_splits && run_splits && run_final && missing && route && capped &&
			       ids;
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

			// the boards: a WR of 800 ticks without splits, and a chosen run
			// of 850 whose splits came from its demo.
			struct board_runs_t {
				std::int32_t m_world_record;
				std::int32_t m_run;
				split_t      m_run_splits[ 2 ];
			};

			board_runs_t board{ 800, 850, { { "a", 280 }, { "b", 610 } } };
			const auto   board_run = []( void* context, const char*, timer::comparison_t comparison,
                                       timer::board_run_t& run ) {
                const auto* runs = static_cast< board_runs_t* >( context );

                if( comparison == timer::comparison_t::personal_best )
                    return false;

                if( comparison == timer::comparison_t::world_record ) {
                    run.m_ticks = runs->m_world_record;
                    copy_text( run.m_label, "Kendal (WR)" );

                    return true;
                }

                run.m_ticks       = runs->m_run;
                run.m_split_count = run.m_split_capacity < 2 ? run.m_split_capacity : 2;
                for( std::size_t index = 0; index < run.m_split_count; ++index )
                    run.m_splits[ index ] = runs->m_run_splits[ index ];

                return true;
			};

			timer::timer_sources_t sources{ &events, &store, nullptr };
			sources.m_config    = &config;
			sources.m_board_run = board_run;
			sources.m_context   = &board;

			// the view's own board downloads (#1211): the same WR, and a board
			// run the timer never gets.
			sources.m_view_board_run = []( void* context, const char*, timer::comparison_t comparison,
			                               timer::board_run_t& run ) {
				if( comparison == timer::comparison_t::personal_best )
					return false;

				run.m_ticks = comparison == timer::comparison_t::world_record
				                  ? static_cast< board_runs_t* >( context )->m_world_record
				                  : 777;

				return true;
			};

			timer::Timer timer;

			if( !timer.install( sources ) )
				return false;

			const setting_id_t    setting = config.find( timer::compare_setting );
			const setting_info_t* info    = config.info( setting );
			const bool            added   = info && info->m_type == setting_type_t::choice &&
			                   info->m_choice_count == timer::comparison_count &&
			                   std::strcmp( info->m_section, "Timer" ) == 0 &&
			                   std::strcmp( config.text( setting ), "pb" ) == 0 &&
			                   timer.comparison( ) == timer::comparison_t::personal_best;

			// a PB with two splits.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro3" } );
			events.dispatch( cm_timer_start_event_t{ 0 } );
			timer.split( "a", 300 );
			timer.split( "b", 600 );
			events.dispatch( cm_timer_stop_event_t{ 900, 900, true } );
			store.close( );

			if( !store.open( folder.path( ) ) )
				return false;

			// the console's pick goes through the setting, and reloads at once.
			char                line[ 300 ]{ };
			const std::uint32_t before = timer.revision( );
			const bool          picked = timer::compare_command( timer, "best", line, sizeof( line ) ) &&
			                    std::strcmp( config.text( setting ), "best" ) == 0 &&
			                    timer.comparison( ) == timer::comparison_t::best_segments &&
			                    timer.revision( ) != before;
			const bool refused = !timer::compare_command( timer, "golds", line, sizeof( line ) ) &&
			                     std::strstr( line, "unknown" ) && std::strstr( line, "run" ) &&
			                     timer.comparison( ) == timer::comparison_t::best_segments;

			// the next attempt compares against the golds added up; the PB is still the PB.
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			const bool best = timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 1 ].m_ticks == 600 &&
			                  timer.compare_ticks( ) == 900 && timer.pb_ticks( ) == 900;

			// switched mid-attempt: the WR now, with no split times.
			const bool world = config.set_text( setting, "wr" ) &&
			                   timer.comparison( ) == timer::comparison_t::world_record &&
			                   timer.compare_ticks( ) == 800 && timer.compare_split_count( ) == 2 &&
			                   timer.compare_splits( )[ 0 ].m_ticks == no_time && timer.pb_split_count( ) == 2;

			const bool status =
			    timer::format_comparison( timer, line, sizeof( line ) ) > 0 &&
			    std::strcmp(
			        line,
			        "[p2sr] compare: wr (Kendal (WR)) on sp_a1_intro3, 2 splits, final 13.33, path 0 points, pace -; "
			        "this attempt 0 splits; your PB 15.00 from the client with 2 splits, the client's 15.00" ) == 0 &&
			    std::strcmp( timer.compare_label( ), "Kendal (WR)" ) == 0;
			if( !status )
				std::printf( "  status: %s\n", line );

			// the chosen board run, from the console: its splits and its time.
			const bool run = timer::compare_command( timer, "run", line, sizeof( line ) ) &&
			                 std::strcmp( config.text( setting ), "run" ) == 0 &&
			                 timer.comparison( ) == timer::comparison_t::board_run && timer.compare_ticks( ) == 850 &&
			                 timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 0 ].m_ticks == 280 &&
			                 timer.compare_splits( )[ 1 ].m_ticks == 610;

			// any comparison, built without picking it (#1211): the finish
			// screen's Splits tab shows the one picked there.
			split_t      other[ max_store_splits ]{ };
			std::int32_t other_ticks{ };
			const bool   unpicked = timer.comparison_splits( timer::comparison_t::world_record, other, max_store_splits,
			                                                 other_ticks ) == 2 &&
			                      other_ticks == 800 && other[ 0 ].m_ticks == no_time &&
			                      timer.comparison_splits( timer::comparison_t::personal_best, other, max_store_splits,
			                                               other_ticks ) == 2 &&
			                      other_ticks == 900 && other[ 1 ].m_ticks == 600 &&
			                      timer.comparison( ) == timer::comparison_t::board_run &&
			                      timer.compare_ticks( ) == 850 && std::strcmp( config.text( setting ), "run" ) == 0;

			// best segments: at each split the golds up to it added up (300 + 300),
			// so its delta is against the gold pace; a board run from the
			// view's downloads, never the timer's.
			const std::size_t gold_count = timer.comparison_splits( timer::comparison_t::best_segments, other,
			                                                        max_store_splits, other_ticks );

			const bool golds = gold_count == 2 && other[ 0 ].m_ticks == 300 && other[ 1 ].m_ticks == 600 &&
			                   other_ticks == 900;
			if( !golds )
				std::printf( "  golds: %zu %d %d %d\n", gold_count, other[ 0 ].m_ticks, other[ 1 ].m_ticks,
				             other_ticks );

			const bool viewed = timer.comparison_splits( timer::comparison_t::board_run, other, max_store_splits,
			                                             other_ticks ) == 2 &&
			                    other_ticks == 777 && other[ 0 ].m_ticks == no_time && timer.compare_ticks( ) == 850;

			// p2sr_compare lists the attempt's splits against the run's.
			events.dispatch( cm_timer_start_event_t{ 3000 } );
			timer.split( "a", 3300 );
			timer.split( "c", 3400 );
			const bool listed = timer::format_attempt_splits( timer, line, sizeof( line ) ) > 0 &&
			                    text_is( line, "[p2sr] compare: a 5.00 (+0.34), c 6.66 (-)" );

			// the config refuses a value that isn't an entry, so the comparison stays.
			const bool kept = !config.set_text( setting, "golds" ) &&
			                  timer.comparison( ) == timer::comparison_t::board_run;

			// removed, it no longer listens to the setting.
			timer.remove( );
			const bool removed = config.set_text( setting, "pb" ) &&
			                     timer.comparison( ) == timer::comparison_t::board_run;

			return added && picked && refused && best && world && status && run && unpicked && golds && viewed &&
			       listed && kept && removed;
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
			const bool        first = timer::match_path( path.data( ), count, { 98.0f, 5.0f, 0.0f }, count ) == 10;
			const bool        on    = timer::match_path( path.data( ), count, { 131.0f, 0.0f, 0.0f }, 10 ) == 13;
			const bool        back  = timer::match_path( path.data( ), count, { 100.0f, 0.0f, 0.0f }, 48 ) == 50 &&
			                  timer::match_path( path.data( ), count, { 100.0f, 0.0f, 0.0f }, 9 ) == 10;
			const bool far = timer::match_path( path.data( ), count, { 100.0f, 500.0f, 0.0f }, 10 ) == count &&
			                 timer::match_path( nullptr, 0, { }, 0 ) == 0;

			// a hint the player left behind: the whole path is searched again.
			const bool lost = timer::match_path( path.data( ), count, { 290.0f, 0.0f, 0.0f }, 0 ) == 29;

			return first && on && back && far && lost;
		}

		// against a board run with a path and no splits, the timer's pace
		// says how far behind or ahead of the run the player is where they
		// are; a new attempt starts it again; the HUD's label names the run.
		bool test_timer_pace( ) {
			Events events;
			struct path_run_t {
				std::vector< timer::path_point_t > m_path;
				std::uint32_t                      m_revision;
			};

			path_run_t             board{ out_and_back( ), 1 };
			timer::timer_sources_t sources{ &events, nullptr, nullptr };
			sources.m_board_run = []( void* context, const char*, timer::comparison_t comparison,
			                          timer::board_run_t& run ) {
				const auto* board = static_cast< path_run_t* >( context );

				if( comparison == timer::comparison_t::personal_best )
					return false;

				run.m_ticks = 120;
				copy_text( run.m_label, "Rex (#2)" );

				if( board->m_revision < 2 )
					return true;

				run.m_path_count = board->m_path.size( ) < run.m_path_capacity ? board->m_path.size( )
				                                                               : run.m_path_capacity;
				for( std::size_t index = 0; index < run.m_path_count; ++index )
					run.m_path[ index ] = board->m_path[ index ];

				return true;
			};

			sources.m_board_revision = []( void* context ) {
				return static_cast< path_run_t* >( context )->m_revision;
			};

			sources.m_context = &board;
			timer::Timer timer;

			if( !timer.install( sources ) )
				return false;

			timer.set_comparison( timer::comparison_t::board_run );
			events.dispatch( map_loaded_event_t{ "sp_a2_ricochet" } );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			game_state_t state{ };
			state.m_player.m_known = true;
			const auto frame       = [ & ]( std::int32_t tick, float x ) {
                state.m_tick                  = tick;
                state.m_player.m_position.m_x = x;
                events.dispatch( frame_event_t{ static_cast< std::uint32_t >( tick ), 0.0f, &state } );
			};

			// no path yet: no pace, but the run is named.
			frame( 1010, 50.0f );
			const bool none = timer.pace( ) == no_time && timer.compare_path_count( ) == 0 &&
			                  text_is( timer.compare_label( ), "Rex (#2)" ) && timer.compare_ticks( ) == 120;

			// the path arrives: the timer asks again by itself.
			board.m_revision = 2;
			frame( 1020, 50.0f );
			const bool loaded = timer.compare_path_count( ) == 61;

			// at x 100, the run was there at tick 20: 40 ticks in, 20 behind.
			frame( 1040, 100.0f );
			const bool behind = timer.pace( ) == 20;

			// standing still there falls further behind.
			frame( 1046, 100.0f );
			const bool still = timer.pace( ) == 26;

			// on the way back at x 200 (the run: tick 80) at 70 ticks in: 10 ahead.
			frame( 1050, 300.0f );
			frame( 1070, 200.0f );
			const bool ahead = timer.pace( ) == -10;

			// off the route: the pace holds.
			state.m_player.m_position.m_y = 900.0f;
			frame( 1080, 200.0f );
			const bool held               = timer.pace( ) == -10;
			state.m_player.m_position.m_y = 0.0f;

			// a new attempt starts from the run's first point again.
			events.dispatch( cm_timer_stop_event_t{ 1990, 990, false } );
			events.dispatch( cm_timer_start_event_t{ 2000 } );
			const bool again = timer.pace( ) == no_time;
			frame( 2010, 100.0f );
			const bool restarted = timer.pace( ) == -10;

			char line[ 300 ];
			timer::format_comparison( timer, line, sizeof( line ) );

			const bool listed = std::strstr( line, "run (Rex (#2))" ) &&
			                    std::strstr( line, "path 61 points, pace -0.16" );
			if( !listed )
				std::printf( "  %s\n", line );

			timer.remove( );
			return none && loaded && behind && still && ahead && held && again && restarted && listed;
		}

		// a watched challenge mode demo (#530): the run follows the demo's own
		// ticks forward, through a seek back (which stops playback and loads
		// the map again), at 2x and paused, against the chamber's PB, and
		// none of it is stored or sent as a timer event.
		// an instant savestate keeps the attempt (#619): loading it brings
		// back its state and splits, the timer runs on from the game's
		// restored tick, and the attempt is practice from then on, so it is
		// never stored. a snapshot of another map changes nothing.
		bool test_timer_snapshot( ) {
			TempFolder folder{ "timer" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "sp_a2_column_blocker" );

			rig.start( 1000 );
			rig.frame( 1300 );
			timer::timer_snapshot_t saved{ };
			const bool              split_a = rig.m_timer.split( "a", 1300 );
			rig.frame( 1400 );
			rig.m_timer.save_state( saved );

			// played on past a split to the end: a stored finish.
			const bool played = rig.m_timer.split( "b", 1600 );
			rig.stop( 1900, 900, true );

			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.counts( );
			if( !split_a || !played || !finished || !rig.flush( folder.path( ) ) )
				return false;

			// loaded: running again with one split, at the saved time.
			const bool restored = rig.m_timer.restore_state( saved ) &&
			                      rig.m_timer.state( ) == timer::timer_state_t::running &&
			                      rig.m_timer.split_count( ) == 1 && rig.m_timer.ticks( ) == 400 &&
			                      rig.m_timer.practice( ) && !rig.m_timer.counts( );
			rig.frame( 1450 );
			const bool runs_on = rig.m_timer.ticks( ) == 450 && rig.m_timer.split( "b", 1700 ) &&
			                     rig.m_timer.split_count( ) == 2 && rig.m_timer.splits( )[ 1 ].m_split.m_ticks == 700 &&
			                     rig.m_timer.splits( )[ 1 ].m_segment == 400;
			rig.stop( 1950, 950, true );

			if( !restored || !runs_on || !rig.flush( folder.path( ) ) )
				return false;

			// only the first finish was stored, and the PB is still its time.
			chamber_stats_t stats{ };
			const bool      stored = rig.m_store.chamber( "sp_a2_column_blocker", timer::cm_category, stats ) &&
			                    stats.m_attempts == 1 && stats.m_finished == 1 && stats.m_pb_ticks == 900;

			// another map's snapshot is refused and nothing changes.
			rig.load( "sp_a2_laser_intro" );
			const bool other_map = !rig.m_timer.restore_state( saved ) &&
			                       rig.m_timer.state( ) == timer::timer_state_t::idle &&
			                       rig.m_timer.split_count( ) == 0;
			const timer::timer_snapshot_t never{ };

			return stored && other_map && !rig.m_timer.restore_state( never );
		}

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

			timer_events_t seen;
			seen.listen( rig.m_events );

			// the demo plays from the menu: its map loads, then playback. the
			// run was 5 ticks in at the demo's first tick and finished at 850.
			const split_t splits[]{ { "a", 290 }, { "b", 590 } };
			const bool    armed = rig.m_timer.watch( "sp_a1_intro3" ) && rig.m_timer.watching( ) &&
			                   rig.m_timer.state( ) == timer::timer_state_t::idle &&
			                   rig.m_timer.set_watched_run( { 5, 850, splits, 2 } ) && rig.m_timer.pb_ticks( ) == 900 &&
			                   !rig.m_timer.counts( );
			rig.m_state.m_challenge_mode = false;
			rig.m_state.m_loading        = true;
			rig.frame( 0 );
			rig.load( "sp_a1_intro3" );
			rig.m_state.m_loading       = false;
			rig.m_state.m_demo_playback = true;
			rig.frame( 5000 );
			const bool first = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 5 &&
			                   rig.m_timer.split_count( ) == 0;

			// forward: a is reached at the demo's tick, 10 ticks ahead of the PB.
			rig.frame( 5284 );
			const bool before_a = rig.m_timer.ticks( ) == 289 && rig.m_timer.split_count( ) == 0;
			rig.frame( 5285 );
			const bool at_a = rig.m_timer.ticks( ) == 290 && rig.m_timer.split_count( ) == 1 &&
			                  rig.m_timer.splits( )[ 0 ].m_pb_delta == -10 &&
			                  std::strcmp( rig.m_timer.splits( )[ 0 ].m_split.m_name, "a" ) == 0 &&
			                  !rig.m_timer.split( "live", 5290 );
			rig.frame( 5400 );

			// a seek back: playback stops, the map loads again, and the demo
			// resumes at an earlier tick of its own.
			rig.m_state.m_demo_playback = false;
			rig.m_events.dispatch( level_end_event_t{ "sp_a1_intro3", 5400 } );

			for( std::int32_t frame = 0; frame < 20; ++frame )
				rig.frame( 5400 );

			rig.m_state.m_loading = true;
			rig.frame( 5400 );
			rig.load( "sp_a1_intro3" );
			rig.m_state.m_loading       = false;
			rig.m_state.m_demo_playback = true;
			rig.frame( 5100 );
			const bool rewound = rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			                     rig.m_timer.ticks( ) == 105 && rig.m_timer.split_count( ) == 0;

			// 2x: two ticks a frame; both splits come at their own times.
			std::int32_t tick = 5100;
			while( tick < 5590 ) {
				tick += 2;
				rig.frame( tick );
			}

			const bool doubled = rig.m_timer.ticks( ) == 595 && rig.m_timer.split_count( ) == 2 &&
			                     rig.m_timer.splits( )[ 0 ].m_split.m_ticks == 290 &&
			                     rig.m_timer.splits( )[ 1 ].m_split.m_ticks == 590 &&
			                     rig.m_timer.splits( )[ 1 ].m_segment == 300 &&
			                     rig.m_timer.splits( )[ 1 ].m_pb_delta == -10;

			// paused: the tick holds and so does the run.
			rig.frame( tick );
			rig.frame( tick );
			const bool paused = rig.m_timer.ticks( ) == 595 && rig.m_timer.split_count( ) == 2;

			// the demo's last frames (#918): it stops on its last tick without
			// showing it, and a frame can show every second tick, so the run
			// is finished from two ticks before its end.
			rig.frame( 5842 );
			const bool last = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 847;
			rig.frame( 5843 );
			const bool ended_on_time = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                           rig.m_timer.ticks( ) == 850;

			// the finish holds the final time; a seek back from it runs again.
			rig.frame( 6000 );
			const bool finished = rig.m_timer.state( ) == timer::timer_state_t::finished &&
			                      rig.m_timer.ticks( ) == 850 && rig.m_timer.split_count( ) == 2;
			rig.frame( 5200 );
			const bool again = rig.m_timer.state( ) == timer::timer_state_t::running && rig.m_timer.ticks( ) == 205 &&
			                   rig.m_timer.split_count( ) == 0;

			// the demo ends: the game is at its menu, and the watch ends.
			rig.m_state.m_demo_playback = false;
			rig.m_state.m_map[ 0 ]      = '\0';

			for( std::int32_t frame = 0; frame <= timer::watch_gap_frames; ++frame )
				rig.frame( 5200 );

			const bool ended = !rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::idle &&
			                   rig.m_timer.split_count( ) == 0;

			// nothing was stored or announced: still the one attempt and its PB.
			chamber_stats_t stats{ };
			const bool      stored = rig.flush( folder.path( ) ) &&
			                    rig.m_store.chamber( "sp_a1_intro3", timer::cm_category, stats ) &&
			                    stats.m_attempts == 1 && stats.m_pb_ticks == 900;
			const bool quiet = seen.m_seen.empty( );

			// a live attempt ends a watch at once.
			rig.m_timer.watch( "sp_a1_intro3" );
			rig.m_state.m_demo_playback = true;
			rig.frame( 9000 );
			rig.m_state.m_demo_playback = false;
			rig.start( 9100 );
			const bool live = !rig.m_timer.watching( ) && rig.m_timer.state( ) == timer::timer_state_t::running &&
			                  rig.m_timer.ticks( ) == 0;

			const bool end = last && ended_on_time;
			if( !( armed && first && before_a && at_a && rewound && doubled && paused && end && finished && again &&
			       ended && stored && quiet && live ) )
				std::printf( "  armed=%d first=%d before_a=%d at_a=%d rewound=%d doubled=%d paused=%d end=%d "
				             "finished=%d again=%d ended=%d stored=%d quiet=%d live=%d ticks=%d events=%s\n",
				             armed, first, before_a, at_a, rewound, doubled, paused, end, finished, again, ended,
				             stored, quiet, live, rig.m_timer.ticks( ), seen.m_seen.c_str( ) );

			return armed && first && before_a && at_a && rewound && doubled && paused && end && finished && again &&
			       ended && stored && quiet && live;
		}

		// the coop spawn fix's hold (#624, fix 4): the host's server pauses,
		// its tick stands still and the game's timer counts nothing. the
		// timer counts the server's ticks from the CM timer's start and keeps
		// no time across the pause, so the game's count going back to zero
		// during it (the CM timer lower after the pause than before) times
		// the attempt from the new count with nothing from before, without
		// a stop (#1384), and without one the attempt carries on as if
		// there was no pause.
		bool test_timer_coop_pause( ) {
			constexpr float interval = 1.0f / 60.0f;
			const auto      attempt  = []( bool reset, std::int32_t& ticks, std::int32_t& game_ticks, bool& running,
                                     std::int32_t& resets ) {
                TempFolder     folder{ "timer" };
                rig_t          rig;
                CmTimerTracker game;

                if( !rig.install( folder.path( ) ) )
                    return false;
                rig.load( "mp_coop_doors" );

                // the engine bridge: one sample per simulated server tick.
                std::int32_t base = 1000;
                const auto   tick = [ & ]( std::int32_t at ) {
                    const cm_timer_change_t change = game.sample( true, static_cast< float >( at - base ) * interval,
					                                                      at, interval );

                    rig.frame( at );

                    if( change.m_stopped ) {
                        rig.m_events.dispatch(
                            cm_timer_stop_event_t{ change.m_stop_tick, change.m_ticks, change.m_finished } );
                        ++resets;
                    }

                    if( change.m_started )
                        rig.m_events.dispatch( cm_timer_start_event_t{ change.m_start_tick } );
                };

                for( std::int32_t at = 1000; at <= 1100; ++at )
                    tick( at );

                // the hold: frames go on, the server's tick doesn't.
                for( int frame = 0; frame < 300; ++frame )
                    rig.frame( 1100 );

                // the game counted from zero again during the pause.
                if( reset )
                    base = 1100;

                for( std::int32_t at = 1101; at <= 1160; ++at )
                    tick( at );

                ticks      = rig.m_timer.ticks( );
                game_ticks = ticks_from_seconds( static_cast< float >( 1160 - base ) * interval, interval );
                running    = rig.m_timer.state( ) == timer::timer_state_t::running;

                return true;
			};

			std::int32_t ticks{ }, game_ticks{ }, resets{ };
			bool         running{ };
			const bool   carried_on = attempt( false, ticks, game_ticks, running, resets ) && running && ticks == 160 &&
			                        game_ticks == 160 && resets == 0;
			resets               = 0;
			const bool restarted = attempt( true, ticks, game_ticks, running, resets ) && running && ticks == 60 &&
			                       game_ticks == 60 && resets == 0;

			return carried_on && restarted;
		}

		// Doors as a coop chamber's trigger set has it, with a button only
		// Orange presses (#1101).
		constexpr const char* doors_rules[]{ "Ground Blue",   "Ground Orange", "Portal",
		                                     "Button Orange", "Flags Blue",    "Flags Orange" };

		bool pill_is( const timer::player_pill_t& pill, const char* split, std::int32_t ticks, std::int32_t compare,
		              bool gold ) {
			return std::strcmp( pill.m_split, split ) == 0 && pill.m_ticks == ticks && pill.m_compare == compare &&
			       pill.m_gold == gold;
		}

		// each player's splits compare against the same player's in the PB,
		// the WR, a board run and the best segments (#1101).
		bool test_player_comparison( ) {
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

			split_t      compare[ 8 ]{ };
			split_t      players[ 16 ]{ };
			std::int32_t final_ticks{ };
			const auto   find = [ & ]( std::size_t count, const char* name ) {
                const split_t* found = timer::find_split( players, count, name );
                return found ? found->m_ticks : -2;
			};

			const auto build = [ & ]( timer::comparison_t comparison ) {
				const std::size_t count = timer::build_comparison( comparison, source, compare, 8, final_ticks );
				return timer::build_player_comparison( comparison, source, compare, count, players, 16 );
			};

			std::size_t count    = build( timer::comparison_t::personal_best );
			const bool  personal = count == 5 && find( count, "Ground Blue" ) == 141 &&
			                      find( count, "Ground Orange" ) == 149 && find( count, "Button Orange" ) == 290 &&
			                      find( count, "Flags Blue" ) == 374 && find( count, "Portal" ) == -2;
			count            = build( timer::comparison_t::world_record );
			const bool world = count == 4 && find( count, "Ground Orange" ) == 130 &&
			                   find( count, "Ground Blue" ) == 136 && find( count, "Flags Blue" ) == -2;
			count          = build( timer::comparison_t::board_run );
			const bool run = count == 4 && find( count, "Flags Orange" ) == 360;

			// best: the checkpoint before plus the player's gold; the button,
			// Orange's own checkpoint, as the comparison has it.
			count           = build( timer::comparison_t::best_segments );
			const bool best = count == 5 && find( count, "Ground Blue" ) == 132 &&
			                  find( count, "Ground Orange" ) == 128 && find( count, "Button Orange" ) == 275 &&
			                  find( count, "Flags Blue" ) == 350 && find( count, "Flags Orange" ) == 345;

			// against the board run, Blue's flags pill has nothing to compare with.
			count = build( timer::comparison_t::world_record );
			const timer::live_split_t hits[]{ { { "Ground Blue", 138 }, 138, no_time, 132, false },
			                                  { { "Ground Orange", 152 }, 152, no_time, 128, false },
			                                  { { "Flags Blue", 370 }, 75, no_time, 75, false } };
			timer::row_players_t      flags{ };
			timer::row_players( "Flags", doors_rules, 6, hits, 3, players, count, flags );

			const bool lacking = pill_is( flags.m_players[ 0 ], "Flags Blue", 370, no_time, false ) &&
			                     pill_is( flags.m_players[ 1 ], "Flags Orange", no_time, 360, false );
			if( !( personal && world && run && best && lacking ) )
				std::printf( "  personal=%d world=%d run=%d best=%d lacking=%d\n", personal, world, run, best,
				             lacking );

			return personal && world && run && best && lacking;
		}

		// a row's players: both reached against one reached, a split only
		// one player has, and a solo chamber's split named after a colour,
		// which has none (#1101).
		bool test_row_players( ) {
			const split_t compare[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Button Orange", 290 } };
			const timer::live_split_t one[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true } };
			const timer::live_split_t both[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true },
			                                  { { "Ground Orange", 152 }, 152, no_time, 149, false } };

			timer::row_players_t row{ };
			timer::row_players( "Ground", doors_rules, 6, one, 1, compare, 3, row );
			const bool reached_one = std::strcmp( row.m_name, "Ground" ) == 0 &&
			                         pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			                         pill_is( row.m_players[ 1 ], "Ground Orange", no_time, 149, false );
			timer::row_players( "Ground", doors_rules, 6, both, 2, compare, 3, row );
			const bool reached_both = pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			                          pill_is( row.m_players[ 1 ], "Ground Orange", 152, 149, false );

			// Orange's button: one pill, the row named without the colour.
			timer::row_players( "Button Orange", doors_rules, 6, both, 2, compare, 3, row );
			const bool single = std::strcmp( row.m_name, "Button" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			                    pill_is( row.m_players[ 1 ], "Button Orange", no_time, 290, false );
			timer::row_players( "Portal", doors_rules, 6, both, 2, compare, 3, row );
			const bool shared = std::strcmp( row.m_name, "Portal" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			                    !row.m_players[ 1 ].m_split[ 0 ];

			// Funnel Catapult's "Blue Gel" is a solo split: no pills, its name kept.
			const char*               solo_rules[]{ "Blue Gel", "Exit" };
			const timer::live_split_t solo_hits[]{ { { "Blue Gel", 300 }, 300, no_time, 290, false } };
			timer::row_players( "Blue Gel", solo_rules, 2, solo_hits, 1, nullptr, 0, row );

			const bool solo = std::strcmp( row.m_name, "Blue Gel" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			                  !row.m_players[ 1 ].m_split[ 0 ];
			if( !( reached_one && reached_both && single && shared && solo ) )
				std::printf( "  one=%d both=%d single=%d shared=%d solo=%d\n", reached_one, reached_both, single,
				             shared, solo );

			return reached_one && reached_both && single && shared && solo;
		}

		// a player's own segment starts at the last checkpoint both passed,
		// whoever got to the pair first; a solo chamber's colour-named split
		// keeps the segment from the split before (#1101).
		bool test_player_segments( ) {
			constexpr split_t blue_first[]{ { "Ground Blue", 141 },
			                                { "Ground Orange", 149 },
			                                { "Portal", 241 },
			                                { "Flags Orange", 371 },
			                                { "Flags Blue", 374 } };
			constexpr split_t orange_first[]{ { "Ground Orange", 120 }, { "Ground Blue", 139 }, { "Portal", 230 } };
			const bool        starts = player_segment_start( blue_first, 5, 1 ) == 0 &&
			                    player_segment_start( blue_first, 5, 3 ) == 241 &&
			                    player_segment_start( blue_first, 5, 4 ) == 241 &&
			                    player_segment_start( orange_first, 3, 1 ) == 0;

			split_t           segments[ max_run_segments ]{ };
			const split_t     finish{ "End", 380 };
			const std::size_t count   = run_segments( blue_first, 5, finish, segments, max_run_segments );
			const auto        segment = [ & ]( const char* name ) {
                std::int32_t found = -2;

                for( std::size_t index = 0; index < count; ++index ) {
                    if( std::strcmp( segments[ index ].m_name, name ) == 0 )
                        found = segments[ index ].m_ticks;
                }

                return found;
			};

			const bool per_player = count == 8 && segment( "Ground Blue" ) == 141 &&
			                        segment( "Ground Orange" ) == 149 && segment( "Flags Orange" ) == 130 &&
			                        segment( "Flags Blue" ) == 133;

			// "Blue Gel" has no partner: a checkpoint of its own, once.
			constexpr split_t solo[]{ { "Entry", 100 }, { "Blue Gel", 250 }, { "Exit", 400 } };
			const std::size_t solo_count = run_segments( solo, 3, split_t{ "End", 420 }, segments, max_run_segments );

			const bool lone = solo_count == 4 && std::strcmp( segments[ 1 ].m_name, "Blue Gel" ) == 0 &&
			                  segments[ 1 ].m_ticks == 150 && player_segment_start( solo, 3, 2 ) == 250;
			if( !( starts && per_player && lone ) )
				std::printf( "  starts=%d per_player=%d (count %zu) lone=%d\n", starts, per_player, count, lone );

			return starts && per_player && lone;
		}

		// a coop pair of splits is one checkpoint at the later hit (#723): for
		// a run played here in both orders, compared against its PB, and for a
		// guest that gets the host's splits by name.
		bool test_timer_checkpoints( ) {
			const auto is = []( const timer::live_split_t& live, const char* name, std::int32_t ticks,
			                    std::int32_t segment ) {
				return std::strcmp( live.m_split.m_name, name ) == 0 && live.m_split.m_ticks == ticks &&
				       live.m_segment == segment;
			};

			TempFolder folder{ "timer_checkpoints" };
			rig_t      rig;

			if( !rig.install( folder.path( ) ) )
				return false;

			rig.load( "mp_coop_doors" );

			// Blue first at the ground, Orange first at the flags.
			constexpr split_t hits[]{ { "Ground Blue", 141 },
			                          { "Ground Orange", 149 },
			                          { "Portal", 241 },
			                          { "Flags Orange", 371 },
			                          { "Flags Blue", 374 } };
			rig.start( 1000 );

			for( const split_t& hit : hits )
				rig.m_timer.split( hit.m_name, 1000 + hit.m_ticks );

			const bool merged = rig.m_timer.split_count( ) == 5 && rig.m_timer.checkpoint_count( ) == 3 &&
			                    is( rig.m_timer.checkpoints( )[ 0 ], "Ground", 149, 149 ) &&
			                    is( rig.m_timer.checkpoints( )[ 1 ], "Portal", 241, 92 ) &&
			                    is( rig.m_timer.checkpoints( )[ 2 ], "Flags", 374, 133 );
			rig.stop( 1374, 374, true );
			const bool best = rig.m_timer.chamber_sum_of_best( ) == 374;

			if( !rig.flush( folder.path( ) ) )
				return false;

			// the next attempt is a host's, followed.
			const bool followed = rig.m_timer.follow_start( 3000 ) && rig.m_timer.compare_split_count( ) == 3 &&
			                      rig.m_timer.compare_splits( )[ 2 ].m_ticks == 374 &&
			                      rig.m_timer.chamber_sum_of_best( ) == 374 &&
			                      rig.m_timer.follow_split( "Ground Orange", 120 ) &&
			                      rig.m_timer.follow_split( "Ground Blue", 139 );
			const bool guest = rig.m_timer.checkpoint_count( ) == 1 &&
			                   is( rig.m_timer.checkpoints( )[ 0 ], "Ground", 139, 139 ) &&
			                   rig.m_timer.checkpoints( )[ 0 ].m_pb_delta == -10 &&
			                   rig.m_timer.checkpoints( )[ 0 ].m_new_gold && rig.m_timer.chamber_sum_of_best( ) == 364;

			// each player against the same player in the PB, with their own
			// golds (#1101): each beats theirs at the ground, Orange arriving first.
			timer::row_players_t ground{ };
			rig.m_timer.players( "Ground", ground );

			const bool players = pill_is( ground.m_players[ 0 ], "Ground Blue", 139, 141, true ) &&
			                     pill_is( ground.m_players[ 1 ], "Ground Orange", 120, 149, true ) &&
			                     rig.m_timer.compare_player_count( ) == 4;
			if( !( merged && best && followed && guest && players ) )
				std::printf( "  merged=%d best=%d followed=%d guest=%d players=%d\n", merged, best, followed, guest,
				             players );

			return merged && best && followed && guest && players;
		}

		// a watched coop demo compares the way a live attempt does (#1128):
		// the demo's splits, each player's under their own name, give the rows
		// their deltas against the PB and each player a pill against the same
		// player in it; a seek back takes them back, one ahead again.
		bool test_timer_watched_coop( ) {
			const auto pill = []( const timer::player_pill_t& player, const char* split, std::int32_t ticks,
			                      std::int32_t compare ) {
				return std::strcmp( player.m_split, split ) == 0 && player.m_ticks == ticks &&
				       player.m_compare == compare;
			};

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

			// the demo's run: Orange first at the ground, ahead of the PB.
			constexpr split_t    run[]{ { "Ground Orange", 120 }, { "Ground Blue", 139 }, { "Portal", 230 } };
			timer::watched_run_t watched{ 0, 290, run, 3 };
			const bool armed = rig.m_timer.watch( "mp_coop_doors" ) && rig.m_timer.set_watched_run( watched ) &&
			                   rig.m_timer.pb_ticks( ) == 300;
			rig.m_state.m_demo_playback = true;
			rig.frame( 5000 );
			rig.frame( 5130 );
			timer::row_players_t ground{ };
			rig.m_timer.players( "Ground", ground );
			const bool half = rig.m_timer.split_count( ) == 1 && rig.m_timer.checkpoint_count( ) == 0 &&
			                  pill( ground.m_players[ 0 ], "Ground Blue", no_time, 141 ) &&
			                  pill( ground.m_players[ 1 ], "Ground Orange", 120, 149 );
			rig.frame( 5240 );
			rig.m_timer.players( "Ground", ground );
			const bool both = rig.m_timer.checkpoint_count( ) == 2 &&
			                  rig.m_timer.checkpoints( )[ 0 ].m_pb_delta == -10 &&
			                  rig.m_timer.checkpoints( )[ 1 ].m_pb_delta == -11 &&
			                  pill( ground.m_players[ 0 ], "Ground Blue", 139, 141 ) &&
			                  pill( ground.m_players[ 1 ], "Ground Orange", 120, 149 );
			rig.frame( 5100 );
			const bool back = rig.m_timer.split_count( ) == 0 && rig.m_timer.checkpoint_count( ) == 0;
			rig.frame( 5300 );

			const bool done = rig.m_timer.state( ) == timer::timer_state_t::finished && rig.m_timer.ticks( ) == 290 &&
			                  rig.m_timer.checkpoint_count( ) == 2 && !rig.m_timer.counts( );
			if( !( armed && half && both && back && done ) )
				std::printf( "  armed=%d half=%d both=%d back=%d done=%d\n", armed, half, both, back, done );

			return armed && half && both && back && done;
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
