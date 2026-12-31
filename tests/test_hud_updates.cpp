#include "config.h"
#include "hud/hud_attempt.h"
#include "hud/hud_options.h"
#include "hud/hud_speed.h"
#include "hud/hud_status.h"
#include "hud/hud_timer.h"
#include "run/attempts.h"
#include "run/timer.h"
#include "store.h"

#include "hud_test_support.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		bool test_hud_speed( ) {
			constexpr vector_t jumping{ 300.0f, 40.0f, 96.0f };
			constexpr vector_t falling{ 0.0f, 0.0f, -900.0f };

			const hud::speed_t up   = hud::speed_of( jumping );
			const hud::speed_t down = hud::speed_of( falling );

			const bool moving = up.m_total == 318 && up.m_horizontal == 303 && up.m_vertical == 96 &&
			                    hud::meter_fill( jumping, 500 ) == 64;

			return moving && down.m_total == 900 && down.m_horizontal == 0 && down.m_vertical == -900 &&
			       hud::meter_fill( falling, 500 ) == 100;
		}

		// elements get a placement per layout; any RML document can be one.
		bool test_hud_registry( ) {
			Ui               ui;
			hud::HudRegistry registry;
			registry.install( ui, nullptr );

			const bool added = registry.add( { "speed", "screens/hud/speed.rml", "Speed", 0.4f, 0.8f, true } ) &&
			                   registry.add( { "mod_chip", "C:/mods/x/chip.rml", "Chip", 0.1f, 0.1f, false } ) &&
			                   !registry.add( { "speed", "other.rml", "Again", 0.0f, 0.0f, true } ) &&
			                   !registry.add( { "Bad Id", "x.rml", "Bad", 0.0f, 0.0f, true } );

			const bool placed = registry.visible( 0 ) && std::fabs( registry.layout( 0 ).m_x - 0.4f ) < 1e-6f &&
			                    !registry.placement( 1, hud::layout_id_t::practice ).m_visible;

			// a placement set shows at once.
			const bool changed = registry.set_placement( 0, hud::layout_id_t::challenge_mode,
			                                             { { hud::anchor_t::top_left, 0.5f, 0.8f }, false } ) &&
			                     !registry.visible( 0 ) && std::fabs( registry.layout( 0 ).m_x - 0.5f ) < 1e-6f;
			const bool removed = registry.remove_element( "mod_chip" ) && !registry.remove_element( "mod_chip" ) &&
			                     registry.count( ) == 1;
			registry.remove( );

			return added && placed && changed && removed;
		}

		// a store with a PB of 9.41 split at Entry 1.96 and Button 5.01, a
		// timer running against it, the session stats counting its attempts
		// (installed first, as in the client), and the HUD watching them.
		struct hud_rig_t : hud_world_t {
			TempFolder              m_folder{ "hud" };
			Store&                  m_store{ m_client.store( ) };
			timer::Timer&           m_timer{ m_client.get< timer::Timer >( ) };
			attempts::SessionStats& m_attempts{ m_client.get< attempts::SessionStats >( ) };
			std::int32_t            m_world_record{ no_time };
			const char*             m_record_label{ "" };

			~hud_rig_t( ) {
				stop( );
				m_timer.remove( );
				m_attempts.remove( );
				m_store.close( );
			}

			static bool board_run( void* context, const char*, timer::comparison_t comparison,
			                       timer::board_run_t& run ) {
				const hud_rig_t& rig = *static_cast< const hud_rig_t* >( context );
				run.m_ticks          = rig.m_world_record;
				copy_text( run.m_label, rig.m_record_label );

				return comparison != timer::comparison_t::personal_best;
			}

			// a store holding one 9.41 PB, then the HUD over it.
			bool start( ) {
				const std::string folder = m_folder.path( );
				if( !m_store.open( folder.c_str( ) ) )
					return false;

				attempt_t pb{ };
				std::snprintf( pb.m_map, sizeof( pb.m_map ), "sp_a1_intro2" );
				std::snprintf( pb.m_category, sizeof( pb.m_category ), "cm" );
				pb.m_result = attempt_result_t::finished;
				pb.m_ticks  = 565;
				const split_t splits[]{ { "Entry", 118 }, { "Button", 301 }, { "Exit", 565 } };
				m_store.record_attempt( pb, splits, 3 );
				m_store.close( );

				if( !m_store.open( folder.c_str( ) ) )
					return false;

				// the boards' WR is m_world_record, without splits.
				timer::timer_sources_t timer_sources{ &m_events, &m_store, nullptr };
				timer_sources.m_config    = &m_config;
				timer_sources.m_board_run = board_run;
				timer_sources.m_context   = this;

				if( !m_attempts.install( { &m_events, &m_timer } ) || !m_timer.install( timer_sources ) ||
				    !hud_world_t::start( ) )
					return false;

				m_state.m_interval_per_tick = default_interval_per_tick;
				m_state.m_challenge_mode    = true;
				m_state.m_player.m_known    = true;

				return true;
			}

			// an element that is off by default, in every layout.
			void show( const char* id ) {
				hud::HudRegistry& registry = m_hud.registry( );
				const std::size_t index    = find( id );

				for( std::size_t layout = 0; layout < hud::layout_count; ++layout ) {
					hud::placement_t placement = registry.placement( index, static_cast< hud::layout_id_t >( layout ) );
					placement.m_visible        = true;
					registry.set_placement( index, static_cast< hud::layout_id_t >( layout ), placement );
				}
			}
		};

		// splits against the PB: Entry and Button reached ahead, Exit next.
		bool hud_splits_against_pb( hud_rig_t& rig ) {
			rig.m_timer.split( "Entry", 1115 );
			rig.m_timer.split( "Button", 1292 );
			rig.m_state.m_tick = 1438;
			rig.frame( );
			const hud::TimerElement& timer = rig.get< hud::TimerElement >( );
			const hud::split_row_t*  rows  = timer.splits( );

			return timer.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_name, "Entry" ) == 0 &&
			       std::strcmp( rows[ 0 ].m_time, "1.91" ) == 0 && std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 &&
			       rows[ 0 ].m_ahead && std::strcmp( rows[ 1 ].m_delta, "-0.15" ) == 0 && rows[ 2 ].m_current &&
			       rows[ 2 ].m_target && std::strcmp( rows[ 2 ].m_time, "9.41" ) == 0 &&
			       rows[ 2 ].m_delta[ 0 ] == '\0' && std::strcmp( timer.time_text( ), "7.30" ) == 0 &&
			       std::strcmp( timer.delta_text( ), "-0.15" ) == 0;
		}

		bool test_hud_updates( ) {
			hud_rig_t rig;

			if( !rig.start( ) || rig.m_hud.registry( ).count( ) != rig.elements( ).size( ) )
				return false;

			rig.show( "inputs" );

			// the menu: hidden, nothing pushed.
			rig.frame( );
			const bool menu = !rig.m_hud.visible( ) && !rig.m_ui.hud_visible( );

			// a chamber loads: still hidden while loading, then shown.
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_state.m_loading = true;
			rig.frame( );
			const bool loading    = !rig.m_hud.visible( );
			rig.m_state.m_loading = false;
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_state.m_tick              = 1000;
			rig.m_state.m_player.m_velocity = { 300.0f, 40.0f, 96.0f };
			rig.frame( );
			const bool shown = rig.m_hud.visible( ) && rig.m_ui.hud_visible( ) && shown_speed( rig.m_hud ) == 318;

			// the same frame again pushes nothing.
			const std::uint64_t before = rig.pushes( );
			rig.frame( );
			const bool idle = rig.pushes( ) == before;

			// one key down: exactly that key; one tick later: exactly the time.
			rig.m_state.m_player.m_buttons = sdk::IN_JUMP;
			rig.frame( );
			const bool key     = rig.pushes( ) == before + 1;
			rig.m_state.m_tick = 1001;
			rig.frame( );
			const bool tick = rig.pushes( ) == before + 2;

			const hud::TimerElement& timer  = rig.get< hud::TimerElement >( );
			hud::StatusElement&      status = rig.get< hud::StatusElement >( );
			const bool               splits = hud_splits_against_pb( rig );

			// the status chip shows the run badge it is handed.
			status.set_badge( "Practice", run_mode::badge_level_t::practice );
			rig.frame( );
			const bool practice = std::strcmp( status.text( ), "Practice" ) == 0;

			// back to the menu hides it again.
			rig.m_state.m_map[ 0 ] = '\0';
			rig.frame( );

			const bool hidden = !rig.m_hud.visible( );
			if( !( menu && loading && shown && idle && key && tick && splits && practice && hidden ) )
				std::printf(
				    "  menu=%d loading=%d shown=%d idle=%d key=%d tick=%d splits=%d practice=%d hidden=%d time=%s\n",
				    menu, loading, shown, idle, key, tick, splits, practice, hidden, timer.time_text( ) );

			return menu && loading && shown && idle && key && tick && splits && practice && hidden;
		}

		// the splits panel against each comparison: its label, the
		// deltas, the splits ahead, gold colouring and the finished line.
		// an attempt up to Button against the best segments, which a reset made faster at Entry.
		bool hud_start_against_best_segments( hud_rig_t& rig ) {
			// a reset with a faster Entry: its gold is 100, Button's stays 183.
			attempt_t reset{ };
			std::snprintf( reset.m_map, sizeof( reset.m_map ), "sp_a1_intro2" );
			std::snprintf( reset.m_category, sizeof( reset.m_category ), "cm" );
			reset.m_result = attempt_result_t::reset;
			reset.m_ticks  = 200;
			const split_t entry[]{ { "Entry", 100 } };
			rig.m_store.record_attempt( reset, entry, 1 );
			const std::string folder = rig.m_folder.path( );
			rig.m_store.close( );

			if( !rig.m_store.open( folder.c_str( ) ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_timer.set_comparison( timer::comparison_t::best_segments );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_timer.split( "Entry", 1115 );
			rig.m_timer.split( "Button", 1292 );
			rig.m_state.m_tick = 1438;
			rig.frame( );

			return true;
		}

		bool test_hud_comparison( ) {
			hud_rig_t rig;
			rig.m_world_record = 540;  // 9.00

			if( !rig.start( ) || !hud_start_against_best_segments( rig ) )
				return false;

			// best segments: Entry 1.66, Button 1.66 + 3.05 = 4.71, Exit 9.11.
			// Button's segment (2.95) beats its gold, Entry's doesn't.
			const hud::TimerElement& timer = rig.get< hud::TimerElement >( );
			const hud::split_row_t*  rows  = timer.splits( );
			const bool               best  = compares( timer, "Best segments", "9.11" ) &&
			                  timer.split_count( ) == 3 && std::strcmp( rows[ 0 ].m_delta, "+0.25" ) == 0 &&
			                  rows[ 0 ].m_behind && !rows[ 0 ].m_gold &&
			                  std::strcmp( rows[ 1 ].m_delta, "+0.15" ) == 0 && rows[ 1 ].m_gold &&
			                  std::strcmp( rows[ 2 ].m_time, "9.11" ) == 0 && rows[ 2 ].m_delta[ 0 ] == '\0' &&
			                  std::strcmp( timer.delta_text( ), "+0.15" ) == 0;

			// nothing changed: nothing pushed but the time.
			const std::uint64_t before = rig.pushes( );
			rig.frame( );
			const bool idle = rig.pushes( ) == before;

			// switched to the WR mid-attempt: no split times, so a dash.
			rig.m_timer.set_comparison( timer::comparison_t::world_record );
			rig.frame( );
			const bool world = compares( timer, "WR", "9.00" ) &&
			                   std::strcmp( rows[ 0 ].m_delta, "\xE2\x80\x94" ) == 0 && !rows[ 0 ].m_ahead &&
			                   !rows[ 0 ].m_behind && rows[ 1 ].m_gold && !rows[ 2 ].m_target &&
			                   std::strcmp( rows[ 2 ].m_time, "\xE2\x80\x94" ) == 0 && rows[ 2 ].m_delta[ 0 ] == '\0' &&
			                   timer.delta_text( )[ 0 ] == '\0';

			// the finish compares against the WR's time: 9.33 against 9.00.
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1560, 560, true } );
			rig.frame( );
			const bool finished = std::strcmp( timer.delta_text( ), "+0.33" ) == 0 &&
			                      std::strcmp( timer.time_text( ), "9.33" ) == 0;

			// and against the PB's (9.41) once switched back.
			rig.m_timer.set_comparison( timer::comparison_t::personal_best );
			rig.frame( );

			const bool personal = compares( timer, "PB", "9.41" ) &&
			                      std::strcmp( timer.delta_text( ), "-0.08" ) == 0 &&
			                      std::strcmp( rows[ 0 ].m_delta, "-0.05" ) == 0 && rows[ 0 ].m_ahead;
			if( !( best && idle && world && finished && personal ) )
				std::printf( "  best=%d idle=%d world=%d finished=%d personal=%d label=%s delta=%s rows=%s %s %s\n",
				             best, idle, world, finished, personal, timer.comparison_text( ),
				             timer.delta_text( ), rows[ 0 ].m_delta, rows[ 1 ].m_delta, rows[ 2 ].m_delta );

			return best && idle && world && finished && personal;
		}

		// who holds the compared run and their place are two parts: only the name may be cut.
		bool test_hud_comparison_place( ) {
			struct label_t {
				const char* m_label;
				const char* m_name;
				const char* m_place;
			};

			constexpr label_t labels[]{ { "MilkyFrenchToast (WR)", "MilkyFrenchToast", "(WR)" },
			                            { "Rex (of old) (#12)", "Rex (of old)", "(#12)" },
			                            { "blue & orange (WR)", "blue & orange", "(WR)" },
			                            { "Rex(2)", "Rex(2)", "" },
			                            { "Rex (who runs this a lot)", "Rex (who runs this a lot)", "" },
			                            { "", "WR", "" } };

			for( const label_t& label : labels ) {
				hud_rig_t rig;
				rig.m_world_record = 540;
				rig.m_record_label = label.m_label;

				if( !rig.start( ) || !hud_start_against_best_segments( rig ) )
					return false;

				rig.m_timer.set_comparison( timer::comparison_t::world_record );
				rig.frame( );

				const hud::TimerElement& timer = rig.get< hud::TimerElement >( );
				if( std::strcmp( timer.comparison_name( ), label.m_name ) != 0 ||
				    std::strcmp( timer.comparison_place( ), label.m_place ) != 0 ) {
					std::printf( "  %s: %s %s\n", label.m_label, timer.comparison_name( ), timer.comparison_place( ) );
					return false;
				}
			}

			return true;
		}

		// the editor's options for the two parts, and layouts saved before.
		bool hud_gold_options( hud_rig_t& rig ) {
			// each part has its own option in the editor: the highlight on by default, the sum of best off.
			const std::size_t          index   = rig.find( "timer" );
			const hud::option_table_t  table   = rig.m_hud.registry( ).options( index );
			const hud::option_values_t view    = rig.m_hud.registry( ).values( index );
			bool                       options = true;

			for( const char* id : { "sum_of_best", "gold_flash" } )
				options = options && table.find( id ) < table.count( );

			options = options && view[ table.find( "sum_of_best" ) ] == 0 &&
			          view[ table.find( "gold_flash" ) ] == 1;

			// the time save went with its column. layouts save options
			// by id, so one saved with it on, or off, loads with its word
			// skipped and every other option where it was.
			const hud::option_values_t old =
			    hud::parse_options( table, " splits=5 decimals=1 time_save=0 sum_of_best=1 gold_flash=0" );
			const bool old_layout = table.find( "time_save" ) == table.count( ) && old[ table.find( "splits" ) ] == 5 &&
			                        old[ table.find( "decimals" ) ] == 0 && old[ table.find( "sum_of_best" ) ] == 1 &&
			                        old[ table.find( "gold_flash" ) ] == 0 && old[ table.find( "pace" ) ] == 1 &&
			                        hud::parse_options( table, " time_save=1" ) == hud::default_values( table );

			return options && old_layout;
		}

		bool hud_gold_stays_unlit( hud_rig_t& rig ) {
			const std::size_t         index = rig.find( "timer" );
			const hud::option_table_t table = rig.m_hud.registry( ).options( index );
			const hud::split_row_t*   rows  = rig.get< hud::TimerElement >( ).splits( );

			// a new attempt with the option off.
			const bool off = rig.m_hud.registry( ).set_value( index, table.find( "gold_flash" ), 0 );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 1400, 400, false } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.frame( );
			rig.m_timer.split( "Entry", 2100 );
			rig.frame( );

			return off && rows[ 0 ].m_gold && !rows[ 0 ].m_flash;
		}

		// the sum of best and the gold highlight: a gold lights its row for gold_flash_seconds, a still HUD pushes
		// nothing while it does or after, and the editor has an option for each part.
		bool test_hud_gold( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			// golds from the PB: Entry 1.96, Button 3.05, Exit 4.40.
			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_state.m_tick = 1000;
			rig.frame( );
			const hud::TimerElement& timer = rig.get< hud::TimerElement >( );
			const hud::split_row_t*  rows  = timer.splits( );
			const bool               ahead = timer.split_count( ) == 3 &&
			                   std::strcmp( timer.sum_of_best_text( ), "9.41" ) == 0 && !rows[ 0 ].m_flash;

			// Entry in 1.91: a gold, lit up; the sum of best takes its 0.05.
			rig.m_timer.split( "Entry", 1115 );
			rig.frame( );
			const bool gold = rows[ 0 ].m_gold && rows[ 0 ].m_flash &&
			                  std::strcmp( timer.sum_of_best_text( ), "9.36" ) == 0;

			// Button 22 ticks slower than its gold: no light.
			rig.m_timer.split( "Button", 1320 );
			rig.frame( );
			const bool slower = !rows[ 1 ].m_gold && !rows[ 1 ].m_flash && rows[ 0 ].m_flash;

			// still: nothing pushed while lit, once when the light goes, then nothing.
			const std::uint64_t lit = rig.pushes( );
			rig.frame( );
			const bool    still_lit = rig.pushes( ) == lit;
			std::uint32_t frames{ };
			while( rows[ 0 ].m_flash && ++frames < 200 )
				rig.frame( );

			// lit for gold_flash_seconds of 0.016 s frames: 75 from the gold, 2 of them above.
			const bool          faded = !rows[ 0 ].m_flash && rows[ 0 ].m_gold && frames >= 72 && frames <= 74;
			const std::uint64_t after = rig.pushes( );
			rig.frame( );
			const bool still = rig.pushes( ) == after;

			const bool options = hud_gold_options( rig );

			// the highlight off: the next gold isn't lit.
			const bool unlit = hud_gold_stays_unlit( rig );
			if( !( ahead && gold && slower && still_lit && faded && still && options && unlit ) )
				std::printf( "  ahead=%d gold=%d slower=%d still_lit=%d faded=%d still=%d options=%d unlit=%d "
				             "delta=%s/%s sum=%s frames=%u\n",
				             ahead, gold, slower, still_lit, faded, still, options, unlit, rows[ 0 ].m_delta,
				             rows[ 1 ].m_delta, timer.sum_of_best_text( ), frames );

			return ahead && gold && slower && still_lit && faded && still && options && unlit;
		}

		// segment names from the PB's splits, and the finished line.
		bool test_hud_reset_rows( ) {
			attempts::attempt_counts_t counts{ };
			counts.m_attempts    = 12;
			counts.m_finished    = 7;
			counts.m_resets[ 0 ] = 1;
			counts.m_resets[ 2 ] = 3;
			counts.m_resets[ 4 ] = 1;
			const split_t     splits[]{ { "Entry", 118 }, { "Button", 301 } };
			hud::reset_row_t  rows[ 4 ]{ };
			const std::size_t count = hud::reset_rows( counts, splits, 2, rows, 4 );

			const bool named = count == 3 && std::strcmp( rows[ 0 ].m_name, "Entry" ) == 0 && rows[ 0 ].m_count == 1 &&
			                   std::strcmp( rows[ 1 ].m_name, "End" ) == 0 && rows[ 1 ].m_count == 3 &&
			                   std::strcmp( rows[ 2 ].m_name, "Segment 5" ) == 0 &&
			                   hud::reset_rows( counts, splits, 2, rows, 2 ) == 2;

			// without splits: one segment needs no rows; later ones are numbered.
			attempts::attempt_counts_t single{ };
			single.m_resets[ 0 ] = 4;
			const bool unsplit   = hud::reset_rows( single, nullptr, 0, rows, 4 ) == 0 &&
			                     hud::reset_rows( counts, nullptr, 0, rows, 4 ) == 3 &&
			                     std::strcmp( rows[ 0 ].m_name, "Segment 1" ) == 0 &&
			                     std::strcmp( rows[ 1 ].m_name, "Segment 3" ) == 0;

			char       text[ 32 ]{ };
			char       short_text[ 4 ]{ };
			const bool finished = hud::format_finished( counts, text, sizeof( text ) ) > 0 &&
			                      std::strcmp( text, "7 of 12" ) == 0 &&
			                      hud::format_finished( attempts::attempt_counts_t{ }, text, sizeof( text ) ) == 3 &&
			                      std::strcmp( text, "\xE2\x80\x94" ) == 0 &&
			                      hud::format_finished( counts, short_text, sizeof( short_text ) ) == 0 &&
			                      short_text[ 0 ] == '\0';

			return named && unsplit && finished;
		}

		// the attempt element follows the session stats: refreshed once when an
		// attempt is counted, run and practice apart.
		bool test_hud_session( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 1000 } );
			rig.show( "attempt" );
			rig.frame( );
			const hud::AttemptElement& attempt = rig.get< hud::AttemptElement >( );
			const bool                 fresh   = std::strcmp( attempt.finished_text( ), "\xE2\x80\x94" ) == 0 &&
			                   attempt.resets( ) == 0 &&
			                   std::strcmp( attempt.session_best_text( ), "\xE2\x80\x94" ) == 0;

			// a reset on the way to Button, then a finish in 10.00.
			rig.m_events.dispatch( cm_timer_start_event_t{ 1000 } );
			rig.m_timer.split( "Entry", 1115 );
			rig.m_events.dispatch( restart_event_t{ "sp_a1_intro2", 1200 } );
			rig.frame( );
			const hud::reset_row_t* rows  = attempt.reset_rows( );
			const bool              reset = std::strcmp( attempt.finished_text( ), "0 of 1" ) == 0 &&
			                   attempt.resets( ) == 1 && attempt.reset_row_count( ) == 1 &&
			                   std::strcmp( rows[ 0 ].m_name, "Button" ) == 0 && rows[ 0 ].m_count == 1;

			// nothing new counted: nothing pushed.
			const std::uint64_t before = rig.pushes( );
			rig.frame( );
			const bool idle = rig.pushes( ) == before;

			rig.m_events.dispatch( cm_timer_start_event_t{ 2000 } );
			rig.m_events.dispatch( cm_timer_stop_event_t{ 2600, 600, true } );
			rig.frame( );
			const bool finished = std::strcmp( attempt.finished_text( ), "1 of 2" ) == 0 &&
			                      std::strcmp( attempt.session_best_text( ), "10.00" ) == 0;

			// practice mode shows its own numbers, and run's come back after.
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::practice, run_mode_t::run } );
			rig.frame( );
			const bool practice = std::strcmp( attempt.finished_text( ), "\xE2\x80\x94" ) == 0 &&
			                      attempt.resets( ) == 0 && attempt.reset_row_count( ) == 0;
			rig.m_events.dispatch( mode_changed_event_t{ run_mode_t::run, run_mode_t::practice } );
			rig.frame( );

			const bool run = std::strcmp( attempt.finished_text( ), "1 of 2" ) == 0 &&
			                 attempt.resets( ) == 1;
			if( !( fresh && reset && idle && finished && practice && run ) )
				std::printf( "  fresh=%d reset=%d idle=%d finished=%d practice=%d run=%d finished=%s best=%s\n", fresh,
				             reset, idle, finished, practice, run, attempt.finished_text( ),
				             attempt.session_best_text( ) );

			return fresh && reset && idle && finished && practice && run;
		}

		// the HUD's own per-frame work with every element on and values
		// changing each frame (time, speed, a key), without the UI's drawing.
		bool test_hud_cost( ) {
			hud_rig_t rig;

			if( !rig.start( ) )
				return false;

			std::snprintf( rig.m_state.m_map, sizeof( rig.m_state.m_map ), "sp_a1_intro2" );
			rig.m_events.dispatch( level_start_event_t{ "sp_a1_intro2", 0 } );
			rig.m_events.dispatch( cm_timer_start_event_t{ 0 } );

			constexpr int frames = 20000;
			const auto    begin  = std::chrono::steady_clock::now( );

			for( int index = 0; index < frames; ++index ) {
				rig.m_state.m_tick              = index;
				rig.m_state.m_player.m_velocity = { 300.0f + static_cast< float >( index % 50 ), 40.0f, 96.0f };
				rig.m_state.m_player.m_buttons  = index % 2 ? sdk::IN_FORWARD : 0u;
				rig.frame( );
			}

			const double microseconds =
			    std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - begin ).count( ) /
			    frames;
			std::printf( "  hud update: %.2f us per frame\n", microseconds );

			return microseconds < 100.0;
		}

		constexpr test_t tests[]{
		    { "hud speed", test_hud_speed },
		    { "hud registry", test_hud_registry },
		    { "hud updates", test_hud_updates },
		    { "hud comparison", test_hud_comparison },
		    { "hud comparison place", test_hud_comparison_place },
		    { "hud gold", test_hud_gold },
		    { "hud reset rows", test_hud_reset_rows },
		    { "hud session", test_hud_session },
		    { "hud cost", test_hud_cost },
		};
	}

	const add_tests_t add{ tests };
}
