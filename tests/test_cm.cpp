#include "run/attempts.h"
#include "boards/boards.h"
#include "menus/chamber_backdrop.h"
#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_finish_board.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_model.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "events.h"
#include "menus/menu_screen.h"
#include "elements/row_window.h"
#include "run/run_mode.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "run/timer.h"
#include "ui.h"
#include "render/ui_image.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <thread>

namespace p2sr::tests {
	namespace {
		constexpr const char* dash = "\xE2\x80\x94";

		// prints the checks that failed, by their place in the list.
		bool all_checks( const char* what, std::initializer_list< bool > results ) {
			bool        all   = true;
			std::size_t index = 0;

			for( const bool result : results ) {
				if( !result )
					std::printf( "  %s check %zu failed\n", what, index );

				all = all && result;
				++index;
			}

			return all;
		}

		// a store in a temp folder, read back after the worker wrote it.
		struct cm_store_t {
			TempFolder m_folder{ "cm" };
			Store      m_store;

			~cm_store_t( ) {
				m_store.close( );
			}

			void record( const char* map, attempt_result_t result, std::int32_t ticks, std::int64_t started_at = 0 ) {
				attempt_t attempt{ };
				copy_text( attempt.m_map, map );
				copy_text( attempt.m_category, timer::cm_category );
				attempt.m_result     = result;
				attempt.m_ticks      = ticks;
				attempt.m_started_at = started_at;
				m_store.record_attempt( attempt, nullptr, 0 );
			}

			// chapter 1: Container Ride and Portal Carousel (9.41, three
			// attempts) have PBs. chapter 9: every chamber has one.
			bool fill( ) {
				if( !m_store.open( m_folder.path( ) ) )
					return false;

				record( "sp_a1_intro1", attempt_result_t::finished, 835 );
				record( "sp_a1_intro2", attempt_result_t::reset, 300 );
				record( "sp_a1_intro2", attempt_result_t::finished, 572 );
				record( "sp_a1_intro2", attempt_result_t::finished, 565 );

				for( const char* map : { "sp_a4_finale1", "sp_a4_finale2", "sp_a4_finale3", "sp_a4_finale4" } )
					record( map, attempt_result_t::finished, 1000 );

				m_store.close( );
				return m_store.open( m_folder.path( ) );
			}
		};

		// the boards know Portal Carousel: WR 8.83 (530 ticks), rank 142.
		bool fake_board( void*, const char* map, cm::board_entry_t& entry ) {
			if( std::strcmp( map, "sp_a1_intro2" ) != 0 )
				return false;

			entry = { 530, 142 };
			return true;
		}

		// the player's own board times, as the store keeps them:
		// Container Ride better than the local 835, Portal Carousel the same
		// 565 as the local PB, Portal Gun on the board only.
		void set_board_pbs( Store& store ) {
			const board_pb_t pbs[]{ { "sp_a1_intro1", 800, 1760000000 },
			                        { "sp_a1_intro2", 565, 1780000000 },
			                        { "sp_a1_intro3", 400, 1770000000 } };
			store.set_board_pbs( timer::cm_category, pbs, 3 );
		}

		// Container Ride's changelog: 800, and 900 a year earlier.
		std::size_t pb_board_history( void*, const char* map, cm::pb_record_t* records, std::size_t capacity ) {
			if( std::strcmp( map, "sp_a1_intro1" ) != 0 || capacity < 2 )
				return 0;

			records[ 0 ] = { 800, 1760000000, true, false };
			records[ 1 ] = { 900, 1730000000, true, false };

			return 2;
		}

		// rows per chapter in game order, PB, attempts and gap; the sum only
		// for a chapter where every chamber has a PB; a search across chapters.
		bool test_cm_rows( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			const cm::board_source_t board{ &fake_board, nullptr, nullptr };
			cm::chamber_row_t        rows[ cm::max_rows ]{ };
			const std::size_t        count = cm::build_rows( store.m_store, 0, "", board, rows, cm::max_rows );
			const bool chapter = count == 9 && rows[ 0 ].m_index == 0 && text_is( rows[ 0 ].m_number, "01" ) &&
			                     text_is( rows[ 0 ].m_name, "Container Ride" ) && rows[ 0 ].m_has_pb &&
			                     text_is( rows[ 0 ].m_world_record, dash ) && !rows[ 0 ].m_has_gap &&
			                     text_is( rows[ 0 ].m_gap, dash ) && rows[ 0 ].m_attempts == 1 &&
			                     text_is( rows[ 1 ].m_pb, "9.41" ) && text_is( rows[ 1 ].m_world_record, "8.83" ) &&
			                     rows[ 1 ].m_has_gap && rows[ 1 ].m_gap_behind && text_is( rows[ 1 ].m_gap, "+0.58" ) &&
			                     rows[ 1 ].m_attempts == 3 && !rows[ 7 ].m_has_pb && text_is( rows[ 7 ].m_pb, dash ) &&
			                     rows[ 7 ].m_attempts == 0 && text_is( rows[ 8 ].m_name, "Incinerator" ) &&
			                     text_is( rows[ 8 ].m_number, "09" );

			// no boards: every WR and gap is "—".
			cm::build_rows( store.m_store, 0, "", { nullptr, nullptr, nullptr }, rows, cm::max_rows );
			const bool unboarded = text_is( rows[ 1 ].m_world_record, dash ) && !rows[ 1 ].m_has_gap;

			// coop course 1 starts with Doors, numbered from 1 again.
			const std::size_t coop_count = cm::build_rows( store.m_store, 9, nullptr, board, rows, cm::max_rows );
			const bool        coop       = coop_count == 6 && text_is( rows[ 0 ].m_name, "Doors" ) &&
			                  text_is( rows[ 0 ].m_number, "01" );

			// chapter 1 lacks PBs, so no sum; chapter 9 sums all four.
			cm::summary_t summary{ };
			cm::build_summary( store.m_store, 0, summary );
			const bool partial = text_is( summary.m_sum, dash ) && text_is( summary.m_completed, "2 / 9" );
			char       expected[ 16 ]{ };
			timer::format_time( 4000, expected, sizeof( expected ) );
			cm::build_summary( store.m_store, 8, summary );
			const bool full = text_is( summary.m_sum, expected ) && text_is( summary.m_completed, "4 / 4" );

			// a search ignores case and the chapter, and keeps game order.
			const std::size_t found  = cm::build_rows( store.m_store, 5, "LASER", board, rows, cm::max_rows );
			bool              search = found >= 10;

			for( std::size_t row = 0; row < found; ++row )
				search = search && contains_without_case( rows[ row ].m_name, "laser" ) &&
				         ( row == 0 || rows[ row ].m_index > rows[ row - 1 ].m_index );

			search            = search && cm_maps[ rows[ found - 1 ].m_index ].m_mode == cm_mode_t::coop;
			const bool single = cm::build_rows( store.m_store, 5, "portal gun", board, rows, cm::max_rows ) == 1 &&
			                    rows[ 0 ].m_index == 2 &&
			                    cm::build_rows( store.m_store, 0, "no such chamber", board, rows, cm::max_rows ) == 0;

			return chapter && unboarded && coop && partial && full && search && single;
		}

		// the tabs reach single player chapters and coop courses; titles.
		bool test_cm_chapters( ) {
			std::array< cm::chapter_tab_t, cm::chapter_count > tabs{ };
			cm::build_tabs( tabs );
			char subtitle[ 96 ]{ };
			cm::format_subtitle( 0, "", 0, subtitle, sizeof( subtitle ) );
			const bool chapter = text_is( subtitle, "Chapter 1 \xC2\xB7 The Courtesy Call" );
			cm::format_subtitle( 10, nullptr, 0, subtitle, sizeof( subtitle ) );
			const bool coop = text_is( subtitle, "Coop course 2 \xC2\xB7 Mass and Velocity" );
			cm::format_subtitle( 0, "jazz", 1, subtitle, sizeof( subtitle ) );
			const bool search = text_is( subtitle, "1 chamber match \xE2\x80\x9Cjazz\xE2\x80\x9D" );

			return cm::chapter_count == 15 && text_is( tabs[ 0 ].m_label, "1" ) && text_is( tabs[ 8 ].m_label, "9" ) &&
			       text_is( tabs[ 9 ].m_label, "1" ) && tabs[ 14 ].m_index == 14 &&
			       cm::chapter_of( "mp_coop_doors" ) == 9 && cm::chapter_of( "sp_a2_intro" ) == 0 &&
			       cm::chapter_of( "nope" ) == 0 && cm::map_index( "sp_a1_intro4" ) == 3 &&
			       cm::map_index( "nope" ) == -1 && chapter && coop && search;
		}

		// the panel of a chamber with twenty attempts: its labels, and the graph's bars.
		bool detail_panel_is_right( const cm::detail_t& detail ) {
			bool pb_bar{ };
			bool heights = detail.m_bar_count == attempts::max_graph_bars;

			for( std::size_t bar = 0; bar < detail.m_bar_count; ++bar ) {
				pb_bar  = pb_bar || detail.m_bars[ bar ].m_pb;
				heights = heights && ( detail.m_bars[ bar ].m_pb ? detail.m_bars[ bar ].m_height == 22
				                                                 : detail.m_bars[ bar ].m_height >= 28 &&
				                                                       detail.m_bars[ bar ].m_height <= 94 );
			}

			return text_is( detail.m_eyebrow, "Chamber 02 \xC2\xB7 Chapter 1" ) &&
			       text_is( detail.m_name, "Portal Carousel" ) && text_is( detail.m_pb, "9.41" ) &&
			       text_is( detail.m_world_record, "8.83" ) && text_is( detail.m_gap, "+0.58" ) &&
			       text_is( detail.m_rank, "#142" ) && pb_bar && heights &&
			       detail.m_bars[ attempts::max_graph_bars - 1 ].m_height == 94 &&
			       std::strstr( detail.m_median, "highlighted bar is your PB" ) &&
			       text_is( detail.m_session, "No attempts this session" ) && detail.m_reset_count == 0;
		}

