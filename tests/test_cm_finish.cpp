#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_model.h"
#include "cm_test_support.h"
#include "config.h"
#include "events.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// the legality gate's words and the upload decision: only a
		// timed attempt that counts goes to the boards, never in test mode.
		bool test_cm_finish_gate( ) {
			constexpr std::uint32_t cheats    = 1u << static_cast< std::uint32_t >( run_mode::reason_t::cheats );
			constexpr std::uint32_t timescale = 1u << static_cast< std::uint32_t >( run_mode::reason_t::timescale );
			constexpr std::uint32_t fixes     = 1u << static_cast< std::uint32_t >( run_mode::reason_t::fixes );
			constexpr std::uint32_t unknown   = 1u << static_cast< std::uint32_t >( run_mode::reason_t::game_unknown );
			const bool              reasons   = !cm::not_counted_reason( false, 0 ) &&
			                     text_is( cm::not_counted_reason( true, 0 ), "practice mode was on" ) &&
			                     text_is( cm::not_counted_reason( false, cheats | fixes ), "cheats were on" ) &&
			                     text_is( cm::not_counted_reason( false, timescale ), "the timescale was changed" ) &&
			                     text_is( cm::not_counted_reason( false, fixes ), "unverified fixes were on" ) &&
			                     text_is( cm::not_counted_reason( true, cheats ), "practice mode was on" );
			const bool fixes_named = !cm::not_counted_fix( false, 0 ) &&
			                         text_is( cm::not_counted_fix( true, cheats ), "Switch to Run mode" ) &&
			                         text_is( cm::not_counted_fix( false, cheats | fixes ), "Turn off sv_cheats" ) &&
			                         text_is( cm::not_counted_fix( false, timescale ),
			                                  "Set the timescale back to 1" ) &&
			                         text_is( cm::not_counted_fix( false, unknown ), "Restart the game" );

			const char* why   = nullptr;
			const bool  legal = cm::may_upload( { false, true, false, 0 }, why ) && why == nullptr;
			const bool  test  = !cm::may_upload( { true, true, false, 0 }, why ) &&
			                  text_is( why, "test runs never go to the boards" );
			const bool untimed = !cm::may_upload( { false, false, false, 0 }, why ) &&
			                     text_is( why, "the client didn't time this run" );
			const bool cheated = !cm::may_upload( { false, true, false, cheats }, why ) &&
			                     text_is( why, "cheats were on" );
			const bool practice = !cm::may_upload( { false, true, true, 0 }, why ) &&
			                      text_is( why, "practice mode was on" );
			const bool unread = !cm::may_upload( { false, true, false, unknown }, why ) &&
			                    text_is( why, "sv_cheats and host_timescale couldn't be read" );

			return reasons && fixes_named && legal && test && untimed && cheated && practice && unread;
		}

		// a coop run's Splits tab: each player's pill against the
		// same player in the PB, golds only when the attempt counts, and
		// Orange's own button named without its colour.
		bool test_cm_finish_coop_splits( ) {
			const char*               rules[]{ "Ground Blue", "Ground Orange", "Portal", "Button Orange" };
			const timer::live_split_t hits[]{ { { "Ground Blue", 138 }, 138, no_time, 141, true },
			                                  { { "Ground Orange", 152 }, 152, no_time, 149, false },
			                                  { { "Portal", 236 }, 84, no_time, 92, true },
			                                  { { "Button Orange", 296 }, 60, no_time, 49, false } };
			const split_t             compare[]{ { "Ground Blue", 141 }, { "Ground Orange", 149 } };
			timer::live_split_t       splits[ 3 ]{ { { "Ground", 152 }, 152, no_time, 149, false },
			                                       { { "Portal", 236 }, 84, no_time, 92, true },
			                                       { { "Button Orange", 296 }, 60, no_time, 49, false } };
			timer::row_players_t      players[ 3 ]{ };

			for( std::size_t index = 0; index < 3; ++index )
				timer::row_players( splits[ index ].m_split.m_name, rules, 4, hits, 4, compare, 2, players[ index ] );

			cm::finish_input_t input{ };
			input.m_map         = "mp_coop_doors";
			input.m_ticks       = 377;
			input.m_previous_pb = 380;
			input.m_splits      = splits;
			input.m_split_count = 3;
			input.m_players     = players;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			const cm::finish_split_t& ground = view.m_splits[ 0 ];
			const cm::finish_split_t& button = view.m_splits[ 2 ];
			const bool pills = text_is( ground.m_name, "Ground" ) && ground.m_blue.m_shown && ground.m_blue.m_reached &&
			                   ground.m_blue.m_gold && text_is( ground.m_blue.m_text, "-0.05" ) &&
			                   ground.m_orange.m_reached && !ground.m_orange.m_gold &&
			                   text_is( ground.m_orange.m_text, "+0.05" ) && !view.m_splits[ 1 ].m_blue.m_shown &&
			                   !view.m_splits[ 1 ].m_orange.m_shown;

			// no PB split for the button: no delta, so a dash, never Orange's
			// own time.
			const bool single = text_is( button.m_name, "Button" ) && !button.m_blue.m_shown &&
			                    button.m_orange.m_shown && text_is( button.m_orange.m_text, "\xE2\x80\x94" );

			// not saved: no gold pills.
			input.m_saved = false;
			cm::build_finish( input, view );

			const bool unsaved = !view.m_splits[ 0 ].m_blue.m_gold &&
			                     text_is( view.m_splits[ 0 ].m_blue.m_text, "-0.05" );
			if( !( pills && single && unsaved ) )
				std::printf( "  pills=%d single=%d unsaved=%d blue=%s orange=%s button=%s\n", pills, single, unsaved,
				             ground.m_blue.m_text, ground.m_orange.m_text, button.m_orange.m_text );

			return pills && single && unsaved;
		}

		// a legal new PB with the boards known, each split against a comparison.
		bool finish_view_of_a_new_pb( cm::finish_input_t& input, cm::finish_view_t& view ) {
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 565;
			input.m_previous_pb = 600;
			input.m_split_count = 3;
			input.m_sum_of_best = 530;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			input.m_board_known = true;
			input.m_board       = { 500, 142 };
			cm::build_finish( input, view );
			const std::int32_t intro3 = cm::map_index( "sp_a1_intro3" );
			const bool pb = view.m_index == intro3 && text_is( view.m_eyebrow, "Chamber 03 \xC2\xB7 Chapter 1" ) &&
			                text_is( view.m_name, "Portal Gun" ) && text_is( view.m_time, "9.41" ) &&
			                view.m_has_delta && !view.m_behind && text_is( view.m_delta, "-0.59" ) && view.m_new_pb &&
			                text_is( view.m_pb_label, "Previous PB" ) && text_is( view.m_pb, "10.00" ) &&
			                text_is( view.m_golds, "2 new golds \xC2\xB7 3 splits" ) &&
			                text_is( view.m_sum_of_best, "8.83" ) && text_is( view.m_rank, "#142" ) &&
			                text_is( view.m_world_record, "8.33" ) && view.m_board_known && !view.m_has_gap &&
			                text_is( view.m_gap, dash ) && text_is( view.m_splits[ 0 ].m_delta, dash ) &&
			                view.m_saved && text_is( view.m_status, "Saved" ) && view.m_fix[ 0 ] == '\0' &&
			                text_is( view.m_boards, "The game submits it to the boards" ) && !view.m_boards_problem &&
			                view.m_next == intro3 + 1 && text_is( view.m_next_name, "Smooth Jazz" ) &&
			                text_is( view.m_next_label, "Next: Smooth Jazz" );

			// each split with its time; the golds lit.
			const bool rows = view.m_split_count == 3 && text_is( view.m_splits[ 0 ].m_name, "Entry" ) &&
			                  text_is( view.m_splits[ 0 ].m_time, "1.86" ) && view.m_splits[ 0 ].m_gold &&
			                  text_is( view.m_splits[ 1 ].m_time, "5.16" ) && !view.m_splits[ 1 ].m_gold &&
			                  view.m_splits[ 2 ].m_gold;

			// against a comparison: each split's time in it and the
			// delta, a dash where it has no time or lacks the split, and the
			// footer's gap named after it.
			const split_t wr[]{ { "Entry", 120 }, { "Button", no_time } };
			cm::compare_finish( timer::comparison_t::world_record, wr, 2, 500, view );
			const bool compared = text_is( view.m_gap_label, "Gap to WR" ) && view.m_has_gap && view.m_gap_behind &&
			                      text_is( view.m_gap, "+1.08" ) && text_is( view.m_splits[ 0 ].m_compare, "2.00" ) &&
			                      text_is( view.m_splits[ 0 ].m_delta, "-0.14" ) && view.m_splits[ 0 ].m_compared &&
			                      view.m_splits[ 0 ].m_ahead && !view.m_splits[ 0 ].m_behind &&
			                      text_is( view.m_splits[ 1 ].m_compare, dash ) &&
			                      text_is( view.m_splits[ 1 ].m_delta, dash ) && !view.m_splits[ 1 ].m_compared &&
			                      !view.m_splits[ 1 ].m_ahead && !view.m_splits[ 1 ].m_behind &&
			                      text_is( view.m_splits[ 2 ].m_delta, dash ) && !view.m_splits[ 2 ].m_compared;
			const split_t pb_splits[]{ { "Button", 300 } };
			cm::compare_finish( timer::comparison_t::personal_best, pb_splits, 1, no_time, view );
			const bool against_pb = text_is( view.m_gap_label, "Gap to PB" ) && !view.m_has_gap &&
			                        text_is( view.m_gap, dash ) && view.m_splits[ 1 ].m_behind &&
			                        text_is( view.m_splits[ 1 ].m_delta, "+0.16" ) && !view.m_splits[ 0 ].m_compared;

			return pb && rows && compared && against_pb;
		}

		// practice, a slower run, the first finish and a run with cheats.
		bool finish_view_of_other_runs( cm::finish_input_t& input, cm::finish_view_t& view,
		                                timer::live_split_t ( &splits )[ 3 ] ) {
			// a practice attempt: no gold count, no sum of best, no
			// split lit.
			cm::finish_input_t practice_input = input;
			practice_input.m_check.m_practice = true;
			practice_input.m_saved            = false;
			cm::finish_view_t practice_view{ };
			cm::build_finish( practice_input, practice_view );
			const bool practice = !practice_view.m_golds_shown && view.m_golds_shown &&
			                      text_is( practice_view.m_golds, "3 splits" ) &&
			                      text_is( practice_view.m_sum_of_best, dash ) && !practice_view.m_splits[ 0 ].m_gold &&
			                      !practice_view.m_splits[ 2 ].m_gold;

			// slower than the PB, no new golds, the boards unknown.
			splits[ 0 ].m_new_gold = splits[ 2 ].m_new_gold = false;
			input.m_ticks                                   = 660;
			input.m_board_known                             = false;
			cm::build_finish( input, view );
			const bool slower = view.m_has_delta && view.m_behind && text_is( view.m_delta, "+1.00" ) &&
			                    !view.m_new_pb && text_is( view.m_pb_label, "PB" ) &&
			                    text_is( view.m_golds, "No new golds \xC2\xB7 3 splits" ) &&
			                    text_is( view.m_rank, dash ) && text_is( view.m_world_record, dash ) &&
			                    !view.m_board_known && !view.m_has_gap && view.m_saved;

			// the first finish: no PB to compare with, and it is the PB.
			input.m_previous_pb = no_time;
			input.m_split_count = 0;
			input.m_sum_of_best = no_time;
			cm::build_finish( input, view );
			const bool first = !view.m_has_delta && text_is( view.m_delta, dash ) && view.m_new_pb &&
			                   text_is( view.m_pb, dash ) && text_is( view.m_golds, "No splits" ) &&
			                   text_is( view.m_sum_of_best, dash );

			// cheats on at some point: faster, but not saved and not submitted.
			input.m_previous_pb = 600;
			input.m_ticks       = 500;
			input.m_split_count = 1;
			input.m_saved       = false;
			input.m_check = { false, true, false, 1u << static_cast< std::uint32_t >( run_mode::reason_t::cheats ) };
			cm::build_finish( input, view );
			const bool cheated = !view.m_new_pb && !view.m_saved && view.m_has_delta && !view.m_behind &&
			                     text_is( view.m_pb_label, "PB" ) &&
			                     text_is( view.m_status, "Not saved \xC2\xB7 cheats were on" ) &&
			                     text_is( view.m_fix, "Turn off sv_cheats" ) &&
			                     text_is( view.m_golds, "No golds saved \xC2\xB7 1 split" ) &&
			                     text_is( view.m_boards, "Not submitted to the boards" ) && !view.m_boards_problem &&
			                     view.m_split_count == 1 && !view.m_splits[ 0 ].m_gold;

			return practice && slower && first && cheated;
		}

		// the boards line, coop guests, the next chamber and a recorded partner's wait.
		bool finish_view_of_boards_and_next( cm::finish_input_t& input, cm::finish_view_t& view ) {
			// the same without the guard: the panel says the game may still submit it.
			input.m_guarded = false;
			cm::build_finish( input, view );
			const bool unguarded =
			    view.m_boards_problem &&
			    text_is( view.m_boards, "The game's own upload couldn't be blocked, so it may still submit this run" );

			// an attempt that counts in a session still marked as cheated: the game drops it.
			input.m_guarded       = true;
			input.m_saved         = true;
			input.m_check         = { false, true, false, 0 };
			input.m_cheat_session = true;
			cm::build_finish( input, view );
			const bool marked = view.m_saved && !view.m_boards_problem &&
			                    text_is( view.m_boards,
			                             "Not submitted: the game still counts this session as cheated" );
			input.m_cheat_session = false;

			// a legal test run is saved (in the test's own data) but never submitted.
			input.m_guarded = true;
			input.m_saved   = true;
			input.m_check   = { true, true, false, 0 };
			cm::build_finish( input, view );
			const bool test = view.m_saved && view.m_fix[ 0 ] == '\0' &&
			                  text_is( view.m_boards, "A test run: not submitted to the boards" );

			// a coop guest: the host's time, the host picks the next chamber.
			input.m_map        = "mp_coop_doors";
			input.m_check      = { false, true, false, 0 };
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			const bool guest = view.m_coop_guest && text_is( view.m_name, "Doors" ) &&
			                   text_is( view.m_boards, "The game submits it to the boards" ) &&
			                   text_is( view.m_next_label, "Next: Buttons" );

			// the last chamber has no next one; a map the browser doesn't list keeps its file name.
			input.m_map = "sp_a4_finale4";
			cm::build_finish( input, view );
			const bool last = view.m_next == -1 && view.m_next_name[ 0 ] == '\0' &&
			                  text_is( view.m_next_label, "Next chamber" ) && cm::next_chamber( -1 ) == -1;
			input.m_map = "my_workshop_map";
			cm::build_finish( input, view );
			const bool workshop = view.m_index == -1 && text_is( view.m_name, "my_workshop_map" ) &&
			                      view.m_eyebrow[ 0 ] == '\0';

			// a recorded partner that waited for the player: its row and
			// time; none without a wait.
			const bool no_wait     = !view.m_partner_waited && view.m_partner_wait[ 0 ] == '\0';
			input.m_partner_waited = 720;
			cm::build_finish( input, view );
			const bool waited = view.m_partner_waited && text_is( view.m_partner_wait, "12.00" );

			return unguarded && marked && test && guest && last && workshop && no_wait && waited;
		}

		// the panel's model: a new PB or not, golds, missing board data, an
		// attempt that wasn't saved and why, the boards line, the next chamber.
		// the panel's model: a new PB or not, golds, missing board data, an attempt that wasn't saved and why.
		bool test_cm_finish_view( ) {
			// Entry a gold, Button 0.30 off its gold, Exit a first gold.
			timer::live_split_t splits[ 3 ]{ { { "Entry", 112 }, 112, no_time, 118, true },
			                                 { { "Button", 310 }, 198, no_time, 180, false },
			                                 { { "Exit", 565 }, 255, no_time, no_time, true } };
			cm::finish_input_t  input{ };
			cm::finish_view_t   view{ };
			input.m_splits = splits;

			const bool new_pb = finish_view_of_a_new_pb( input, view );
			const bool others = finish_view_of_other_runs( input, view, splits );

			return finish_view_of_boards_and_next( input, view ) && new_pb && others;
		}

		bool log_watch( void* context, const char* title ) {
			return finish_action( context, ( std::string( "watch " ) + title ).c_str( ) );
		}

		// the comparisons as the client's timer would build them: the golds added up, and the WR without its Button
		// split.
		std::size_t fake_comparison( void*, timer::comparison_t comparison, split_t* splits, std::size_t capacity,
		                             std::int32_t& final_ticks ) {
			final_ticks = comparison == timer::comparison_t::best_segments  ? 540
			              : comparison == timer::comparison_t::world_record ? 500
			                                                                : no_time;

			if( capacity < 2 || final_ticks == no_time )
				return 0;

			splits[ 0 ] = { "Entry", comparison == timer::comparison_t::best_segments ? 110 : 120 };
			splits[ 1 ] = comparison == timer::comparison_t::best_segments ? split_t{ "Button", 300 }
			                                                               : split_t{ "Exit", 500 };

			return 2;
		}

		// the Splits tab opens at the timer's Compare against, and a
		// comparison picked on it changes only the tab: the setting, the
		// timer and the next opening keep theirs.
		bool test_cm_finish_compare( ) {
			Ui                     ui;
			Events                 events;
			Config                 config;
			timer::Timer           timer;
			timer::timer_sources_t timer_sources{ &events, nullptr, nullptr };
			timer_sources.m_config = &config;

			const setting_id_t setting{ timer.install( timer_sources ) ? config.find( timer::compare_setting )
			                                                           : invalid_setting };
			if( setting == invalid_setting || !config.set_text( setting, "best" ) )
				return false;

			// the comparisons as the client's timer would build them: the
			cm::finish_actions_t actions{ };
			actions.m_comparison = fake_comparison;

			cm::CmFinishScreen screen;

			if( !screen.install( { &ui, &events, actions, nullptr, { }, nullptr, &config } ) )
				return false;

			timer::live_split_t splits[ 2 ]{ { { "Entry", 112 }, 112, no_time, 118, true },
			                                 { { "Button", 310 }, 198, no_time, 180, false } };
			cm::finish_input_t  input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 565;
			input.m_previous_pb = 600;
			input.m_splits      = splits;
			input.m_split_count = 2;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			const auto& shown = screen.view( );
			const bool  defaulted =
			    screen.open( view, false ) && screen.comparison( ) == timer::comparison_t::best_segments &&
			    text_is( shown.m_gap_label, "Gap to Best segments" ) && text_is( shown.m_gap, "+0.41" ) &&
			    text_is( shown.m_splits[ 1 ].m_compare, "5.00" ) && text_is( shown.m_splits[ 1 ].m_delta, "+0.16" );
			screen.choose_comparison( static_cast< std::int32_t >( timer::comparison_t::world_record ) );
			const bool picked = screen.comparison( ) == timer::comparison_t::world_record &&
			                    text_is( shown.m_gap_label, "Gap to WR" ) && text_is( shown.m_gap, "+1.08" ) &&
			                    text_is( shown.m_splits[ 1 ].m_delta, dash ) &&
			                    std::strcmp( config.text( setting ), "best" ) == 0 &&
			                    timer.comparison( ) == timer::comparison_t::best_segments;
			screen.choose_comparison( static_cast< std::int32_t >( timer::comparison_count ) );
			const bool refused = screen.comparison( ) == timer::comparison_t::world_record;

			// the setting moves the next opening, never a pick on the tab.
			screen.close( );
			config.set_text( setting, "pb" );
			const bool reopened = screen.open( view, false ) &&
			                      screen.comparison( ) == timer::comparison_t::personal_best &&
			                      text_is( shown.m_gap_label, "Gap to PB" ) && text_is( shown.m_gap, dash );
			screen.close( );
			timer.remove( );

			return defaulted && picked && refused && reopened;
		}

		// opened, the columns move by the arrows, and N leaves before the next chamber starts.
		bool finish_screen_opens_and_goes_on( cm::CmFinishScreen& screen, Ui& ui, Events& events, finish_log_t& log,
		                                      const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// opened without a demo: the summary has the focus, so Enter
			// restarts; the arrows move between the columns and stop at the ends.
			const bool opened = screen.open( view, false ) && screen.showing( ) &&
			                    ui.showing( cm::CmFinishScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == 1 &&
			                    screen.column( ) == cm::finish_column_t::summary;
			frame( );
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			const bool right = screen.column( ) == cm::finish_column_t::board;
			screen.key( ui_key::left );
			screen.key( ui_key::left );
			screen.key( ui_key::left );
			const bool left = screen.column( ) == cm::finish_column_t::levels;
			screen.key( ui_key::right );
			screen.key( ui_key::w );
			const bool no_demo = screen.showing( ) && log.m_log.empty( ) && !screen.can( cm::finish_action_t::watch );

			// N closes the screen and leaves the map; the next chamber starts
			// from the menu, on its second frame there, so it gets the game's
			// own challenge mode session.
			screen.key( ui_key::n );
			const bool leaves = !screen.showing( ) && log.m_log == "leave;" &&
			                    events.listener_count( event_t::frame ) == 1;
			frame( );
			state.m_map[ 0 ] = '\0';
			frame( );
			const bool at_menu = log.m_log == "leave;";
			frame( );
			const bool next = leaves && at_menu && log.m_log == "leave;next sp_a1_intro4;" &&
			                  events.listener_count( event_t::frame ) == 0;
			copy_text( state.m_map, "sp_a1_intro3" );

			return all_checks( "finish screen", { opened, right, left, no_demo, next } );
		}

		// Enter and R restart, W watches the demo from the menu, a loading map closes, M goes to the menu.
		bool finish_screen_restarts_and_watches( cm::CmFinishScreen& screen, Ui& ui, Events& events, finish_log_t& log,
		                                         const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// Enter on the summary and R restart; W watches this attempt's
			// demo when it was recorded: it leaves the map, and the demo plays
			// from the menu, where the game doesn't stop it at once.
			screen.open( view, true );
			screen.key( ui_key::enter );
			screen.open( view, true );
			screen.key( ui_key::r );
			screen.open( view, true );
			screen.activate( cm::finish_action_t::watch );
			const bool watch_leaves = !screen.showing( ) &&
			                          log.m_log == "leave;next sp_a1_intro4;restart;restart;leave;";
			frame( );
			state.m_map[ 0 ] = '\0';
			frame( );
			frame( );
			const bool keys =
			    watch_leaves &&
			    log.m_log ==
			        "leave;next sp_a1_intro4;restart;restart;leave;watch Portal Gun \xC2\xB7 this run \xC2\xB7 9.41;" &&
			    events.listener_count( event_t::frame ) == 0;
			copy_text( state.m_map, "sp_a1_intro3" );

			// the map loading closes it.
			screen.open( view, true );
			state.m_loading = true;
			frame( );
			const bool closed = !screen.showing( ) && !ui.showing( cm::CmFinishScreen::screen_id );
			state.m_loading   = false;

			// M leaves the map and nothing starts from the menu: the main menu is there.
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::m );
			const bool menu = !screen.showing( ) && log.m_log == "leave;";
			frame( );
			state.m_map[ 0 ] = '\0';
			frame( );
			frame( );
			const bool main_menu = log.m_log == "leave;" && events.listener_count( event_t::frame ) == 0;

			return all_checks( "finish screen", { keys, closed, menu, main_menu } );
		}

		// a session from Practice goes back there, and a coop guest only restarts.
		bool finish_screen_returns_and_serves_guests( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                                              cm::finish_input_t& input, cm::finish_view_t& view,
		                                              game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// a session started from Practice goes back there once the
			// demo this screen played has ended, and then to the browser again.
			screen.set_chamber_list( cm::chamber_list_t::practice );
			copy_text( state.m_map, "sp_a1_intro3" );
			screen.open( view, true );
			screen.key( ui_key::w );
			frame( );
			state.m_map[ 0 ] = '\0';
			frame( );
			frame( );
			const bool watch_back = screen.chamber_list( ) == cm::chamber_list_t::practice &&
			                        screen.take_watch_list( ) == cm::chamber_list_t::practice &&
			                        screen.take_watch_list( ) == cm::chamber_list_t::browser;
			screen.set_chamber_list( cm::chamber_list_t::browser );
			copy_text( state.m_map, "sp_a1_intro3" );

			// a coop guest's host picks the next chamber; the guest restarts
			// as with its Restart key.
			input.m_map        = "mp_coop_doors";
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			copy_text( state.m_map, "mp_coop_doors" );
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::n );
			const bool guest = screen.showing( ) && log.m_log.empty( ) && screen.can( cm::finish_action_t::restart ) &&
			                   !screen.can( cm::finish_action_t::next );
			screen.key( ui_key::r );
			const bool restarted = !screen.showing( ) && log.m_log == "restart;";
			screen.open( view, true );
			screen.key( ui_key::escape );
			const bool escaped = !screen.showing( ) && log.m_log == "restart;";

			screen.remove( );

			return all_checks( "finish screen", { watch_back, guest, restarted, escaped } );
		}

		// the screen opens with a finish, its keys and buttons reach the
		// client, it closes with the map, and Next chamber, Main menu and a
		// picked chamber act only once the game is at its menu.
		bool test_cm_finish_screen( ) {
			Ui                   ui;
			Events               events;
			finish_log_t         log;
			cm::CmFinishScreen   screen;
			cm::finish_actions_t actions{ };
			actions.m_context = &log;
			actions.m_restart = log_restart;
			actions.m_next    = log_next;
			actions.m_leave   = log_leave;
			actions.m_watch   = log_watch;

			if( !screen.install( { &ui, &events, actions } ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 565;
			input.m_previous_pb = no_time;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );
			state.m_challenge_mode = true;

			const bool opens    = finish_screen_opens_and_goes_on( screen, ui, events, log, view, state );
			const bool restarts = finish_screen_restarts_and_watches( screen, ui, events, log, view, state );
			const bool returns  = finish_screen_returns_and_serves_guests( screen, events, log, input, view, state );

			screen.remove( );

			return opens && restarts && returns && !screen.open( view, true );
		}

		constexpr test_t tests[]{
		    { "cm finish gate", test_cm_finish_gate },
		    { "cm finish view", test_cm_finish_view },
		    { "cm finish coop splits", test_cm_finish_coop_splits },
		    { "cm finish screen", test_cm_finish_screen },
		    { "cm finish compare", test_cm_finish_compare },
		};
	}

	test_table_t cm_finish_tests( ) noexcept {
		return make_table( tests );
	}
}
