#include "bridge/bridge_logic.h"
#include "checkpoints.h"
#include "events.h"
#include "private_member.h"
#include "run/timer.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"
#include "timer_test_support.h"

#include <cstring>

namespace p2sr::tests {
	namespace {
		std::size_t timer::Timer::* g_compared_players{ };  // how many splits of players the comparison has

		// loading a savestate brings back the attempt's time and splits; it is practice from then on and never
		// stored. a snapshot of another map changes nothing.
		bool test_timer_snapshot( ) {
			TempFolder  folder{ "timer" };
			timer_rig_t rig;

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
		bool starts_watched_run( timer_rig_t& rig ) {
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
		bool rewinds( timer_rig_t& rig ) {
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
		bool keeps_demo_pace( timer_rig_t& rig ) {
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
		bool finishes_with_demo( timer_rig_t& rig ) {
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
		bool ends_at_menu( timer_rig_t& rig ) {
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
			TempFolder  folder{ "timer" };
			timer_rig_t rig;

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
		void server_tick( timer_rig_t& rig, CmTimerTracker& game, std::int32_t base, std::int32_t at, std::int32_t& resets ) {
			constexpr float         interval = default_interval_per_tick;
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
			constexpr float interval = default_interval_per_tick;
			TempFolder      folder{ "timer" };
			timer_rig_t     rig;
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
		constexpr const char* doors_rules[]{ "Ground Blue", "Ground Orange", "Portal",
		                                     "Button Orange", "Flags Blue", "Flags Orange" };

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
			timer::row_players( "Flags", { doors_rules, 6 }, { hits, 3 }, { players, count }, flags );

			return pill_is( flags.m_players[ 0 ], "Flags Blue", 370, no_time, false ) &&
			       pill_is( flags.m_players[ 1 ], "Flags Orange", no_time, 360, false );
		}

		// each player's splits compare against the same player's in the PB,
		// the WR, a board run and the best segments.
		bool test_player_comparison( ) {
			// every player's hits and the checkpoints of the PB, a board run and the golds.
			const split_t pb_hits[]{
			    { "Ground Blue", 141 },
			    { "Ground Orange", 149 },
			    { "Portal", 241 },
			    { "Button Orange", 290 },
			    { "Flags Orange", 371 },
			    { "Flags Blue", 374 },
			};
			const split_t pb[]{ { "Ground", 149 }, { "Portal", 241 }, { "Button Orange", 290 }, { "Flags", 374 } };

			// the board run lacks Blue's flags split, as one read with an older category.
			const split_t board_hits[]{ { "Ground Orange", 130 },
			                            { "Ground Blue", 136 },
			                            { "Portal", 230 },
			                            { "Button Orange", 280 },
			                            { "Flags Orange", 360 } };
			const split_t board[]{
			    { "Ground", 136 }, { "Portal", 230 }, { "Button Orange", 280 }, { "Flags Orange", 360 } };
			const split_t golds[]{
			    { "Ground", 140 },
			    { "Portal", 90 },
			    { "Button Orange", 45 },
			    { "Flags", 80 },
			    { "Ground Blue", 132 },
			    { "Ground Orange", 128 },
			    { "Flags Blue", 75 },
			    { "Flags Orange", 70 },
			};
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
			const split_t             compare[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 }, { "Button Orange", 290 } };
			const timer::live_split_t one[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true } };
			const timer::live_split_t both[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true },
			                                  { { "Ground Orange", 152 }, 152, no_time, 149, false } };

			timer::row_players_t row{ };
			timer::row_players( "Ground", { doors_rules, 6 }, { one, 1 }, { compare, 3 }, row );
			if( !( std::strcmp( row.m_name, "Ground" ) == 0 &&
			       pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			       pill_is( row.m_players[ 1 ], "Ground Orange", no_time, 149, false ) ) )
				return false;

			timer::row_players( "Ground", { doors_rules, 6 }, { both, 2 }, { compare, 3 }, row );
			if( !( pill_is( row.m_players[ 0 ], "Ground Blue", 138, 141, true ) &&
			       pill_is( row.m_players[ 1 ], "Ground Orange", 152, 149, false ) ) )
				return false;

			// Orange's button: one pill, the row named without the colour.
			timer::row_players( "Button Orange", { doors_rules, 6 }, { both, 2 }, { compare, 3 }, row );
			if( !( std::strcmp( row.m_name, "Button" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			       pill_is( row.m_players[ 1 ], "Button Orange", no_time, 290, false ) ) )
				return false;

			timer::row_players( "Portal", { doors_rules, 6 }, { both, 2 }, { compare, 3 }, row );
			if( !( std::strcmp( row.m_name, "Portal" ) == 0 && !row.m_players[ 0 ].m_split[ 0 ] &&
			       !row.m_players[ 1 ].m_split[ 0 ] ) )
				return false;

			// Funnel Catapult's "Blue Gel" is a solo split: no pills, its name kept.
			const char*               solo_rules[]{ "Blue Gel", "Exit" };
			const timer::live_split_t solo_hits[]{ { { "Blue Gel", 300 }, 300, no_time, 290, false } };
			timer::row_players( "Blue Gel", { solo_rules, 2 }, { solo_hits, 1 }, { }, row );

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
		bool merges_pairs( timer_rig_t& rig, const char* folder ) {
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
		bool follows_host( timer_rig_t& rig ) {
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
			       rig.m_timer.*g_compared_players == 4;
		}

		// a coop pair of splits is one checkpoint at the later hit: for
		// a run played here in both orders, compared against its PB, and for a
		// guest that gets the host's splits by name.
		bool test_timer_checkpoints( ) {
			TempFolder  folder{ "timer_checkpoints" };
			timer_rig_t rig;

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
		bool follows_demo( timer_rig_t& rig ) {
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
			TempFolder  folder{ "timer_watched_coop" };
			timer_rig_t rig;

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
		    { "timer watch", test_timer_watch },
		    { "timer snapshot", test_timer_snapshot },
		};
	}

	template struct private_member_t< g_compared_players, &timer::Timer::m_compare_player_count >;

	const add_tests_t add{ tests };
}