		// the panel: PB, the boards' numbers, the history graph's bars and
		// median, and this session's attempts.
		bool test_cm_detail( ) {
			cm_store_t store;

			if( !store.m_store.open( store.m_folder.path( ) ) )
				return false;

			// 20 finished attempts: the newest 16 show, the PB (565) among them.
			for( std::int32_t index = 0; index < 20; ++index )
				store.record( "sp_a1_intro2", attempt_result_t::finished, index == 14 ? 565 : 600 + index * 5 );

			store.m_store.close( );

			if( !store.m_store.open( store.m_folder.path( ) ) )
				return false;

			Events                 events;
			timer::Timer           timer;
			attempts::SessionStats session;
			game_state_t           state{ };
			state.m_interval_per_tick = default_interval_per_tick;

			if( !session.install( { &events, &timer } ) || !timer.install( { &events, nullptr, nullptr } ) )
				return false;

			cm::detail_t detail{ };
			cm::build_detail( store.m_store, &session, false, 1, { &fake_board, nullptr, nullptr }, detail );
			const bool panel = detail_panel_is_right( detail );

			// two attempts this session: one reset, one finished.
			events.dispatch( map_loaded_event_t{ "sp_a1_intro2" } );
			state.m_tick = 100;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			events.dispatch( cm_timer_start_event_t{ 100 } );
			events.dispatch( restart_event_t{ "", 150 } );
			state.m_tick = 200;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			events.dispatch( cm_timer_start_event_t{ 200 } );
			events.dispatch( cm_timer_stop_event_t{ 800, 600, true } );
			cm::build_detail( store.m_store, &session, false, 1, { nullptr, nullptr, nullptr }, detail );
			const bool played = text_is( detail.m_session, "This session 1 / 2 \xC2\xB7 50% \xC2\xB7 best 10.00" ) &&
			                    text_is( detail.m_rank, dash ) && text_is( detail.m_gap, dash ) && !detail.m_has_gap;

			// a chamber never played, and no chamber.
			cm::build_detail( store.m_store, nullptr, false, 0, { nullptr, nullptr, nullptr }, detail );

			// a chamber never played: the empty graph says it once.
			const bool fresh = detail.m_bar_count == 0 && text_is( detail.m_median, "" ) &&
			                   text_is( detail.m_session, "" ) && text_is( detail.m_pb, dash );
			cm::build_detail( store.m_store, nullptr, false, -1, { nullptr, nullptr, nullptr }, detail );

			timer.remove( );
			session.remove( );

			return panel && played && fresh && detail.m_index == -1;
		}

		// where the store's PB comes from, and the two histories merged.
		bool pb_sources_and_merge( ) {
			const auto source_of = []( std::int32_t pb, std::int32_t local, std::int32_t board ) {
				return cm::pb_source( { pb, 0, 0, 0, 0, no_time, local, board } );
			};

			const bool picks = source_of( no_time, no_time, no_time ) == cm::pb_source_t::none &&
			                   source_of( 500, 500, no_time ) == cm::pb_source_t::local &&
			                   source_of( 450, no_time, 450 ) == cm::pb_source_t::board &&
			                   source_of( 450, 500, 450 ) == cm::pb_source_t::board &&
			                   source_of( 440, 440, 450 ) == cm::pb_source_t::local &&
			                   source_of( 450, 450, 450 ) == cm::pb_source_t::both;

			// local 560 (set at 1000) and 600 (at 500); the board has 560 a
			// little later, 580 twice, and 600 earlier than the local one.
			pb_t local[ 2 ]{ };
			local[ 0 ].m_ticks  = 560;
			local[ 0 ].m_set_at = 1000;
			local[ 1 ].m_ticks  = 600;
			local[ 1 ].m_set_at = 500;
			const cm::pb_record_t board[]{ { 560, 1200, true, false },
			                               { 580, 800, true, false },
			                               { 580, 790, true, false },
			                               { 600, 400, true, false } };
			cm::pb_record_t       merged[ 8 ]{ };
			const std::size_t     count = cm::merge_history( local, 2, board, 4, merged, 8 );
			const bool            merge = count == 3 && merged[ 0 ].m_ticks == 560 && merged[ 0 ].m_set_at == 1000 &&
			                   merged[ 0 ].m_board && merged[ 0 ].m_local && merged[ 1 ].m_ticks == 580 &&
			                   merged[ 1 ].m_set_at == 790 && merged[ 1 ].m_board && !merged[ 1 ].m_local &&
			                   merged[ 2 ].m_ticks == 600 && merged[ 2 ].m_set_at == 400 && merged[ 2 ].m_local;
			const bool cut     = cm::merge_history( local, 2, board, 4, merged, 2 ) == 2 && merged[ 1 ].m_ticks == 580;
			const bool nothing = cm::merge_history( nullptr, 0, nullptr, 0, merged, 8 ) == 0 &&
			                     cm::merge_history( local, 2, nullptr, 0, merged, 8 ) == 2 && !merged[ 0 ].m_board;

			// a local PB slower than a board time set before it never
			// was the PB; one set before that board time still was.
			const cm::pb_record_t faster[]{ { 550, 900, true, false } };
			const bool            beaten = cm::merge_history( local, 2, faster, 1, merged, 8 ) == 2 &&
			                    merged[ 0 ].m_ticks == 550 && merged[ 1 ].m_ticks == 600 && merged[ 1 ].m_local;

			return picks && merge && cut && nothing && beaten;
		}

		// the table, the sum and the panel with board times.
		bool table_and_panel_use_board_pbs( ) {
			// the table, the sum and the panel with board times.
			cm_store_t store;

			if( !store.m_store.open( store.m_folder.path( ) ) )
				return false;

			store.record( "sp_a1_intro1", attempt_result_t::finished, 835, 1780000000 );
			store.record( "sp_a1_intro2", attempt_result_t::finished, 565, 1780000000 );
			store.m_store.close( );

			if( !store.m_store.open( store.m_folder.path( ) ) )
				return false;

			set_board_pbs( store.m_store );
			const cm::board_source_t source{ nullptr, nullptr, &pb_board_history };
			cm::chamber_row_t        rows[ cm::max_rows ]{ };
			char                     board_time[ 16 ]{ };
			char                     board_only[ 16 ]{ };
			timer::format_time( 800, board_time, sizeof( board_time ) );
			timer::format_time( 400, board_only, sizeof( board_only ) );
			const bool table = cm::build_rows( store.m_store, 0, "", source, rows, cm::max_rows ) == 9 &&
			                   text_is( rows[ 0 ].m_pb, board_time ) && text_is( rows[ 1 ].m_pb, "9.41" ) &&
			                   rows[ 2 ].m_has_pb && text_is( rows[ 2 ].m_pb, board_only ) &&
			                   text_is( rows[ 2 ].m_world_record, dash ) && rows[ 2 ].m_attempts == 0 &&
			                   !rows[ 3 ].m_has_pb;

			cm::summary_t summary{ };
			cm::build_summary( store.m_store, 0, summary );
			const bool sum = text_is( summary.m_completed, "3 / 9" );

			// Container Ride: the board's 800 is the PB; the local 835,
			// set after it, never was, so the history is the board's 800 and 900.
			cm::detail_t detail{ };
			cm::build_detail( store.m_store, nullptr, false, 0, source, detail );
			const bool board_pb = detail.m_pb_source == cm::pb_source_t::board && text_is( detail.m_pb, board_time ) &&
			                      text_is( detail.m_pb_note, "From the boards" ) && detail.m_history_count == 2 &&
			                      text_is( detail.m_history[ 0 ].m_time, board_time ) &&
			                      text_is( detail.m_history[ 0 ].m_source, "Board" ) &&
			                      text_is( detail.m_history[ 0 ].m_date, "2025-10-09 08:53" ) &&
			                      detail.m_history[ 1 ].m_date[ 0 ] != '\0';

			// Portal Carousel: the same time on both; Portal Gun: the board only.
			cm::build_detail( store.m_store, nullptr, false, 1, source, detail );
			const bool same = detail.m_pb_source == cm::pb_source_t::both &&
			                  text_is( detail.m_pb_note, "Set with the client, on the boards" ) &&
			                  detail.m_history_count == 1 && text_is( detail.m_history[ 0 ].m_source, "Client" );
			cm::build_detail( store.m_store, nullptr, false, 2, source, detail );
			const bool only = detail.m_pb_source == cm::pb_source_t::board && detail.m_has_pb &&
			                  detail.m_history_count == 0;
			cm::build_detail( store.m_store, nullptr, false, 3, source, detail );
			const bool none = detail.m_pb_source == cm::pb_source_t::none && detail.m_pb_note[ 0 ] == '\0' &&
			                  !detail.m_has_pb;

			return table && sum && board_pb && same && only && none;
		}

		// where the store's PB (the better of the local and board PB) comes
		// from, and the two histories merged newest first, each time once.
		bool test_cm_board_pbs( ) {
			const bool merged = pb_sources_and_merge( );

			return table_and_panel_use_board_pbs( ) && merged;
		}

		// what the browser asked the client to do, and the feature rows it switches.
		struct cm_actions_log_t {
			std::string      m_log;
			feature_values_t m_values{ };
			bool             m_partner{ };
			std::size_t      m_run_modes{ };  // Play's switches to Run mode

			static cm_actions_log_t& of( void* context ) {
				return *static_cast< cm_actions_log_t* >( context );
			}

			static bool play( void* context, const char* map ) {
				of( context ).m_log += std::string( "play:" ) + map + " ";
				return true;
			}

			static bool practice( void* context, const char* map ) {
				of( context ).m_log += std::string( "practice:" ) + map + " ";
				return true;
			}

			static bool partner( void* context ) {
				return of( context ).m_partner;
			}

			static void run_mode( void* context ) {
				++of( context ).m_run_modes;
			}

			// auto_restart isn't installed: it can't be switched on.
			static int feature( void* context, feature_t which, bool& available ) {
				available = which != feature_t::auto_restart;
				return of( context ).m_values[ static_cast< std::size_t >( which ) ];
			}

