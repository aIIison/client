#include "events.h"
#include "fake_game/board_run_test_support.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "timer_test_support.h"
#include "triggers/triggers.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		// a better board time is the PB: with the boards knowing
		// no run of it, its splits are unknown, never the slower local PB's.
		bool test_timer_board_pb( ) {
			TempFolder  folder{ "timer" };
			timer_rig_t rig;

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

		// the boards answer with the player's own run of that time.
		void answer_own_run( timer_rig_t& rig, std::int32_t ticks ) {
			set_board_runs( rig.m_client.client( ), "sp_a1_intro3", { { "you", ticks, { { "a", 280 }, { "b", 560 } } } } );
		}

		// the board run of 850 arrives mid-attempt: it is the PB, the split taken is measured
		// against its split, and so is the comparison.
		bool takes_faster_board_run( timer_rig_t& rig ) {
			// the timer sees it on the next frame.
			const timer::Timer& timer  = rig.m_timer;
			const std::uint32_t before = timer.revision( );
			answer_own_run( rig, 850 );
			rig.frame( 1320 );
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
		bool keeps_local_pb( timer_rig_t& rig ) {
			const timer::Timer& timer = rig.m_timer;
			answer_own_run( rig, 950 );
			rig.frame( 1330 );
			if( !( timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) && timer.splits( )[ 0 ].m_pb_delta == 10 ) )
				return false;

			return !timer::board_pb_wins( 900, 900 ) && timer::board_pb_wins( no_time, 900 ) &&
			       !timer::board_pb_wins( 900, no_time );
		}

		// the player's own board run is the PB when it beats the local one, with its splits, as soon as the
		// boards answer, mid-attempt too. a slower one, or none, leaves the local PB.
		bool test_timer_own_board_run( ) {
			TempFolder  folder{ "timer" };
			timer_rig_t rig;

			if( !rig.install( folder.path( ) ) || !rig.make_pb( "sp_a1_intro3", folder.path( ) ) )
				return false;

			// the boards unknown: the local PB.
			const timer::Timer& timer = rig.m_timer;
			rig.start( 1000 );
			rig.m_timer.split( "a", 1310 );
			if( !( timer.pb_ticks( ) == 900 && !timer.pb_from_board( ) && timer.compare_ticks( ) == 900 &&
			       timer.splits( )[ 0 ].m_pb_delta == 10 ) )
				return false;

			return takes_faster_board_run( rig ) && keeps_local_pb( rig );
		}

		// a finished attempt's splits stay through a restart of the same
		// chamber and go when another map loads.
		bool test_timer_map_change( ) {
			TempFolder  folder{ "timer" };
			timer_rig_t rig;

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
		bool choose_board_run( timer_rig_t& rig ) {
			set_board_runs( rig.m_client.client( ), "sp_a1_intro3",
			                { { "Kendal", 800 }, { "Rex", 850, { { "a", 280 }, { "b", 610 } } } } );

			return rig.m_client.get< boards::Boards >( ).compare( "sp_a1_intro3", 1 );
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

		// any comparison can be built without picking it, as the finish screen does, and the boards keep the run that the
		// timer waits for.
		bool builds_unpicked( timer_rig_t& rig, Config& config, setting_id_t setting ) {
			const timer::Timer& timer = rig.m_timer;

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

			if( !timer_asked_for( rig.m_client.client( ), "sp_a1_intro3", 1 ) )
				return false;

			// best segments: at each split the golds up to it added up (300 + 300),
			// so its delta is against the gold pace.
			const std::size_t gold_count = timer.comparison_splits( timer::comparison_t::best_segments, other,
			                                                        max_store_splits, other_ticks );

			return gold_count == 2 && other[ 0 ].m_ticks == 300 && other[ 1 ].m_ticks == 600 && other_ticks == 900;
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
			TempFolder    folder{ "timer" };
			timer_rig_t   rig;
			timer::Timer& timer  = rig.m_timer;
			Config&       config = rig.m_client.config( );

			if( !rig.install( folder.path( ) ) )
				return false;

			// a choice of every comparison under Timer, on the PB.
			const setting_id_t    setting = config.find( timer::compare_setting );
			const setting_info_t* info    = config.info( setting );
			if( !( info && info->m_type == setting_type_t::choice && info->m_choice_count == timer::comparison_count &&
			       std::strcmp( info->m_section, "Timer" ) == 0 && std::strcmp( config.text( setting ), "pb" ) == 0 &&
			       timer.comparison( ) == timer::comparison_t::personal_best ) )
				return false;

			// a PB with two splits.
			if( !rig.make_pb( "sp_a1_intro3", folder.path( ) ) || !choose_board_run( rig ) )
				return false;

			if( !( picks_best_segments( timer, config, rig.m_events, setting ) &&
			       shows_world_record( timer, config, setting ) && shows_chosen_run( timer, config, setting ) &&
			       builds_unpicked( rig, config, setting ) && lists_attempt_splits( timer, rig.m_events ) ) )
				return false;

			// the config refuses a value that isn't an entry, so the comparison stays.
			if( !( !config.set_text( setting, "golds" ) && timer.comparison( ) == timer::comparison_t::board_run ) )
				return false;

			// removed, it no longer listens to the setting.
			rig.m_client.stop( );
			return config.set_text( setting, "pb" ) && timer.comparison( ) == timer::comparison_t::board_run;
		}

		// while a takeover is on the WR is compared with, whatever the player picks meanwhile; their pick stays saved,
		// and is back after it.
		bool test_timer_takeover_comparison( ) {
			timer_rig_t   rig;
			timer::Timer& timer  = rig.m_timer;
			Config&       config = rig.m_client.config( );

			if( !rig.install( ) || !choose_board_run( rig ) )
				return false;

			rig.load( "sp_a1_intro3" );

			// it goes on: the WR, while the setting still says PB.
			const setting_id_t setting = config.find( timer::compare_setting );
			timer.compare_with_record( true );

			if( timer.comparison( ) != timer::comparison_t::world_record || timer.compare_ticks( ) != 800 ||
			    timer.chosen_comparison( ) != timer::comparison_t::personal_best ||
			    !text_is( config.text( setting ), "pb" ) )
				return false;

			// nothing is worked out again while it stays on.
			const std::uint32_t revision = timer.revision( );
			timer.compare_with_record( true );

			if( timer.revision( ) != revision )
				return false;

			// another pick waits for the takeover's end.
			timer.set_comparison( timer::comparison_t::board_run );

			if( timer.comparison( ) != timer::comparison_t::world_record || !text_is( config.text( setting ), "run" ) )
				return false;

			timer.compare_with_record( false );

			return timer.comparison( ) == timer::comparison_t::board_run && timer.compare_ticks( ) == 850 &&
			       text_is( config.text( setting ), "run" );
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

		// Ricochet's board with a chosen run of 120 ticks that went this way.
		bool choose_path_run( timer_rig_t& rig, const std::vector< timer::path_point_t >& path ) {
			set_board_runs( rig.m_client.client( ), "sp_a2_ricochet", { { "Kendal", 100 }, { "Rex", 120, { }, path } } );

			return rig.m_client.get< boards::Boards >( ).compare( "sp_a2_ricochet", 1 );
		}

		void frame_at_x( timer_rig_t& rig, std::int32_t tick, float x ) {
			rig.m_state.m_player.m_position.m_x = x;
			rig.frame( tick );
		}

		// the pace says how far behind or ahead of the run the player is where they are.
		bool paces_along_path( timer_rig_t& rig ) {
			const timer::Timer& timer = rig.m_timer;
			frame_at_x( rig, 1010, 50.0f );
			if( !( timer.pace( ) == no_time && timer.compare_path_count( ) == 0 &&
			       text_is( timer.compare_label( ), "Rex (#2)" ) && timer.compare_ticks( ) == 120 ) )
				return false;

			// the path arrives: the timer asks again by itself.
			if( !choose_path_run( rig, out_and_back( ) ) )
				return false;

			frame_at_x( rig, 1020, 50.0f );
			if( !( timer.compare_path_count( ) == 61 ) )
				return false;

			// at x 100, the run was there at tick 20: 40 ticks in, 20 behind.
			frame_at_x( rig, 1040, 100.0f );
			if( !( timer.pace( ) == 20 ) )
				return false;

			// standing still there falls further behind.
			frame_at_x( rig, 1046, 100.0f );
			if( !( timer.pace( ) == 26 ) )
				return false;

			// on the way back at x 200 (the run: tick 80) at 70 ticks in: 10 ahead.
			frame_at_x( rig, 1050, 300.0f );
			frame_at_x( rig, 1070, 200.0f );
			return timer.pace( ) == -10;
		}

		// off the route the pace holds; a new attempt starts from the run's first point again.
		bool holds_and_restarts( timer_rig_t& rig ) {
			const timer::Timer& timer           = rig.m_timer;
			rig.m_state.m_player.m_position.m_y = 900.0f;
			frame_at_x( rig, 1080, 200.0f );
			if( !( timer.pace( ) == -10 ) )
				return false;

			rig.m_state.m_player.m_position.m_y = 0.0f;

			// a new attempt starts from the run's first point again.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1990, 990, false } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			if( !( timer.pace( ) == no_time ) )
				return false;

			frame_at_x( rig, 2010, 100.0f );
			return timer.pace( ) == -10;
		}

		// against a board run with a path and no splits, the timer's pace
		// says how far behind or ahead of the run the player is where they
		// are; a new attempt starts it again; the HUD's label names the run.
		bool test_timer_pace( ) {
			timer_rig_t rig;

			if( !rig.install( ) || !choose_path_run( rig, { } ) )
				return false;

			// compare against the board run during an attempt.
			rig.m_state.m_player.m_known = true;
			rig.m_timer.set_comparison( timer::comparison_t::board_run );
			rig.load( "sp_a2_ricochet" );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			if( !( paces_along_path( rig ) && holds_and_restarts( rig ) ) )
				return false;

			// the status line names the run, its path and the pace.
			char line[ 300 ];
			timer::format_comparison( rig.m_timer, line, sizeof( line ) );

			return std::strstr( line, "run (Rex (#2))" ) && std::strstr( line, "path 61 points, pace -0.16" );
		}

		constexpr test_t tests[]{
		    { "timer board pb", test_timer_board_pb },
		    { "timer own board run", test_timer_own_board_run },
		    { "timer map change", test_timer_map_change },
		    { "timer build comparison", test_build_comparison },
		    { "timer comparison setting", test_timer_comparison_setting },
		    { "timer comparison in a takeover", test_timer_takeover_comparison },
		    { "timer match path", test_match_path },
		    { "timer pace", test_timer_pace },
		};
	}

	const add_tests_t add{ tests };
}
