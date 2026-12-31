#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_model.h"
#include "challenge_mode/cm_screen.h"
#include "cm_test_support.h"
#include "config.h"
#include "demos/demos.h"
#include "events.h"
#include "match_lobby.h"
#include "menus/chamber_backdrop.h"
#include "menus/game_pictures.h"
#include "menus/menu_screen.h"
#include "modpacks/vpk.h"
#include "render/ui_image.h"
#include "render/ui_images.h"
#include "run/attempts.h"
#include "run/restart.h"
#include "run/timer.h"
#include "screen_input.h"
#include "store.h"
#include "test_support.h"
#include "report_test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "vtf/vtf.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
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
			                     text_is( rows[ 0 ].m_gap, dash ) && text_is( rows[ 0 ].m_rank, dash ) &&
			                     text_is( rows[ 1 ].m_pb, "9.41" ) && text_is( rows[ 1 ].m_world_record, "8.83" ) &&
			                     rows[ 1 ].m_has_gap && rows[ 1 ].m_gap_behind && text_is( rows[ 1 ].m_gap, "+0.58" ) &&
			                     !rows[ 7 ].m_has_pb && text_is( rows[ 7 ].m_pb, dash ) &&
			                     text_is( rows[ 8 ].m_name, "Incinerator" ) &&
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

			return text_is( detail.m_name, "Portal Carousel" ) && text_is( detail.m_pb, "9.41" ) &&
			       text_is( detail.m_world_record, "8.83" ) && text_is( detail.m_gap, "+0.58" ) &&
			       text_is( detail.m_rank, "#142" ) && pb_bar && heights &&
			       detail.m_bars[ attempts::max_graph_bars - 1 ].m_height == 94 &&
			       detail.m_shows_pb &&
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
			const bool played = text_is( detail.m_session, "This session 1 of 2 \xC2\xB7 best 10.00" ) &&
			                    text_is( detail.m_rank, dash ) && text_is( detail.m_gap, dash ) && !detail.m_has_gap;

			// a chamber never played, and no chamber.
			cm::build_detail( store.m_store, nullptr, false, 0, { nullptr, nullptr, nullptr }, detail );

			// a chamber never played: the empty graph says it once.
			const bool fresh = detail.m_bar_count == 0 && !detail.m_shows_pb &&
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
			                   text_is( rows[ 2 ].m_world_record, dash ) &&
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

			// the client's own says what became of it on the way to the boards.
			cm::board_source_t submitting = source;
			submitting.m_submitted        = []( void*, const char*, std::int32_t ) { return "submitted"; };
			cm::build_detail( store.m_store, nullptr, false, 1, submitting, detail );
			const bool submitted = text_is( detail.m_history[ 0 ].m_source, "Client, submitted" );
			cm::build_detail( store.m_store, nullptr, false, 0, submitting, detail );
			const bool boards_own = text_is( detail.m_history[ 0 ].m_source, "Board" );

			cm::build_detail( store.m_store, nullptr, false, 2, source, detail );
			const bool only = detail.m_pb_source == cm::pb_source_t::board && detail.m_has_pb &&
			                  detail.m_history_count == 0;
			cm::build_detail( store.m_store, nullptr, false, 3, source, detail );
			const bool none = detail.m_pb_source == cm::pb_source_t::none && detail.m_pb_note[ 0 ] == '\0' &&
			                  !detail.m_has_pb;

			return table && sum && board_pb && same && submitted && boards_own && only && none;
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
				available = which != restart::Restart::which( );
				return of( context ).m_values[ static_cast< std::size_t >( which ) ];
			}

			static bool set_feature( void* context, feature_t which, int value ) {
				cm_actions_log_t& log = of( context );
				log.m_log += std::string( "set:" ) + feature_info( which ).m_name + "=" + std::to_string( value ) + " ";

				if( which == restart::Restart::which( ) && value )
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
			                    !screen.panel( ).toggle_value( cm::toggle_t::pb_ghost );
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
			// that can't switch stays off; Practice, which Continue doesn't remember; no Watch until it can be.
			screen.key( 72 );
			const bool remembered = std::strcmp( config.text( last ), "sp_a1_intro2" ) == 0 && log.m_run_modes == 1;
			screen.key( 18 );
			const bool ghost = screen.panel( ).toggle_value( cm::toggle_t::pb_ghost );
			screen.panel( ).toggle( cm::toggle_t::auto_restart );
			const bool switches = !screen.panel( ).toggle_value( cm::toggle_t::auto_restart );
			screen.select_chamber( 3 );
			screen.practice( );
			const bool practiced = std::strcmp( config.text( last ), "sp_a1_intro2" ) == 0 && !screen.watch( );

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
			                   screen.selected( ) == 60 && screen.needs_partner( ) && log.m_log.size( ) == asked;

			// Practice needs none: the Practice screen opens at the chamber.
			const bool practice = screen.practice( ) && log.m_log.substr( asked ) == "practice:mp_coop_doors ";
			log.m_log.resize( asked );
			log.m_partner        = true;
			const bool partnered = screen.play_map( "mp_coop_doors" ) && !screen.needs_partner( ) &&
			                       log.m_log.find( "play:mp_coop_doors" ) == asked;
			log.m_partner      = false;
			const bool single  = screen.play_map( "sp_a1_intro2" ) && !screen.needs_partner( );
			const bool console = alone && practice && partnered && single && !screen.play_map( "nope" ) &&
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
			log.m_values[ static_cast< std::size_t >( demos::Demos::which( ) ) ] = 1;

			const setting_id_t last = config.add( { menu::MenuScreen::last_chamber_setting, "client", "Menu",
			                                        "Last chamber", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
			config.set_text( last, "sp_a1_intro3" );

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_actions = log.actions( );
			screen.use( { &events, &config, &store.m_store, &ui } );

			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			const std::string expected =
			    "play:sp_a1_intro2 set:pb_ghost=1 set:auto_restart=1 practice:sp_a1_intro4 ";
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

		// what a demo says after a level's start found that.
		bool mark_says( MatchLobby& lobby, const MatchLobby::mark_check_t& check, const char* expected ) {
			lobby.note_cheat_mark( check );
			const std::string said = states_of( lobby )[ "clear_cheat_mark" ];

			if( said != expected )
				std::printf( "  %s, not %s\n", said.c_str( ), expected );

			return said == expected;
		}

		// a demo tells a session that was clean from one that was cleared, and says nothing of a host's to its guest.
		bool test_cheat_mark_report( ) {
			MatchLobby lobby;
			const bool before = states_of( lobby )[ "clear_cheat_mark" ] == "none side=none";

			MatchLobby::mark_check_t check{ };
			const bool               no_session = mark_says( lobby, check, "unknown side=sp" );

			// a session without the mark, and one with it on a level that doesn't clear it.
			check.m_session  = true;
			const bool clean = mark_says( lobby, check, "clean side=sp" );
			check.m_marked   = true;
			const bool left  = mark_says( lobby, check, "not_tried side=sp" );

			// refused, and taken out.
			check.m_role        = coop_role_t::host;
			check.m_clean_run   = true;
			const bool failed   = mark_says( lobby, check, "failed side=coop_host" );
			check.m_cleared     = true;
			const bool cleared  = mark_says( lobby, check, "cleared side=coop_host" );
			const bool reopened = states_of( lobby )[ "clear_cheat_mark" ] == "cleared side=coop_host";

			// the next level starts with nothing, and a guest can't tell.
			lobby.on_map_loaded( { "mp_coop_race_2" } );
			const bool next = states_of( lobby )[ "clear_cheat_mark" ] == "none side=none";

			check.m_role     = coop_role_t::guest;
			const bool guest = mark_says( lobby, check, "unknown side=coop_guest" );

			return before && no_session && clean && left && failed && cleared && reopened && next && guest;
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

				if( !decode_image( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), image ) ||
				    image.m_width != 1920 || image.m_height != 1080 ) {
					std::printf( "  %s: %s doesn't decode to 1920x1080\n", map.m_file, picture );
					return false;
				}
			}

			return true;
		}

		// a change shows at once, changes right after it wait until they
		// settle.
		bool test_chamber_backdrop( ) {
			ChamberBackdrop backdrop;
			const bool      first = backdrop.select( "sp_a1_intro3" ) && backdrop.front( ) == 1 &&
			                   text_is( backdrop.decorator( 1 ),
			                            "image( /p2sr/theme/chambers/47458.jpg cover center center )" ) &&
			                   text_is( backdrop.decorator( 0 ), "none" ) && backdrop.motion( 1 ) == 0;
			const bool quick = !backdrop.select( "sp_a1_intro4" ) && !backdrop.select( "sp_a1_intro5" ) &&
			                   text_is( backdrop.shown( ), "sp_a1_intro3" ) && !backdrop.tick( 0.1f ) &&
			                   !backdrop.select( "sp_a1_intro5" );
			const bool settled = backdrop.tick( 0.1f ) && text_is( backdrop.shown( ), "sp_a1_intro5" ) &&
			                     backdrop.front( ) == 0 && !backdrop.tick( 1.0f ) && !backdrop.select( "sp_a1_intro5" );

			// show( ) doesn't wait; a map without a picture, and none, show the game's.
			const bool others = backdrop.select( "sp_a1_intro6" ) && backdrop.show( "sp_a2_bts6" ) &&
			                    text_is( backdrop.shown( ), game_picture( ) ) && !backdrop.show( nullptr );

			// a picture made at run time shows by its source. it is held until its layer has another, and clear( ) lets go
			// of all.
			ChamberBackdrop mixed;
			const char*     made    = "?p2sr/image/made-1";
			const bool      sourced = mixed.show( made ) && !mixed.show( made ) && mixed.holds( made ) &&
			                     text_is( mixed.decorator( mixed.front( ) ), "image( ?p2sr/image/made-1 cover center center )" );
			const bool held = mixed.show( "sp_a1_intro3" ) && mixed.holds( made ) && mixed.show( "sp_a1_intro4" ) &&
			                  !mixed.holds( made ) && !mixed.holds( "" );
			const bool next   = mixed.select( "sp_a1_intro5" ) && !mixed.select( made ) && mixed.holds( made );
			const bool let_go = mixed.clear( ) && !mixed.holds( made ) && text_is( mixed.shown( ), "" ) &&
			                    text_is( mixed.decorator( 0 ), "none" ) && text_is( mixed.decorator( 1 ), "none" );

			return first && quick && settled && others && sourced && held && next && let_go;
		}

		// the game's pack with two of its pictures, a broken one between them, and a file that is none.
		bool write_game_pack( const TempFolder& folder ) {
			sdk::VTFFileHeaderV7_2_t header{ };
			std::memcpy( header.fileTypeString, "VTF", 4 );
			header.width       = 4;
			header.height      = 4;
			header.numFrames   = 1;
			header.imageFormat = sdk::IMAGE_FORMAT_DXT1;

			// a pale blue and a dark red, and the four places in every row.
			const std::string block{ "\x5F\x86\x00\x78\xE4\xE4\xE4\xE4", 8 };
			const std::string picture = std::string{ reinterpret_cast< const char* >( &header ), sizeof( header ) } + block;

			constexpr const char* names[]{ "materials/vgui/backgrounds/background04_widescreen.vtf",
			                               "materials/vgui/loading_screens/loadingscreen_a2_3_widescreen.vtf",
			                               "materials/vgui/loading_screens/loadingscreen_coop_1_widescreen.vtf",
			                               "materials/vgui/backgrounds/background04.vtf" };

			std::vector< modpacks::vpk_file_t > files;
			std::string                         archive;

			for( const char* name : names ) {
				const std::string bytes = files.size( ) == 1 ? std::string( picture.size( ), 'x' ) : picture;

				modpacks::vpk_file_t file{ };
				file.m_path   = name;
				file.m_size   = static_cast< std::uint32_t >( bytes.size( ) );
				file.m_offset = static_cast< std::uint32_t >( archive.size( ) );
				files.push_back( file );
				archive += bytes;
			}

			return write_file( folder.file( "pak01_dir.vpk" ), modpacks::write_vpk_directory( files ) ) &&
			       write_file( folder.file( "pak01_000.vpk" ), archive );
		}

		// lets the main menu go on by a few pictures.
		void show_slides( ChamberBackdrop& backdrop, GamePictures& pictures, int count ) {
			for( int slide = 0; slide < count; ++slide ) {
				pictures.wait( );
				backdrop.tick( ChamberBackdrop::slide_seconds );
			}
		}

		// the main menu shows the game's own pictures one after the other, passes over one it can't read, and lets each
		// drift only while it cycles.
		bool test_game_pictures( ) {
			TempFolder folder{ "game_pictures" };
			if( !write_game_pack( folder ) )
				return false;

			checks_t          check;
			const std::size_t kept = ui_image_count( );
			GamePictures      pictures;
			ChamberBackdrop   backdrop;

			// the menu opened before the first one was read.
			backdrop.start_slideshow( pictures );
			check( !backdrop.tick( 0.1f ) && !run_time_source( backdrop.shown( ) ) );

			pictures.start( folder.path( ), 3 );
			pictures.wait( );
			check( backdrop.tick( 0.1f ) && text_is( backdrop.shown( ), game_picture( ) ) );
			check( run_time_source( backdrop.shown( ) ) && backdrop.motion( backdrop.front( ) ) != 0 );

			image_t image;
			check( find_ui_image( backdrop.shown( ), image ) && image.m_dxt1 && image.m_shown_width == 7 );

			// more light and colour: the red is now the larger one, so the two change places, and every pixel's with them.
			check( image.m_pixels[ 1 ] >> 3 > 15 && image.m_pixels[ 0 ] == 0 && image.m_pixels[ 4 ] == 0xB1 );

			// each slide is another one, drifting the other way, and only the last three are kept.
			for( int slide = 0; slide < 5; ++slide ) {
				const std::string  before{ backdrop.shown( ) };
				const std::int32_t layer = backdrop.front( ) == 0 ? 1 : 0;
				const std::int32_t drift = backdrop.motion( layer );

				pictures.wait( );
				check( backdrop.tick( ChamberBackdrop::slide_seconds ) && before != backdrop.shown( ) );
				check( backdrop.front( ) == layer && backdrop.motion( layer ) != 0 && backdrop.motion( layer ) != drift );
			}

			check( ui_image_count( ) == kept + 3 && find_ui_image( backdrop.shown( ), image ) );

			// another screen shows the menu's. stopped, nothing moves.
			ChamberBackdrop settings;
			check( settings.show( nullptr ) && text_is( settings.shown( ), backdrop.shown( ) ) );

			// it keeps that one while the menu goes on behind it, until it has shown two others.
			const std::string behind{ settings.shown( ) };

			show_slides( backdrop, pictures, 5 );
			check( find_ui_image( behind.c_str( ), image ) && ui_image_count( ) == kept + 4 );

			check( settings.show( nullptr ) && settings.show( "sp_a1_intro3" ) );
			show_slides( backdrop, pictures, 3 );
			check( !find_ui_image( behind.c_str( ), image ) );

			check( backdrop.stop( ) && backdrop.motion( 0 ) == 0 && backdrop.motion( 1 ) == 0 && !backdrop.tick( 60.0f ) );

			pictures.wait( );
			check( backdrop.start_slideshow( pictures ) && !settings.holds( backdrop.shown( ) ) );

			return check.m_passed;
		}

		// a screen about one of the two games asks for that one's pictures only. the menu goes to one as soon as it is
		// read, and the screen in front fades to it.
		bool test_game_picture_kinds( ) {
			TempFolder folder{ "game_picture_kinds" };
			if( !write_game_pack( folder ) )
				return false;

			checks_t        check;
			GamePictures    pictures;
			ChamberBackdrop menu;
			ChamberBackdrop screen;

			pictures.start( folder.path( ), 3 );
			pictures.wait( );
			menu.start_slideshow( pictures );

			// opening takes over the menu's without a crossfade.
			const std::int32_t opened = screen.front( );
			check( screen.place( nullptr ) && screen.front( ) == opened && text_is( screen.shown( ), menu.shown( ) ) );
			check( !screen.show( nullptr ) );

			int changes = 0;

			for( const picture_kind_t kind : { picture_kind_t::coop, picture_kind_t::single_player, picture_kind_t::coop } ) {
				pictures.show_only( kind );
				const bool fitted = pictures.fits( );

				// the one read ahead may be of the other kind.
				for( int frame = 0; frame < 2; ++frame ) {
					pictures.wait( );
					menu.tick( 0.1f );
				}

				const bool faded = screen.show( nullptr );
				changes += faded ? 1 : 0;

				check( pictures.fits( ) && faded != fitted && text_is( screen.shown( ), menu.shown( ) ) );
				check( !menu.tick( 0.1f ) );
			}

			// the first kind may have been there already.
			check( changes >= 2 );

			// any goes again: what shows stays until the next one is due.
			pictures.show_only( picture_kind_t::any );
			check( pictures.fits( ) && !menu.tick( 0.1f ) );

			return check.m_passed;
		}

		// the choice is hidden without a timer; with one a press applies.
		bool compare_row_picks( cm::CmScreen& screen, Events& events, Config& config, cm_store_t& store,
		                        timer::Timer& timer ) {
			const cm::ChamberPanel& panel  = screen.panel( );
			const bool              hidden = !panel.comparison_shown( ) &&
			                    !screen.panel( ).choose_comparison( timer::comparison_t::personal_best );
			screen.close( );

			timer::timer_sources_t timer_sources{ &events, &store.m_store, nullptr };
			timer_sources.m_config = &config;

			if( !timer.install( timer_sources ) || !screen.open( ) )
				return false;

			const bool shown = panel.comparison_shown( ) && panel.comparison( ) == timer::comparison_t::personal_best;

			const bool picked = screen.panel( ).choose_comparison( timer::comparison_t::world_record ) &&
			                    panel.comparison( ) == timer::comparison_t::world_record &&
			                    timer.comparison( ) == timer::comparison_t::world_record;

			return all_checks( "compare row", { hidden, shown, picked } );
		}

		// the arrows step through PB, WR and golds; a change elsewhere shows on reopening.
		bool compare_row_steps( cm::CmScreen& screen, timer::Timer& timer ) {
			screen.key( ui_key::tab );
			screen.key( ui_key::right );
			const bool golds = timer.comparison( ) == timer::comparison_t::best_segments;
			screen.key( ui_key::right );
			const bool around = timer.comparison( ) == timer::comparison_t::personal_best;
			screen.key( ui_key::left );
			const bool back = timer.comparison( ) == timer::comparison_t::best_segments &&
			                  !screen.panel( ).choose_comparison( timer::comparison_t::count );

			// a run picked on the board is none of the three: Right goes to the first.
			screen.close( );
			timer.set_comparison( timer::comparison_t::board_run );
			const bool reopened = screen.open( ) && screen.panel( ).comparison( ) == timer::comparison_t::board_run;
			screen.key( ui_key::right );
			const bool first = timer.comparison( ) == timer::comparison_t::personal_best;
			screen.close( );

			return all_checks( "compare steps", { golds, around, back, reopened, first } );
		}

		// the panel's Race against is the timer's setting:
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
			sources.m_store   = &store.m_store;
			sources.m_config  = &config;
			sources.m_actions = log.actions( );
			timer::Timer timer;
			screen.use( { &events, &config, &store.m_store, &ui } );

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool listed  = compare_row_picks( screen, events, config, store, timer );
			const bool stepped = listed && compare_row_steps( screen, timer );
			screen.close( );
			timer.remove( );

			return stepped;
		}

		// P practises, 2 opens the runs tab and R switches what the delta compares against.
		bool keys_reach_the_actions( cm::CmScreen& screen, cm_actions_log_t& log, timer::Timer& timer ) {
			cm::ChamberPanel& panel = screen.panel( );
			screen.key( ui_key::p );
			screen.key( ui_key::w );
			const bool practised = log.m_log == "practice:sp_a1_intro1 ";

			// no board action: 1 keeps the runs, 3 is no tab.
			screen.key( ui_key::digit_0 + 1 );
			const bool kept = !panel.board_shown( );
			screen.key( ui_key::digit_0 + 2 );
			const bool tabs = kept && !panel.key( ui_key::digit_0 + 3 ) && !panel.board_shown( );

			screen.key( ui_key::r );
			const bool versus_wr = timer.comparison( ) == timer::comparison_t::world_record;
			screen.key( ui_key::r );
			const bool versus = versus_wr && timer.comparison( ) == timer::comparison_t::best_segments;

			return all_checks( "keys actions", { practised, tabs, versus } );
		}

		// Tab walks the run settings that can change; the arrows, Enter and Escape are then the panel's.
		bool keys_walk_the_run_settings( cm::CmScreen& screen, cm_actions_log_t& log, timer::Timer& timer ) {
			cm::ChamberPanel& panel = screen.panel( );
			// Tab: Race against, then the ghost; past the end
			// back to the list. Shift+Tab from the list starts at the end.
			log.m_log.clear( );
			screen.key( ui_key::tab );
			const bool compare = panel.focus( ) == cm::panel_focus_t::compare;
			screen.key( ui_key::right );
			const bool stepped = timer.comparison( ) == timer::comparison_t::personal_best;
			screen.key( ui_key::tab );
			const bool ghost = panel.focus( ) == cm::panel_focus_t::ghost;
			screen.key( ui_key::left );
			screen.key( ui_key::right );
			screen.key( ui_key::right );
			screen.key( ui_key::tab );
			const bool out = panel.focus( ) == cm::panel_focus_t::none;
			screen.key( ui_key::tab, true );
			const bool last = panel.focus( ) == cm::panel_focus_t::ghost;
			screen.key( ui_key::up );
			screen.key( ui_key::up );
			const bool top = panel.focus( ) == cm::panel_focus_t::compare && screen.selected( ) == 0;
			screen.key( ui_key::enter );
			const bool entered = timer.comparison( ) == timer::comparison_t::world_record && log.m_log == "set:pb_ghost=1 ";
			screen.key( ui_key::escape );
			const bool back = panel.focus( ) == cm::panel_focus_t::none && screen.showing( );
			screen.key( ui_key::escape );
			const bool closed = !screen.showing( );

			return all_checks( "keys settings",
			                   { compare, stepped, ghost, out, last, top, entered, back, closed } );
		}

		// every action has a key: P practises, 1 and 2 open the tabs, R switches what the run races, and Tab walks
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
			sources.m_store        = &store.m_store;
			sources.m_config       = &config;
			sources.m_actions      = log.actions( );
			screen.use( { &events, &config, &store.m_store, &ui } );

			if( !timer.install( timer_sources ) || !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool actions  = keys_reach_the_actions( screen, log, timer );
			const bool settings = keys_walk_the_run_settings( screen, log, timer );
			timer.remove( );

			return actions && settings;
		}

		// the panel the CM browser and the pause menu share: it binds into the screen's model, shows its chamber,
		// reads the toggles, and takes G, B and Escape only when they are its own.
		bool test_chamber_panel( ) {
			cm_store_t store;

			if( !store.fill( ) )
				return false;

			Ui               ui;
			cm_actions_log_t log;
			log.m_values[ static_cast< std::size_t >( demos::Demos::which( ) ) ] = 1;
			const ui_model_t model                                               = ui.create_model( "panel_test" );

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
			sources.m_store   = &store.m_store;
			sources.m_actions = log.actions( );
			screen.use( { &events, nullptr, &store.m_store, &ui } );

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
		    { "chamber pictures", test_chamber_pictures },
		    { "chamber backdrop", test_chamber_backdrop },
		    { "game pictures", test_game_pictures },
		    { "game picture kinds", test_game_picture_kinds },
		    { "cm rows", test_cm_rows },
		    { "cm chapters", test_cm_chapters },
		    { "cm detail", test_cm_detail },
		    { "cm coop start", test_cm_coop_start },
		    { "cm cheat mark", test_cm_cheat_mark },
		    { "cm cheat mark report", test_cheat_mark_report },
		    { "cm board pbs", test_cm_board_pbs },
		    { "cm screen", test_cm_screen },
		    { "cm compare", test_cm_compare },
		    { "cm keys", test_cm_keys },
		    { "cm stats tab", test_cm_stats_tab },
		};
	}

	const add_tests_t add{ tests };
}