			static bool set_feature( void* context, feature_t which, int value ) {
				cm_actions_log_t& log = of( context );
				log.m_log += std::string( "set:" ) + feature_info( which ).m_name + "=" + std::to_string( value ) + " ";

				if( which == feature_t::auto_restart && value )
					return false;

				log.m_values[ static_cast< std::size_t >( which ) ] = value;
				return true;
			}

			cm::cm_actions_t actions( ) {
				cm::cm_actions_t out{ };
				out.m_context     = this;
				out.m_play        = play;
				out.m_practice    = practice;
				out.m_partner     = partner;
				out.m_run_mode    = run_mode;
				out.m_feature     = feature;
				out.m_set_feature = set_feature;

				return out;
			}
		};

		// it opens at Continue's chamber; the arrows, the search and the chapter tabs move the selection.
		bool screen_opens_and_moves( cm::CmScreen& screen, Ui& ui, Events& events ) {
			// it opens at Continue's chamber, built once; reopening doesn't rebuild.
			const bool opened = screen.open( ) && ui.showing( cm::CmScreen::screen_id ) && screen.chapter( ) == 0 &&
			                    screen.selected( ) == 2 && screen.row_count( ) == 9 &&
			                    events.listener_count( event_t::frame ) == 1 &&
			                    !screen.panel( ).toggle_value( cm::toggle_t::pb_ghost ) &&
			                    screen.panel( ).toggle_value( cm::toggle_t::record_demo );
			screen.close( );
			const bool closed = !ui.showing( cm::CmScreen::screen_id ) && events.listener_count( event_t::frame ) == 0;
			screen.open( );
			const bool once = screen.builds( ) == 1;

			// Down and Up move through the chapter and stop at its ends; Right
			// and Left change the chapter and rebuild.
			screen.key( 93 );
			const bool down = screen.selected( ) == 3;

			for( int press = 0; press < 5; ++press )
				screen.key( 91 );

			const bool top = screen.selected( ) == 0;
			screen.key( 92 );
			const bool next = screen.chapter( ) == 1 && screen.selected( ) == 9 && screen.builds( ) == 2;
			screen.key( 90 );
			screen.key( 90 );
			const bool back = screen.chapter( ) == 0 && screen.selected( ) == 0 && screen.builds( ) == 3;

			// a search across chapters, then a chapter ends it.
			screen.search( "jazz" );
			const bool searched = screen.row_count( ) == 1 && screen.selected( ) == 3;
			screen.select_chapter( 9 );
			const bool coop = screen.row_count( ) == 6 && screen.selected( ) == 60;
			screen.select_chamber( 1 );

			return opened && closed && once && down && top && next && back && searched && coop;
		}

		// the keys and actions reach the client, the toggles switch, and Continue remembers.
		bool screen_plays_and_toggles( cm::CmScreen& screen, Config& config, setting_id_t last, cm_actions_log_t& log,
		                               const std::string& expected ) {
			// Enter plays in Run mode and Continue remembers; G toggles the ghost; a row
			// that can't switch stays off; Practice; no Watch until it can be.
			screen.key( 72 );
			const bool remembered = std::strcmp( config.text( last ), "sp_a1_intro2" ) == 0 && log.m_run_modes == 1;
			screen.key( 18 );
			const bool ghost = screen.panel( ).toggle_value( cm::toggle_t::pb_ghost );
			screen.panel( ).toggle( cm::toggle_t::auto_restart );
			screen.panel( ).toggle( cm::toggle_t::record_demo );
			const bool switches = !screen.panel( ).toggle_value( cm::toggle_t::auto_restart ) &&
			                      !screen.panel( ).toggle_value( cm::toggle_t::record_demo );
			screen.select_chamber( 3 );
			screen.practice( );
			const bool practiced = std::strcmp( config.text( last ), "sp_a1_intro4" ) == 0 && !screen.watch( );

			if( log.m_log != expected )
				std::printf( "  got: %s\n", log.m_log.c_str( ) );

			return remembered && ghost && switches && practiced;
		}

		// the store catching up rebuilds the browser; a map or Escape closes it.
		bool screen_rebuilds_and_closes( cm::CmScreen& screen, cm_store_t& store, Ui& ui, Events& events ) {
			// the store catching up rebuilds the open browser at its next frame.
			const std::uint32_t builds   = screen.builds( );
			const std::uint32_t revision = store.m_store.revision( );
			store.record( "sp_a1_intro5", attempt_result_t::finished, 700 );
			const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::seconds{ 5 };
			while( store.m_store.revision( ) == revision && std::chrono::steady_clock::now( ) < deadline )
				std::this_thread::sleep_for( std::chrono::milliseconds{ 5 } );

			game_state_t state{ };
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			const bool rebuilt = screen.builds( ) == builds + 1;

			// a running map closes it; Escape closes it too.
			std::snprintf( state.m_map, sizeof( state.m_map ), "sp_a1_intro2" );
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			const bool left = !screen.showing( ) && events.listener_count( event_t::frame ) == 0;
			screen.open( );
			screen.key( 81 );
			const bool escaped = !screen.showing( ) && !ui.showing( cm::CmScreen::screen_id );

			return rebuilt && left && escaped;
		}

		// the console's play selects a chamber; a coop one needs a partner first.
		bool screen_plays_from_console( cm::CmScreen& screen, cm_actions_log_t& log ) {
			// the console's play and a session's next chamber select the chamber in the player's mode;
			// a coop one says it needs a partner and doesn't start until there is one.
			const std::size_t run_modes = log.m_run_modes;
			const std::size_t asked     = log.m_log.size( );
			const bool        alone     = !screen.play_map( "mp_coop_doors" ) && screen.chapter( ) == 9 &&
			                   screen.selected( ) == 60 && screen.needs_partner( ) && !screen.practice( ) &&
			                   log.m_log.size( ) == asked;
			log.m_partner        = true;
			const bool partnered = screen.play_map( "mp_coop_doors" ) && !screen.needs_partner( ) &&
			                       log.m_log.find( "play:mp_coop_doors" ) == asked;
			log.m_partner      = false;
			const bool single  = screen.play_map( "sp_a1_intro2" ) && !screen.needs_partner( );
			const bool console = alone && partnered && single && !screen.play_map( "nope" ) &&
			                     log.m_run_modes == run_modes;

			return console;
		}

		// keys, actions, toggles, remembering for Continue, and building only
		// when the store or the chapter changed, with no frame while closed.
		bool test_cm_screen( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui               ui;
			Config           config;
			Events           events;
			cm_actions_log_t log;
			log.m_values[ static_cast< std::size_t >( feature_t::auto_demos ) ] = 1;
			const setting_id_t last = config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu",
			                                        "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			config.set_text( last, "sp_a1_intro3" );

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = log.actions( );

			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			const std::string expected =
			    "play:sp_a1_intro2 set:pb_ghost=1 set:auto_restart=1 set:auto_demos=0 practice:sp_a1_intro4 ";
			const bool moves    = screen_opens_and_moves( screen, ui, events );
			const bool acts     = screen_plays_and_toggles( screen, config, last, log, expected );
			const bool rebuilds = screen_rebuilds_and_closes( screen, store, ui, events );
			const bool console  = screen_plays_from_console( screen, log );

			screen.remove( );

			return moves && acts && rebuilds && console && log.m_log.find( expected ) == 0 &&
			       events.listener_count( event_t::mode_changed ) == 0;
		}

		// coop maps start only as the host of a session whose partner is
		// known to be there.
		bool test_cm_coop_start( ) {
			const bool maps = cm::coop_map( "mp_coop_doors" ) && cm::coop_map( "mp_coop_lobby_3" ) &&
			                  !cm::coop_map( "sp_a1_intro1" ) && !cm::coop_map( nullptr );
			const bool host = cm::coop_partner_ready( coop_role_t::host, coop_partner_t::stock ) &&
			                  cm::coop_partner_ready( coop_role_t::host, coop_partner_t::p2sr ) &&
			                  cm::coop_partner_ready( coop_role_t::host, coop_partner_t::splitscreen );
			const bool refused = !cm::coop_partner_ready( coop_role_t::none, coop_partner_t::none ) &&
			                     !cm::coop_partner_ready( coop_role_t::host, coop_partner_t::unknown ) &&
			                     !cm::coop_partner_ready( coop_role_t::host, coop_partner_t::none ) &&
			                     !cm::coop_partner_ready( coop_role_t::guest, coop_partner_t::p2sr );

			// from the Practice screen, outside a coop session: Solo Co-op;
			// a session's host or guest doesn't leave it.
			const bool solo = cm::practice_solo_coop( "mp_coop_doors", coop_role_t::none ) &&
			                  !cm::practice_solo_coop( "sp_a1_intro1", coop_role_t::none ) &&
			                  !cm::practice_solo_coop( nullptr, coop_role_t::none ) &&
			                  !cm::practice_solo_coop( "mp_coop_doors", coop_role_t::host ) &&
			                  !cm::practice_solo_coop( "mp_coop_doors", coop_role_t::guest );

			return maps && host && refused && solo;
		}

		// which level starts clear the session's cheat mark.
		bool test_cm_cheat_mark( ) {
			game_state_t single{ };
			single.m_challenge_mode   = true;
			game_state_t host         = single;
			host.m_coop_role          = coop_role_t::host;
			game_state_t guest        = single;
			guest.m_coop_role         = coop_role_t::guest;
			game_state_t campaign     = single;
			campaign.m_challenge_mode = false;
			game_state_t demo         = single;
			demo.m_demo_playback      = true;
			const auto clears = []( const game_state_t& state, const char* map, run_mode_t mode = run_mode_t::run,
			                        std::int32_t cheats = 0 ) {
				return cm::clears_cheat_mark( mode, state, map, cheats );
			};

			const bool cleared = clears( single, "sp_a1_intro3" ) && clears( host, "mp_coop_doors" );
			const bool cheats  = !clears( single, "sp_a1_intro3", run_mode_t::run, 1 ) &&
			                    !clears( host, "mp_coop_doors", run_mode_t::run, 1 );
			const bool practice = !clears( single, "sp_a1_intro3", run_mode_t::practice ) &&
			                      !clears( host, "mp_coop_doors", run_mode_t::practice );
			const bool others = !clears( guest, "mp_coop_doors" ) && !clears( guest, "sp_a1_intro3" ) &&
			                    !clears( single, "mp_coop_doors" ) && !clears( campaign, "sp_a1_intro3" ) &&
			                    !clears( demo, "sp_a1_intro3" ) && !clears( single, nullptr );

			return cleared && cheats && practice && others;
		}

		// every chamber's picture is shipped, decodes, and is named by its
		// board id; anything else has none.
		bool test_chamber_pictures( ) {
			char picture[ 48 ];

			if( !chamber_picture( "sp_a1_intro3", picture, sizeof( picture ) ) ||
			    !text_is( picture, "/p2sr/theme/chambers/47458.jpg" ) )
				return false;

			if( chamber_picture( "sp_a2_bts6", picture, sizeof( picture ) ) || picture[ 0 ] ||
			    chamber_picture( "", picture, sizeof( picture ) ) ||
			    chamber_picture( nullptr, picture, sizeof( picture ) ) ||
			    chamber_picture( "sp_a1_intro3", picture, 12 ) || picture[ 0 ] )
				return false;

			for( const cm_map_t& map : cm_maps ) {
				if( !chamber_picture( map.m_file, picture, sizeof( picture ) ) )
					return false;

				// "/p2sr/theme/" is the theme folder, src/ui/theme here.
				const std::string bytes = read_text( fixture_path(
				    ( std::string{ "../src/ui/theme/" } + ( picture + std::strlen( "/p2sr/theme/" ) ) ).c_str( ) ) );
				image_t           image;

				if( !decode_jpeg( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), image ) ||
				    image.m_width != 512 || image.m_height != 133 ) {
					std::printf( "  %s: %s doesn't decode to 512x133\n", map.m_file, picture );
					return false;
				}
			}

			return true;
		}

		// a change shows at once, changes right after it wait until they
		// settle; the slideshow leads with the given chamber, never repeats
		// within a round and drifts only while it cycles.
		bool test_chamber_backdrop( ) {
			ChamberBackdrop backdrop;
			const bool      first = backdrop.select( "sp_a1_intro3" ) && backdrop.front( ) == 1 &&
			                   text_is( backdrop.decorator( 1 ),
			                            "image( /p2sr/theme/chambers/47458.jpg cover center center )" ) &&
			                   text_is( backdrop.decorator( 0 ), "none" ) && backdrop.motion( 1 ) == 0;
			const bool quick = !backdrop.select( "sp_a1_intro4" ) && !backdrop.select( "sp_a1_intro5" ) &&
			                   text_is( backdrop.map( ), "sp_a1_intro3" ) && !backdrop.tick( 0.1f ) &&
			                   !backdrop.select( "sp_a1_intro5" );
			const bool settled = backdrop.tick( 0.1f ) && text_is( backdrop.map( ), "sp_a1_intro5" ) &&
			                     backdrop.front( ) == 0 && !backdrop.tick( 1.0f ) && !backdrop.select( "sp_a1_intro5" );

			// show( ) doesn't wait; a map without a picture shows the plain background.
			const bool plain = backdrop.select( "sp_a1_intro6" ) && backdrop.show( "sp_a2_bts6" ) &&
			                   text_is( backdrop.decorator( backdrop.front( ) ), "none" ) &&
			                   !backdrop.show( "sp_a2_bts6" );

			const bool started = backdrop.start_slideshow( "mp_coop_doors", 7u, true ) &&
			                     text_is( backdrop.map( ), "mp_coop_doors" ) && backdrop.cycling( ) &&
			                     backdrop.motion( backdrop.front( ) ) == 1;
			std::string seen   = std::string{ backdrop.map( ) } + ";";
			bool        unique = true;
			bool        drifts = true;

			for( std::size_t slide = 1; slide < cm_map_count; ++slide ) {
				const std::int32_t layer  = backdrop.front( ) == 0 ? 1 : 0;
				const std::int32_t before = backdrop.motion( layer );

				if( !backdrop.tick( ChamberBackdrop::slide_seconds ) )
					return false;

				const std::string map = std::string{ backdrop.map( ) } + ";";
				unique                = unique && seen.find( ";" + map ) == std::string::npos && seen.find( map ) != 0;
				drifts                = drifts && backdrop.front( ) == layer && backdrop.motion( layer ) != before &&
				         backdrop.motion( layer ) != 0;
				seen += map;
			}

			// stopped, nothing moves; without cycling a random still picture.
			const bool stopped = backdrop.stop( ) && backdrop.motion( 0 ) == 0 && backdrop.motion( 1 ) == 0 &&
			                     !backdrop.tick( 60.0f );
			const bool still = backdrop.start_slideshow( "sp_a2_bts6", 7u, false ) && find_cm_map( backdrop.map( ) ) &&
			                   !backdrop.cycling( ) && backdrop.motion( backdrop.front( ) ) == 0 &&
			                   !backdrop.tick( 60.0f );

			return first && quick && settled && plain && started && unique && drifts && stopped && still;
		}

		// the row is hidden without a timer, and lists the comparisons with one; a pick applies.
		bool compare_row_lists_and_picks( cm::CmScreen& screen, Events& events, Config& config, cm_store_t& store,
		                                  timer::Timer& timer ) {
			const bool hidden = screen.panel( ).comparison_text( )[ 0 ] == '\0' &&
			                    !screen.panel( ).choose_comparison( 0 ) && !screen.panel( ).dropdown( ).open( 0 );
			screen.close( );

			timer::timer_sources_t timer_sources{ &events, &store.m_store, nullptr };
			timer_sources.m_config = &config;

			if( !timer.install( timer_sources ) || !screen.open( ) )
				return false;

			const setting_id_t setting = config.find( timer::compare_setting );
			const auto         owner   = static_cast< std::int32_t >( setting );
			const bool         shown   = std::strcmp( screen.panel( ).comparison_text( ), "Personal best" ) == 0;

			// the list holds the entries with the current one marked; a pick applies.
			const bool listed = screen.panel( ).dropdown( ).open( owner ) &&
			                    screen.panel( ).dropdown( ).count( ) == timer::comparison_count &&
			                    std::strcmp( screen.panel( ).dropdown( ).label( 1 ), "Best segments" ) == 0 &&
			                    screen.panel( ).dropdown( ).highlighted( ) == 0;
			screen.panel( ).dropdown( ).pick( 2 );
			const bool picked = std::strcmp( screen.panel( ).comparison_text( ), "World record" ) == 0 &&
			                    std::strcmp( config.text( setting ), "wr" ) == 0 &&
			                    timer.comparison( ) == timer::comparison_t::world_record &&
			                    !screen.panel( ).dropdown( ).showing( );

			return all_checks( "compare row", { hidden, shown, listed, picked } );
		}

		// the arrows step through the comparisons; a change elsewhere shows on reopening.
		bool compare_row_steps( cm::CmScreen& screen, timer::Timer& timer, Config& config ) {
			const auto owner = static_cast< std::int32_t >( config.find( timer::compare_setting ) );
			// Right on the closed row steps to the chosen board run, then wraps
			// to the first entry; Left goes back.
			screen.panel( ).dropdown( ).key( owner, ui_key::right );
			const bool run = timer.comparison( ) == timer::comparison_t::board_run &&
			                 std::strcmp( screen.panel( ).comparison_text( ), "Board run" ) == 0;
			screen.panel( ).dropdown( ).key( owner, ui_key::right );
			const bool stepped = run && timer.comparison( ) == timer::comparison_t::personal_best &&
			                     std::strcmp( screen.panel( ).comparison_text( ), "Personal best" ) == 0;
			screen.panel( ).dropdown( ).key( owner, ui_key::left );
			const bool back = timer.comparison( ) == timer::comparison_t::board_run &&
			                  !screen.panel( ).choose_comparison( timer::comparison_count );

			// a change elsewhere (Settings, p2sr_compare) shows when the browser opens again.
			screen.close( );
			timer.set_comparison( timer::comparison_t::best_segments );
			const bool reopened = screen.open( ) &&
			                      std::strcmp( screen.panel( ).comparison_text( ), "Best segments" ) == 0;
			screen.close( );

			return all_checks( "compare steps", { stepped, back, reopened } );
		}

		// the panel's Compare against dropdown is the timer's setting:
		// hidden without it, and a pick or a step changes the timer's comparison.
		bool test_cm_compare( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui                      ui;
			Config                  config;
			Events                  events;
			cm_actions_log_t        log;
			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_events  = &events;
			sources.m_actions = log.actions( );
			timer::Timer timer;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool listed  = compare_row_lists_and_picks( screen, events, config, store, timer );
			const bool stepped = listed && compare_row_steps( screen, timer, config );
			screen.close( );
			timer.remove( );

			return stepped;
		}

		// P practises, 1 opens the runs tab and C switches what the delta compares against.
		bool keys_reach_the_actions( cm::CmScreen& screen, cm_actions_log_t& log, timer::Timer& timer ) {
			cm::ChamberPanel& panel = screen.panel( );
			screen.key( ui_key::p );
			screen.key( ui_key::w );
			const bool practised = log.m_log == "practice:sp_a1_intro1 ";

			// no board action: 2 keeps the runs, 3 is no tab.
			screen.key( ui_key::digit_0 + 2 );
			const bool kept = !panel.board_shown( );
			screen.key( ui_key::digit_0 + 1 );
			const bool tabs = kept && !panel.key( ui_key::digit_0 + 3 ) && !panel.board_shown( );

			screen.key( ui_key::c );
			const bool versus_wr = timer.comparison( ) == timer::comparison_t::world_record;
			screen.key( ui_key::c );
			const bool versus = versus_wr && timer.comparison( ) == timer::comparison_t::personal_best;

			return all_checks( "keys actions", { practised, tabs, versus } );
		}

		// Tab walks the run settings that can change; the arrows, Enter and Escape are then the panel's.
		bool keys_walk_the_run_settings( cm::CmScreen& screen, cm_actions_log_t& log, timer::Timer& timer ) {
			cm::ChamberPanel& panel = screen.panel( );
			// Tab: Compare against, the ghost, then Record demo; past the end
			// back to the list. Shift+Tab from the list starts at the end.
			log.m_log.clear( );
			screen.key( ui_key::tab );
			const bool compare = panel.focus( ) == cm::panel_focus_t::compare;
			screen.key( ui_key::right );
			const bool stepped = timer.comparison( ) == timer::comparison_t::best_segments;
			screen.key( ui_key::tab );
			const bool ghost = panel.focus( ) == cm::panel_focus_t::ghost;
			screen.key( ui_key::left );
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			screen.key( ui_key::tab );
			const bool record = panel.focus( ) == cm::panel_focus_t::record_demo;
			screen.key( ui_key::enter );
			screen.key( ui_key::tab );
			const bool out = panel.focus( ) == cm::panel_focus_t::none;
			screen.key( ui_key::tab, true );
			const bool last = panel.focus( ) == cm::panel_focus_t::record_demo;
			screen.key( ui_key::up );
			screen.key( ui_key::up );
			screen.key( ui_key::up );
			const bool top = panel.focus( ) == cm::panel_focus_t::compare && screen.selected( ) == 0;
			screen.key( ui_key::enter );
			const bool opened = panel.dropdown( ).showing( ) && log.m_log == "set:pb_ghost=1 set:auto_demos=1 ";
			panel.dropdown( ).close( );
			screen.key( ui_key::escape );
			const bool back = panel.focus( ) == cm::panel_focus_t::none && screen.showing( );
			screen.key( ui_key::escape );
			const bool closed = !screen.showing( );

			return all_checks( "keys settings",
			                   { compare, stepped, ghost, record, out, last, top, opened, back, closed } );
		}

		// every action has a key: P practises, 1 and 2 open the tabs, C switches vs PB and WR, and Tab walks
		// the run settings that can change (not auto_restart), where the arrows, Enter and Escape are the panel's.
		bool test_cm_keys( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui                      ui;
			Config                  config;
			Events                  events;
			cm_actions_log_t        log;
			timer::Timer            timer;
			timer::timer_sources_t  timer_sources{ &events, &store.m_store, nullptr };
			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			timer_sources.m_config = &config;
			sources.m_ui           = &ui;
			sources.m_store        = &store.m_store;
			sources.m_config       = &config;
			sources.m_events       = &events;
			sources.m_actions      = log.actions( );

			if( !timer.install( timer_sources ) || !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool actions  = keys_reach_the_actions( screen, log, timer );
			const bool settings = keys_walk_the_run_settings( screen, log, timer );
			timer.remove( );

			return actions && settings;
		}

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

		// what the panel's buttons did, in order.
		struct finish_log_t {
			std::string m_log;
			bool        m_can_pause{ true };  // what m_pause answers
			bool        m_paused{ };          // what m_paused answers
		};

		bool finish_action( void* context, const char* name ) {
			static_cast< finish_log_t* >( context )->m_log += std::string( name ) + ";";
			return true;
		}

		// the finish screen's actions, logged by name.
		bool log_restart( void* context ) {
			return finish_action( context, "restart" );
		}

		bool log_leave( void* context ) {
			return finish_action( context, "leave" );
		}

		bool log_next( void* context, const char* map ) {
			return finish_action( context, ( std::string( "next " ) + map ).c_str( ) );
		}

		bool log_watch( void* context, const char* title ) {
			return finish_action( context, ( std::string( "watch " ) + title ).c_str( ) );
		}

		bool log_watch_only( void* context, const char* ) {
			return finish_action( context, "watch" );
		}

		bool log_watch_board( void* context, const char* map, std::int64_t demo ) {
			return finish_action( context, ( std::string( "watch " ) + map + " " + std::to_string( demo ) ).c_str( ) );
		}

		bool log_pause( void* context ) {
			finish_action( context, "pause" );
			return static_cast< finish_log_t* >( context )->m_can_pause;
		}

		void log_resume( void* context ) {
			finish_action( context, "resume" );
		}

		bool log_paused( void* context ) {
			return static_cast< finish_log_t* >( context )->m_paused;
		}

		void boards_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< boards::Boards* >( context )->panel( map, panel );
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

		// one frame with the game in that state.
		void step_frame( Events& events, game_state_t& state ) {
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
		}

		// leaves the map, waits two frames at the menu, then the map is loaded again.
		void pass_through_menu( Events& events, game_state_t& state, const char* map ) {
			step_frame( events, state );
			state.m_map[ 0 ] = '\0';
			step_frame( events, state );
			step_frame( events, state );
			copy_text( state.m_map, map );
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

		bool test_cm_finish_board( ) {
			// the sparkline: oldest first, the newest PB marked, the fastest the shortest.
			const cm::pb_record_t records[]{
			    { 1400, 300, true, false }, { 1450, 200, true, false }, { 1500, 100, true, false } };
			cm::finish_bar_t  bars[ cm::max_pb_bars ];
			const std::size_t bar_count = cm::build_pb_bars( records, 3, bars, cm::max_pb_bars );
			const bool        spark     = bar_count == 3 && bars[ 0 ].m_height > bars[ 1 ].m_height &&
			                   bars[ 1 ].m_height > bars[ 2 ].m_height && bars[ 2 ].m_pb && !bars[ 0 ].m_pb;

			return spark;
		}

		leaderboard::board_entry_t finish_entry( const char* id, std::int32_t score, std::int32_t rank ) {
			leaderboard::board_entry_t entry{ };
			entry.m_rank         = rank;
			entry.m_score        = score;
			entry.m_runner_count = 1;
			copy_text( entry.m_runners[ 0 ].m_profile, id );
			copy_text( entry.m_runners[ 0 ].m_name, "Same name" );
			entry.m_runners[ 0 ].m_demo_id = 500 + rank;

			return entry;
		}

		bool test_cm_finish_friends( ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int i = 1; i <= 20; ++i )
				entries.push_back( finish_entry( std::to_string( i ).c_str( ), 1000 + 100 * i, i ) );

			// Local PB replaces the slower board PB. Ties share a friend rank.
			const std::vector< std::uint64_t > ids{ 11, 12, 13, 14, 15, 16, 17, 18, 19 };
			cm::finish_list_t                  list;
			const auto&                        rows = list.m_places;
			cm::build_finish_list( list, entries, "20", ids, 1320, true );

			if( rows.size( ) != 10 || list.m_global_rank != 12 || rows[ 0 ].m_profile != 11 || list.m_own != 1 ||
			    rows[ 1 ].m_entry >= 0 || rows[ 1 ].m_ticks != 1320 || rows[ 2 ].m_rank != 2 || rows[ 3 ].m_rank != 4 ||
			    !list.m_has_friends )
				return false;

			cm::build_finish_list( list, entries, "20", ids, no_time, false );

			if( rows.size( ) != 20 || rows[ 0 ].m_friend || !rows[ 18 ].m_friend || list.m_own != 19 ||
			    cm::finish_row( rows.back( ), entries, no_time ).m_demo != 520 || rows.back( ).m_rank != 20 )
				return false;

			// a runner who is not a friend still has a Steam id for their picture, and no friend mark.
			const auto stranger = cm::finish_row( rows[ 0 ], entries, no_time );
			if( stranger.m_profile != 1 || stranger.m_friend )
				return false;

			// Both partners qualify, but a team appears once. Prefer the friend's demo when available.
			entries             = { finish_entry( "11", 1200, 1 ) };
			auto& team          = entries.front( );
			team.m_runner_count = 2;
			copy_text( team.m_runners[ 1 ].m_profile, "12" );
			copy_text( team.m_runners[ 1 ].m_name, "Partner" );
			cm::build_finish_list( list, entries, "", { 12 }, no_time, true );

			if( rows.size( ) != 1 || rows[ 0 ].m_profile != 12 ||
			    cm::finish_row( rows[ 0 ], entries, no_time ).m_demo != 501 )
				return false;

			team.m_runners[ 1 ].m_demo_id = 888;
			cm::build_finish_list( list, entries, "", ids, no_time, true );

			if( rows.size( ) != 1 )
				return false;

			const auto pair = cm::finish_row( rows[ 0 ], entries, no_time );
			if( !pair.m_coop || pair.m_demo != 501 || pair.m_runner_demo[ 0 ] != 501 ||
			    pair.m_runner_demo[ 1 ] != 888 || !pair.m_has_runner_demo[ 0 ] || !pair.m_has_runner_demo[ 1 ] ||
			    !text_is( pair.m_runners[ 1 ], "Partner" ) )
				return false;

			cm::build_finish_list( list, entries, "12", ids, no_time, true );

			if( rows.size( ) != 1 || list.m_has_friends || !rows[ 0 ].m_you ||
			    cm::finish_row( rows[ 0 ], entries, no_time ).m_demo != 888 )
				return false;

			cm::build_finish_list( list, { finish_entry( "11bad", 1300, 1 ) }, "", ids, no_time, true );
			return rows.empty( ) && !list.m_has_friends;
		}

		// one run on the map's board, of the runner with that id.
		void set_finish_board( boards::Boards& boards, const char* map, const char* id ) {
			boards.set_board( map, { finish_entry( id, 2300, 1 ) }, board_status_t::ok,
			                  leaderboard::source_t::new_boards, 0 );
		}

		bool finish_tabs_friends( void*, std::vector< std::uint64_t >& ids ) {
			ids = { 12, 11 };
			return true;
		}

		void finish_tabs_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< boards::Boards* >( context )->panel( map, panel );
		}

		std::uint32_t finish_tabs_revision( void* context ) {
			return static_cast< boards::Boards* >( context )->revision( );
		}

		// the board opens at the chosen place; WR and the friends filter move and keep it.
		bool finish_board_starts_where_chosen( cm::CmFinishScreen& screen, Config& config,
		                                       const cm::finish_view_t& view, const cm::finish_input_t& input ) {
			if( !screen.open( view, true ) || screen.board_tab( ) != cm::finish_board_tab_t::leaderboard ||
			    screen.friends_only( ) || screen.board_cursor( ) != 1 || screen.board_count( ) != 2 ||
			    screen.board_rows( )[ 0 ].m_profile != 11 || screen.board_rows( )[ 1 ].m_ticks != input.m_previous_pb )
				return false;

			const auto setting = config.find( cm::board_start_setting( ).m_name );
			if( !config.set_text( setting, "wr" ) || !screen.open( view, true ) || screen.board_cursor( ) != 0 )
				return false;

			screen.jump_board( false );

			if( screen.board_cursor( ) != 1 || !config.set_text( setting, "friends" ) || !screen.open( view, true ) ||
			    !screen.friends_only( ) )
				return false;

			screen.jump_board( true );

			if( screen.friends_only( ) || screen.board_cursor( ) != 0 || !text_is( config.text( setting ), "friends" ) )
				return false;

			screen.toggle_friends( );
			screen.pick_level( 3 );

			if( screen.board_cursor( ) != 0 || screen.board_count( ) != 1 || screen.board_rows( )[ 0 ].m_profile != 12 )
				return false;

			return true;
		}

		// a level pick and a newer answer show on the board, and Tab swaps it with the run's splits.
		bool finish_board_follows_levels( cm::CmFinishScreen& screen, Events& events, boards::Boards& boards,
		                                  const cm::finish_input_t& input ) {
			set_finish_board( boards, "sp_a1_intro4", "11" );
			game_state_t state{ };
			copy_text( state.m_map, input.m_map );
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			if( screen.cursor( ) != 3 || screen.board_rows( )[ 0 ].m_profile != 11 )
				return false;

			screen.key( ui_key::tab );

			if( screen.board_tab( ) != cm::finish_board_tab_t::splits || screen.board_count( ) ||
			    !text_is( screen.view( ).m_name, "Portal Gun" ) || screen.view( ).m_ticks != input.m_ticks )
				return false;

			screen.key( ui_key::tab );

			if( screen.board_tab( ) != cm::finish_board_tab_t::leaderboard || !screen.friends_only( ) ||
			    screen.board_count( ) != 1 || screen.board_rows( )[ 0 ].m_run )
				return false;

			return true;
		}

		// a chamber with no PB or matching friends still opens the whole board from WR.
		bool finish_board_without_friends( cm::CmFinishScreen& screen, boards::Boards& boards ) {
			// No PB or matching friends here. WR still opens the full board.
			set_finish_board( boards, "sp_a1_intro5", "77" );
			screen.pick_level( 4 );

			if( screen.board_count( ) != 0 )
				return false;

			screen.jump_board( true );

			if( screen.friends_only( ) || screen.board_count( ) != 1 )
				return false;

			return true;
		}

		bool test_cm_finish_tabs( ) {
			cm_store_t store;
			auto       boards = std::make_unique< boards::Boards >( );
			if( !store.fill( ) || !boards->install( { } ) )
				return false;

			boards->set_steam_id( 10 );
			set_finish_board( *boards, "sp_a1_intro3", "11" );
			set_finish_board( *boards, "sp_a1_intro4", "12" );
			Ui                 ui;
			Events             events;
			cm::CmFinishScreen screen;
			cm::cm_actions_t   browser{ };
			browser.m_context        = boards.get( );
			browser.m_board_panel    = finish_tabs_panel;
			browser.m_board_revision = finish_tabs_revision;

			cm::finish_actions_t actions{ };
			actions.m_friend_ids = finish_tabs_friends;

			Config config;

			if( !screen.install( { &ui, &events, actions, &store.m_store, browser, boards.get( ), &config } ) )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1320;
			input.m_previous_pb = 1464;
			input.m_saved       = false;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			if( !finish_board_starts_where_chosen( screen, config, view, input ) ||
			    !finish_board_follows_levels( screen, events, *boards, input ) ||
			    !finish_board_without_friends( screen, *boards ) )
				return false;

			screen.close( );
			return screen.open( view, true ) && screen.friends_only( ) && screen.board_cursor( ) == 1;
		}

		// Doors' board: four runs of two players, the orange one with a demo and a video.
		void set_doors_board( boards::Boards& boards ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 4; ++rank ) {
				leaderboard::board_entry_t entry = finish_entry( std::to_string( rank ).c_str( ), 1000 + rank * 10,
				                                                 rank );
				entry.m_runner_count             = 2;
				entry.m_roles                    = true;
				copy_text( entry.m_runners[ 1 ].m_profile, ( "9" + std::to_string( rank ) ).c_str( ) );
				copy_text( entry.m_runners[ 1 ].m_name, "Partner" );
				entry.m_runners[ 1 ].m_demo_id = 600 + rank;
				copy_text( entry.m_runners[ 1 ].m_youtube_id, "partnervid" );
				entries.push_back( entry );
			}

			boards.set_board( "mp_coop_doors", entries, board_status_t::ok, leaderboard::source_t::new_boards, 0 );
		}

		// what the coop finish screen asked for, and what the boards answer.
		struct finish_coop_log_t {
			finish_log_t        m_finish;
			boards::Boards*     m_boards;
			cm::partner_ready_t m_ready{ cm::partner_ready_t::ready };
			std::uint32_t       m_revision{ 1 };
		};

		void finish_coop_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< finish_coop_log_t* >( context )->m_boards->panel( map, panel );
		}

		std::uint32_t finish_coop_revision( void* context ) {
			return static_cast< finish_coop_log_t* >( context )->m_revision;
		}

		bool finish_coop_video( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
			const std::string asked = std::string( "video " ) + map + " " + std::to_string( row ) + " " +
			                          std::to_string( runner );

			return finish_action( &static_cast< finish_coop_log_t* >( context )->m_finish, asked.c_str( ) );
		}

		bool finish_coop_offered( void* ) {
			return true;
		}

		cm::partner_ready_t finish_coop_ready( void* context, const char*, std::int64_t demo ) {
			auto* log = static_cast< finish_coop_log_t* >( context );
			finish_action( &log->m_finish, ( "ready? " + std::to_string( demo ) ).c_str( ) );

			return log->m_ready;
		}

		bool finish_coop_practice( void* context, const char* map, std::int64_t demo ) {
			return finish_action( &static_cast< finish_coop_log_t* >( context )->m_finish,
			                      ( std::string( "practice " ) + map + " " + std::to_string( demo ) ).c_str( ) );
		}

		cm::cm_actions_t finish_coop_browser( finish_coop_log_t& log ) {
			cm::cm_actions_t browser{ };
			browser.m_context          = &log;
			browser.m_board_panel      = finish_coop_panel;
			browser.m_board_revision   = finish_coop_revision;
			browser.m_watch_video      = finish_coop_video;
			browser.m_partner_offered  = finish_coop_offered;
			browser.m_partner_ready    = finish_coop_ready;
			browser.m_practice_partner = finish_coop_practice;

			return browser;
		}
		// a coop board on the finish screen: each player's Video and
		// each player's video passes that player; practice leaves the map first, and waits for the robot.
		bool finish_coop_video_and_practice( cm::CmFinishScreen& screen, Events& events, finish_coop_log_t& log,
		                                     const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame   = [ & ] { step_frame( events, state ); };
			const auto to_menu = [ & ] { pass_through_menu( events, state, "mp_coop_doors" ); };
			screen.open( view, true );
			screen.jump_board( true );
			const auto& rows  = screen.board_rows( );
			const auto& first = rows[ row_window_slot( 1, static_cast< std::int32_t >( cm::max_finish_board_rows ) ) ];
			const bool  shown = screen.board_total( ) == 5 && first.m_coop && first.m_entry == 0 &&
			                   !first.m_has_runner_video[ 0 ] && first.m_has_runner_video[ 1 ];

			// each player's video, by the run's place on the board.
			screen.video_board( 2, 1 );
			screen.video_board( 2, 0 );
			const bool videos = screen.showing( ) && log.m_finish.m_log == "video mp_coop_doors 1 1;";

			// the orange player's practice leaves, then starts at the menu.
			log.m_finish.m_log.clear( );
			screen.practice_board( 3, 1 );
			const bool left = !screen.showing( ) && log.m_finish.m_log == "ready? 603;leave;";
			to_menu( );
			const bool practised = log.m_finish.m_log == "ready? 603;leave;practice mp_coop_doors 603;";

			return all_checks( "finish coop players", { shown, videos, left, practised } );
		}

		// a robot not yet known waits for the boards, and a coop guest has no practice.
		bool finish_coop_waits_and_guests( cm::CmFinishScreen& screen, Events& events, finish_coop_log_t& log,
		                                   cm::finish_input_t& input, cm::finish_view_t& view, game_state_t& state ) {
			const auto frame   = [ & ] { step_frame( events, state ); };
			const auto to_menu = [ & ] { pass_through_menu( events, state, "mp_coop_doors" ); };
			// a robot not yet known: it stays, and goes once the boards answer.
			log.m_finish.m_log.clear( );
			log.m_ready = cm::partner_ready_t::waiting;
			screen.open( view, true );
			screen.jump_board( true );
			screen.practice_board( 1, 0 );
			const bool waiting = screen.showing( ) && screen.practice_waiting( ) == 501 &&
			                     log.m_finish.m_log == "ready? 501;";
			log.m_ready = cm::partner_ready_t::ready;
			++log.m_revision;
			frame( );
			const bool learned = !screen.showing( ) && screen.practice_waiting( ) == 0 &&
			                     log.m_finish.m_log == "ready? 501;ready? 501;leave;";
			to_menu( );
			const bool learned_started = log.m_finish.m_log ==
			                             "ready? 501;ready? 501;leave;practice mp_coop_doors 501;";

			// a coop guest has no practice.
			log.m_finish.m_log.clear( );
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			screen.open( view, true );
			screen.jump_board( true );
			screen.practice_board( 1, 1 );
			const bool guest = screen.showing( ) && log.m_finish.m_log.empty( );
			screen.remove( );

			return all_checks( "finish coop players", { waiting, learned, learned_started, guest } );
		}

		// Practice with this partner pass that player; practice leaves the
		// map first, and waits while the client learns the player's robot.
		bool test_cm_finish_coop_players( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui     ui;
			Events events;
			auto   boards = std::make_unique< boards::Boards >( );

			if( !boards->install( { } ) )
				return false;

			set_doors_board( *boards );
			finish_coop_log_t    log{ { }, boards.get( ) };
			cm::finish_actions_t actions{ };
			actions.m_context = &log.m_finish;
			actions.m_leave   = log_leave;
			cm::CmFinishScreen screen;

			if( !screen.install(
			        { &ui, &events, actions, &store.m_store, finish_coop_browser( log ), boards.get( ) } ) )
				return false;

			// the store's own PB on Doors is the board's first place, so the board's runs are one place lower; the run
			// itself is no PB.
			cm::finish_input_t input{ };
			input.m_map   = "mp_coop_doors";
			input.m_ticks = 9000;
			input.m_saved = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			game_state_t state{ };
			copy_text( state.m_map, "mp_coop_doors" );

			const bool practises = finish_coop_video_and_practice( screen, events, log, view, state );
			const bool waits     = finish_coop_waits_and_guests( screen, events, log, input, view, state );
			screen.remove( );

			if( !( practises && waits ) )
				std::printf( "  finish coop players log %s\n", log.m_finish.m_log.c_str( ) );

			return practises && waits;
		}

		// the chapter's chambers with the one just run, and Enter loading another or restarting it.
		bool columns_pick_a_chamber( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                             const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame   = [ & ] { step_frame( events, state ); };
			const auto to_menu = [ & ] { pass_through_menu( events, state, "sp_a1_intro3" ); };
			// the chapter's nine chambers, the cursor on the one just run, PBs
			// where there are any, and the run at its place on the board.
			const bool opened =
			    screen.open( view, true ) && screen.chapter( ) == 0 && screen.level_count( ) == 9 &&
			    screen.cursor( ) == 2 && text_is( screen.levels( )[ 1 ].m_pb, "9.41" ) &&
			    text_is( screen.levels( )[ 3 ].m_pb, dash ) && screen.run_rank( ) == 74 &&
			    screen.board_tab( ) == cm::finish_board_tab_t::leaderboard && screen.board_total( ) == 121 &&
			    screen.board_count( ) == cm::max_finish_board_rows &&
			    screen
			        .board_rows( )[ row_window_slot( screen.board_cursor( ),
			                                         static_cast< std::int32_t >( cm::max_finish_board_rows ) ) ]
			        .m_run &&
			    text_is( screen.view( ).m_rank, "#74" );

			// the cursor moves in the level select only while it has the focus.
			screen.key( ui_key::down );
			const bool still = screen.cursor( ) == 2;
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::up );
			const bool moved = screen.column( ) == cm::finish_column_t::levels && screen.cursor( ) == 3;

			// Enter loads the chamber from the menu, without a trip through it by the player.
			screen.key( ui_key::enter );
			const bool loads = !screen.showing( ) && log.m_log == "leave;";
			to_menu( );
			const bool started = log.m_log == "leave;next sp_a1_intro4;";

			// Enter on the chamber just run restarts it.
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::enter );
			const bool again = !screen.showing( ) && log.m_log == "restart;";

			return all_checks( "finish columns", { opened, still, moved, loads, started, again } );
		}

		// the chapters page through, and the board scrolls, centres and watches a run's demo.
		bool columns_page_and_watch( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                             const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame   = [ & ] { step_frame( events, state ); };
			const auto to_menu = [ & ] { pass_through_menu( events, state, "sp_a1_intro3" ); };
			// the chapter changes with Page Down and back, the cursor on its first
			// chamber; the chamber just run is marked in its own chapter again.
			screen.open( view, true );
			screen.key( ui_key::page_down );
			const bool chapter = screen.chapter( ) == 1 && screen.cursor( ) == cm::map_index( "sp_a2_laser_intro" ) &&
			                     screen.level_count( ) == 8;
			screen.key( ui_key::page_up );
			const bool back = screen.chapter( ) == 0 && screen.cursor( ) == 2;

			screen.open( view, true );
			screen.jump_board( true );

			for( int i = 0; i < 80; ++i )
				screen.key( ui_key::down );

			const bool scrolled = screen.board_cursor( ) == 80 && screen.board_first( ) > 0;
			screen.jump_board( false );
			const bool centred = screen.board_cursor( ) == 73;
			screen.pick_level( 3 );
			const bool top = scrolled && centred && screen.board_cursor( ) == 0 && screen.board_total( ) == 120;
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			screen.key( ui_key::down );
			log.m_log.clear( );
			screen.key( ui_key::up );
			screen.key( ui_key::enter );
			const bool no_demo = screen.showing( ) && log.m_log.empty( ) && screen.board_cursor( ) == 2;
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool watch_leaves = !screen.showing( ) && log.m_log == "leave;";
			to_menu( );
			const bool watched = log.m_log == "leave;watch sp_a1_intro4 504;" &&
			                     screen.take_watch_list( ) == cm::chamber_list_t::browser;

			return all_checks( "finish columns", { chapter, back, top, no_demo, watch_leaves, watched } );
		}

		// the chapters a finished chamber of a mode lists: where they start, how many, and their end labels.
		struct chapters_t {
			const char*  m_map;
			bool         m_coop;
			std::int32_t m_first;
			std::size_t  m_count;
			const char*  m_first_label;
			const char*  m_last_label;
		};

		// the list and Page Up and Page Down keep to those chapters.
		bool lists_chapters( cm::CmFinishScreen& screen, cm::finish_input_t& input, cm::finish_view_t& view,
		                     const chapters_t& expected ) {
			const auto [ map, in_coop, first, count, first_label, last_label ] = expected;

			input.m_map        = map;
			input.m_coop       = in_coop;
			input.m_coop_guest = false;
			cm::build_finish( input, view );
			screen.open( view, true );
			Dropdown& list = screen.dropdown( );
			screen.key( ui_key::space );
			const bool listed = list.showing( ) && list.count( ) == count && text_is( list.label( 0 ), first_label ) &&
			                    text_is( list.label( count - 1 ), last_label );
			list.captured( ui_key::end, -1, 0 );
			list.captured( ui_key::enter, -1, 0 );
			const auto last   = static_cast< std::size_t >( first ) + count - 1;
			const bool picked = !list.showing( ) && screen.chapter( ) == last;
			screen.key( ui_key::page_down );
			const bool end = screen.chapter( ) == last;
			screen.key( ui_key::space );
			list.pick( 1 );
			const bool second = screen.chapter( ) == static_cast< std::size_t >( first ) + 1 &&
			                    cm::in_chapter( cm_maps[ screen.cursor( ) ], screen.chapter( ) );
			screen.key( ui_key::page_up );
			screen.key( ui_key::page_up );
			const bool start = screen.chapter( ) == static_cast< std::size_t >( first );
			screen.close( );

			return listed && picked && end && second && start;
		}

		// a coop guest can't pick a chamber, and the chapters are the finished chamber's mode's only.
		bool columns_keep_to_the_mode( cm::CmFinishScreen& screen, Ui& ui, Events& events, finish_log_t& log,
		                               cm::finish_input_t& input, cm::finish_view_t& view, cm_store_t& store,
		                               const cm::finish_actions_t& actions, const cm::cm_actions_t& browser,
		                               boards::Boards& boards ) {
			// a coop guest can't pick a chamber: its host does.
			input.m_map        = "mp_coop_doors";
			input.m_coop_guest = true;
			cm::build_finish( input, view );
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::left );
			screen.key( ui_key::down );
			screen.key( ui_key::enter );
			const bool guest = screen.showing( ) && log.m_log.empty( );
			screen.remove( );

			// the chapters are the finished chamber's mode's only, numbered from 1,
			// in the list and with Page Up and Page Down; an unlisted coop map
			// has the courses too.
			screen.install( { &ui, &events, actions, &store.m_store, browser, &boards } );
			const auto chapters = [ & ]( const char* map, bool in_coop, std::int32_t first, std::size_t count,
			                             const char* first_label, const char* last_label ) {
				return lists_chapters( screen, input, view, { map, in_coop, first, count, first_label, last_label } );
			};

			const bool sp_chapters   = chapters( "sp_a1_intro3", false, 0, 9, "1 \xC2\xB7 The Courtesy Call",
			                                     "9 \xC2\xB7 The Part Where He Kills You" );
			const bool coop_chapters = chapters( "mp_coop_doors", true, 9, 6, "1 \xC2\xB7 Team Building",
			                                     "6 \xC2\xB7 Art Therapy" );
			const bool unlisted      = chapters( "a_community_map", false, 0, 9, "1 \xC2\xB7 The Courtesy Call",
			                                     "9 \xC2\xB7 The Part Where He Kills You" ) &&
			                      chapters( "a_community_map", true, 9, 6, "1 \xC2\xB7 Team Building",
			                                "6 \xC2\xB7 Art Therapy" );
			screen.remove( );
			input.m_coop = false;

			return all_checks( "finish columns", { guest, sp_chapters, coop_chapters, unlisted } );
		}

		// without boards the column says why, and the rest works.
		bool columns_work_without_boards( Ui& ui, Events& events, finish_log_t& log, cm::finish_input_t& input,
		                                  cm::finish_view_t& view, cm_store_t& store,
		                                  const cm::finish_actions_t& actions ) {
			// without boards the column says why, and the rest works.
			cm::CmFinishScreen bare;

			if( !bare.install( { &ui, &events, actions, &store.m_store, {} } ) )
				return false;

			input.m_map        = "sp_a1_intro3";
			input.m_coop_guest = false;
			cm::build_finish( input, view );
			const bool none = bare.open( view, true ) && bare.board_count( ) == 0 && bare.level_count( ) == 9 &&
			                  bare.run_rank( ) == 0;
			bare.key( ui_key::right );
			bare.key( ui_key::right );
			bare.key( ui_key::enter );
			const bool bare_ok = none && bare.showing( ) && log.m_log.empty( );
			bare.remove( );

			return all_checks( "finish columns", { bare_ok } );
		}

		// two chambers with 120 runs, one of them without a demo.
		void set_solo_boards( boards::Boards& boards ) {
			std::vector< leaderboard::board_entry_t > entries;

			for( int rank = 1; rank <= 120; ++rank )
				entries.push_back( finish_entry( std::to_string( rank ).c_str( ), 1695 + rank * 10, rank ) );

			entries[ 2 ].m_runners[ 0 ].m_demo_id = 0;

			for( const char* map : { "sp_a1_intro3", "sp_a1_intro4" } )
				boards.set_board( map, entries, board_status_t::ok, leaderboard::source_t::new_boards, 0 );
		}
		// Selection, scrolling a full board and watching a demo on another chamber.
		bool test_cm_finish_columns( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui           ui;
			Events       events;
			finish_log_t log;
			auto         boards = std::make_unique< boards::Boards >( );

			if( !boards->install( { } ) )
				return false;

			set_solo_boards( *boards );
			cm::CmFinishScreen   screen;
			cm::finish_actions_t actions{ };
			actions.m_context     = &log;
			actions.m_restart     = log_restart;
			actions.m_next        = log_next;
			actions.m_leave       = log_leave;
			actions.m_watch_board = log_watch_board;
			cm::cm_actions_t browser{ };
			browser.m_board       = fake_board;
			browser.m_context     = boards.get( );
			browser.m_board_panel = boards_panel;

			if( !screen.install( { &ui, &events, actions, &store.m_store, browser, boards.get( ) } ) )
				return false;

			cm::finish_input_t input{ };
			input.m_map         = "sp_a1_intro3";
			input.m_ticks       = 1460;
			input.m_previous_pb = 1464;
			input.m_check       = { false, true, false, 0 };
			input.m_saved       = true;
			input.m_guarded     = true;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );
			game_state_t state{ };
			copy_text( state.m_map, "sp_a1_intro3" );

			const bool picks = columns_pick_a_chamber( screen, events, log, view, state );
			const bool pages = columns_page_and_watch( screen, events, log, view, state );
			const bool mode  = columns_keep_to_the_mode( screen, ui, events, log, input, view, store, actions, browser,
			                                             *boards );
			const bool bare  = columns_work_without_boards( ui, events, log, input, view, store, actions );

			return picks && pages && mode && bare;
		}

		// the pause starts with the panel, and every action that needs it ends it first.
		bool pause_ends_with_the_actions( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                                  const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// opening pauses; the pause taking hold a few frames later keeps it open.
			const bool paused = screen.open( view, true ) && screen.holding( ) && log.m_log == "pause;";
			frame( );
			log.m_paused = true;
			frame( );
			screen.open( view, true );
			const bool held = screen.showing( ) && screen.holding( ) && log.m_log == "pause;";

			// Restart unpauses first, and so does Esc; Watch and Next leave
			// the map, whose pause ends with it, as the stock scoreboard's does.
			screen.key( ui_key::r );
			const bool restart = !screen.holding( ) && log.m_log == "pause;resume;restart;";
			log.m_log.clear( );
			screen.open( view, true );
			screen.key( ui_key::w );
			screen.open( view, true );
			screen.key( ui_key::n );
			screen.open( view, true );
			screen.key( ui_key::escape );
			const bool actions_resume = log.m_log == "pause;leave;pause;leave;pause;resume;" && !screen.holding( );
			log.m_log.clear( );
			frame( );
			copy_text( state.m_map, "sp_a1_intro3" );

			return all_checks( "pause actions", { paused, held, restart, actions_resume } );
		}

		// a map or a UI ending the pause, or none starting, leaves nothing to unpause.
		bool pause_is_never_ended_twice( cm::CmFinishScreen& screen, Events& events, finish_log_t& log,
		                                 const cm::finish_view_t& view, game_state_t& state ) {
			const auto frame = [ & ] { step_frame( events, state ); };
			// the map ending: nothing left to unpause.
			screen.open( view, true );
			state.m_loading = true;
			frame( );
			state.m_loading  = false;
			const bool ended = !screen.showing( ) && !screen.holding( ) && log.m_log == "pause;";

			// the game's UI hidden elsewhere (a second Esc the engine took): it closes, no second unpause.
			log.m_log.clear( );
			log.m_paused = false;
			screen.open( view, true );
			frame( );
			const bool waits = screen.showing( ) && screen.holding( );
			log.m_paused     = true;
			frame( );
			log.m_paused = false;
			frame( );
			const bool hidden = waits && !screen.showing( ) && !screen.holding( ) && log.m_log == "pause;";

			// a pause that couldn't start is never ended.
			log.m_log.clear( );
			log.m_can_pause = false;
			screen.open( view, true );
			const bool unpaused = screen.showing( ) && !screen.holding( );
			screen.key( ui_key::escape );
			const bool none = unpaused && !screen.showing( ) && log.m_log == "pause;";

			return all_checks( "pause endings", { ended, hidden, none } );
		}

		// the game pauses behind the panel, as behind the stock scoreboard. the pause ends before any action or on
		// close, never twice (not after the map or the game ended it). without a pause, nothing is resumed.
		bool test_cm_finish_pause( ) {
			Ui                   ui;
			Events               events;
			finish_log_t         log;
			cm::CmFinishScreen   screen;
			cm::finish_actions_t actions{ };
			actions.m_context = &log;
			actions.m_restart = log_restart;
			actions.m_leave   = log_leave;
			actions.m_watch   = log_watch_only;
			actions.m_pause   = log_pause;
			actions.m_resume  = log_resume;
			actions.m_paused  = log_paused;

			if( !screen.install( { &ui, &events, actions } ) )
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

			const bool actions_checked = pause_ends_with_the_actions( screen, events, log, view, state );
			const bool endings         = pause_is_never_ended_twice( screen, events, log, view, state );
			screen.remove( );

			return actions_checked && endings;
		}

		// the panel the CM browser and the pause menu share: it binds into the screen's model, shows its chamber,
		// reads the toggles, and takes G, B and Escape only when they are its own.
		bool test_chamber_panel( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui               ui;
			cm_actions_log_t log;
			log.m_values[ static_cast< std::size_t >( feature_t::auto_demos ) ] = 1;
			const ui_model_t model                                              = ui.create_model( "panel_test" );

			cm::ChamberPanel            panel;
			cm::ChamberPanel::sources_t sources{ };
			sources.m_store    = &store.m_store;
			sources.m_actions  = log.actions( );
			const bool refused = !panel.bind( sources, model );
			sources.m_ui       = &ui;

			if( !panel.bind( sources, model ) )
				return false;

			const bool empty = panel.selected( ) < 0 && panel.detail( ).m_name[ 0 ] == '\0';
			panel.select( cm::map_index( "sp_a1_intro2" ) );
			panel.read_settings( );
			const bool shown = panel.selected( ) == cm::map_index( "sp_a1_intro2" ) &&
			                   std::strcmp( panel.detail( ).m_name, "Portal Carousel" ) == 0 &&
			                   panel.toggle_value( cm::toggle_t::record_demo ) &&
			                   !panel.toggle_value( cm::toggle_t::pb_ghost );

			// no board action: B keeps the runs; no download: Escape isn't the panel's.
			const bool keys = panel.key( ui_key::b ) && !panel.board_shown( ) && !panel.key( ui_key::escape ) &&
			                  !panel.key( ui_key::enter ) && panel.key( ui_key::g ) &&
			                  panel.toggle_value( cm::toggle_t::pb_ghost ) && log.m_log == "set:pb_ghost=1 ";
			const bool history = !panel.board_shown( );

			panel.select( static_cast< std::int32_t >( cm_map_count ) );
			const bool unknown = panel.selected( ) < 0;
			panel.unbind( );
			const bool unbound = panel.selected( ) < 0 && !panel.board_shown( ) && panel.detail( ).m_name[ 0 ] == '\0';

			ui.destroy_model( model );
			return refused && empty && shown && keys && history && unknown && unbound;
		}

		// the Stats tab: read when it opens and when the chamber
		// changes, its reset map from the store, one tab of four;
		// another tab hides it.
		bool test_cm_stats_tab( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui                      ui;
			Events                  events;
			cm_actions_log_t        log;
			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store.m_store;
			sources.m_events  = &events;
			sources.m_actions = log.actions( );

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			// the chamber has no splits: one segment, so no reset map.
			screen.select_chamber( 1 );
			cm::ChamberPanel& panel = screen.panel( );

			// the stats sit on the runs, so they show with the chamber.
			const bool shown = !panel.board_shown( ) && text_is( panel.stats( ).m_attempts, "3" ) &&
			                   text_is( panel.stats( ).m_finished, "2 / 3" ) && !panel.stats( ).m_has_reset_map;
			screen.select_chamber( 0 );
			const bool follows = text_is( panel.stats( ).m_attempts, "1" ) && text_is( panel.stats( ).m_rate, "100%" );

			return shown && follows;
		}

		constexpr test_t tests[]{
		    { "chamber panel", test_chamber_panel },
		    { "cm finish gate", test_cm_finish_gate },
		    { "cm finish view", test_cm_finish_view },
		    { "cm finish coop splits", test_cm_finish_coop_splits },
		    { "cm finish screen", test_cm_finish_screen },
		    { "cm finish compare", test_cm_finish_compare },
		    { "cm finish pause", test_cm_finish_pause },
		    { "cm finish board", test_cm_finish_board },
		    { "cm finish friends", test_cm_finish_friends },
		    { "cm finish tabs", test_cm_finish_tabs },
		    { "cm finish columns", test_cm_finish_columns },
		    { "cm finish coop players", test_cm_finish_coop_players },
		    { "chamber pictures", test_chamber_pictures },
		    { "chamber backdrop", test_chamber_backdrop },
		    { "cm rows", test_cm_rows },
		    { "cm chapters", test_cm_chapters },
		    { "cm detail", test_cm_detail },
		    { "cm coop start", test_cm_coop_start },
		    { "cm cheat mark", test_cm_cheat_mark },
		    { "cm board pbs", test_cm_board_pbs },
		    { "cm screen", test_cm_screen },
		    { "cm compare", test_cm_compare },
		    { "cm keys", test_cm_keys },
		    { "cm stats tab", test_cm_stats_tab },
		};
	}

	test_table_t cm_tests( ) noexcept {
		return make_table( tests );
	}
}
