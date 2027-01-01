#include "events.h"
#include "game_state.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/progress_bar.h"
#include "loading/startup_files.h"
#include "render/present_trace.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "ui.h"
#include "vtf/vtf.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace p2sr::tests {
	namespace {
		// the engine names a load by its map, with or without a folder and
		// the extension.
		bool test_level_map( ) {
			// the forms a map name comes in.
			char       file[ 48 ];
			const bool plain = loading::level_map( "sp_a1_intro4", file, sizeof( file ) ) &&
			                   text_is( file, "sp_a1_intro4" );
			const bool path = loading::level_map( "maps/sp_a2_bts6.bsp", file, sizeof( file ) ) &&
			                  text_is( file, "sp_a2_bts6" );
			const bool back = loading::level_map( "maps\\mp_coop_lobby_3", file, sizeof( file ) ) &&
			                  text_is( file, "mp_coop_lobby_3" );

			// nothing to name.
			const bool none   = !loading::level_map( nullptr, file, sizeof( file ) ) && file[ 0 ] == '\0';
			const bool empty  = !loading::level_map( "", file, sizeof( file ) ) && file[ 0 ] == '\0';
			const bool folder = !loading::level_map( "maps/", file, sizeof( file ) ) && file[ 0 ] == '\0';

			return plain && path && back && none && empty && folder;
		}

		// official maps by name and chapter, a transition map in the chapter
		// it is played in, the coop hub in none, anything else by its file.
		bool test_describe_map( ) {
			// each kind of map in turn.
			loading::map_text_t text{ };
			loading::describe_map( "sp_a1_intro4", text );
			const bool chamber = text_is( text.m_name, "Smooth Jazz" ) &&
			                     text_is( text.m_where, "Chapter 1 \xC2\xB7 The Courtesy Call" );
			loading::describe_map( "sp_a3_00", text );
			const bool transition = text_is( text.m_name, "Long Fall" ) &&
			                        text_is( text.m_where, "Chapter 6 \xC2\xB7 The Fall" );
			loading::describe_map( "mp_coop_paint_come_along", text );
			const bool coop = text_is( text.m_where, "Course 5 \xC2\xB7 Mobility Gels" );
			loading::describe_map( "mp_coop_lobby_3", text );
			const bool hub = text_is( text.m_name, "Hub" ) && text.m_where[ 0 ] == '\0';
			loading::describe_map( "workshop_bridge", text );
			const bool other = text_is( text.m_name, "workshop_bridge" ) && text.m_where[ 0 ] == '\0';
			loading::describe_map( "", text );
			const bool unnamed = text_is( text.m_name, "Loading" );

			return chamber && transition && coop && hub && other && unnamed;
		}

		// the engine's stage tables; the bar never goes back.
		bool test_stage_percent( ) {
			// a local load's stages.
			const bool local = loading::stage_percent( 9, true, 0 ) == 20 &&
			                   loading::stage_percent( 19, true, 63 ) == 80 &&
			                   loading::stage_percent( 26, true, 95 ) == 100;

			// a stage without a share keeps what was reached.
			const bool unlisted = loading::stage_percent( 1, true, 12 ) == 12 &&
			                      loading::stage_percent( 27, true, 50 ) == 50 &&
			                      loading::stage_percent( -1, false, 5 ) == 5;

			// a guest connects (stage 3) after the stages numbered above it.
			const bool remote = loading::stage_percent( 17, false, 12 ) == 15 &&
			                    loading::stage_percent( 3, false, 15 ) == 20 &&
			                    loading::stage_percent( 3, true, 20 ) == 20;

			// never back.
			const bool forward = loading::stage_percent( 2, true, 50 ) == 50;

			return local && unlisted && remote && forward;
		}

		// the boot screen's bar: each start-up stage the engine logs
		// moves it to that stage's share; unknown stages and ones logged out
		// of order leave it, and it never reaches the first frame's share.
		bool test_boot_stage_percent( ) {
			// known stages, unknown ones and an earlier one.
			const bool listed = loading::boot_stage_percent( "game->Init", 2 ) == 40 &&
			                    loading::boot_stage_percent( "IGameSystem::PostInitAllSystems - Finish", 84 ) == 92;
			const bool unlisted = loading::boot_stage_percent( "Load of %s took %.3f", 40 ) == 40 &&
			                      loading::boot_stage_percent( nullptr, 12 ) == 12;
			const bool forward = loading::boot_stage_percent( "CSourceAppSystemGroup::Create()", 61 ) == 61;
			const bool below   = loading::boot_stage_percent( "IGameSystem::PostInitAllSystems - Finish", 0 ) <
			                   loading::first_frame_percent;

			return listed && unlisted && forward && below;
		}

		// the startup picture's VTF: a 7.2 header the engine reads
		// (80 bytes, BGRA8888, one level, no low-res image), then the pixels
		// in blue, green, red, alpha order.
		bool test_startup_vtf( ) {
			// a two pixel picture.
			const std::uint8_t rgba[ 8 ]{ 1, 2, 3, 4, 5, 6, 7, 8 };
			const std::string  vtf = loading::vtf_from_rgba( rgba, 2, 1 );

			if( vtf.size( ) != 88 )
				return false;

			// read the header and the pixels.
			sdk::VTFFileHeaderV7_2_t header{ };
			std::memcpy( &header, vtf.data( ), sizeof( header ) );
			const bool head = std::memcmp( vtf.data( ), "VTF\0", 4 ) == 0 && header.headerSize == 80 &&
			                  header.width == 2 && header.height == 1 &&
			                  header.imageFormat == sdk::IMAGE_FORMAT_BGRA8888 && header.numMipLevels == 1 &&
			                  header.lowResImageFormat == sdk::IMAGE_FORMAT_UNKNOWN;
			const bool pixels = vtf[ 80 ] == 3 && vtf[ 81 ] == 2 && vtf[ 82 ] == 1 && vtf[ 83 ] == 4 && vtf[ 84 ] == 7;

			return head && pixels && loading::vtf_from_rgba( rgba, 0, 1 ).empty( );
		}

		// a finished load without a level start ends after a while of frames that aren't loading, an unfinished one after a
		// longer while.
		bool test_load_over( ) {
			// still loading.
			loading::idle_t idle{ };
			const bool      loading = !loading::load_over( true, true, false, 0.016f, idle ) && idle.m_seconds == 0.0f;

			// finished: spawn_seconds.
			const bool spawns = !loading::load_over( true, false, false, 0.3f, idle ) &&
			                    loading::load_over( true, false, false, 0.3f, idle );

			// never finished: the wait starts over while it loads.
			idle             = { };
			const bool waits = !loading::load_over( false, false, false, 1.0f, idle ) &&
			                   !loading::load_over( false, true, false, 0.5f, idle ) && idle.m_seconds == 0.0f;
			const bool gives_up = !loading::load_over( false, false, false, 1.5f, idle ) &&
			                      loading::load_over( false, false, false, 0.6f, idle );

			return loading && spawns && waits && gives_up;
		}

		// at the menu a finished load ends after a few frames in a row, however short they are. an unfinished one doesn't.
		bool test_load_over_at_menu( ) {
			loading::idle_t idle{ };

			for( std::int32_t frame = 1; frame < loading::menu_frames; ++frame ) {
				if( loading::load_over( true, false, true, 0.001f, idle ) )
					return false;
			}

			// a frame that loads starts the count over.
			if( loading::load_over( true, true, true, 0.001f, idle ) || idle.m_menu_frames != 0 )
				return false;

			for( std::int32_t frame = 1; frame < loading::menu_frames; ++frame )
				loading::load_over( true, false, true, 0.001f, idle );

			const bool ends = loading::load_over( true, false, true, 0.001f, idle );

			return ends && !loading::load_over( false, false, true, 0.001f, idle );
		}

		// a load chained to another goes on along the rest of the same bar.
		bool test_continued_percent( ) {
			// the new load's percent covers what is left of the bar.
			return loading::continued_percent( 0.0f, 20 ) == 20 && loading::continued_percent( 50.0f, 0 ) == 50 &&
			       loading::continued_percent( 50.0f, 50 ) == 75 && loading::continued_percent( 50.0f, 100 ) == 100 &&
			       loading::continued_percent( 99.5f, 100 ) == 100;
		}

		// where the bar heads between stages: the next stage's
		// percentage in the same table, 100 after the last; the boot's runs
		// on to the first frame's and the ready one.
		bool test_next_stage_percent( ) {
			// a local load, a guest's and the boot.
			const bool local = loading::next_stage_percent( 0, true ) == 5 &&
			                   loading::next_stage_percent( 20, true ) == 50 &&
			                   loading::next_stage_percent( 87, true ) == 95 &&
			                   loading::next_stage_percent( 95, true ) == 100 &&
			                   loading::next_stage_percent( 100, true ) == 100;
			const bool remote = loading::next_stage_percent( 20, false ) == 30 &&
			                    loading::next_stage_percent( 30, false ) == 60;
			const bool boot = loading::next_boot_percent( 0 ) == 2 && loading::next_boot_percent( 2 ) == 40 &&
			                  loading::next_boot_percent( 92 ) == loading::first_frame_percent &&
			                  loading::next_boot_percent( loading::first_frame_percent ) == loading::ready_percent;

			return local && remote && boot;
		}

		// during a load the next step waits until the last was presented.
		bool bar_waits_for_presents( loading::ProgressBar& bar, std::int64_t& now ) {
			constexpr std::int64_t frame = loading::step_interval_us;

			bar.reach( 90.0f, 95.0f, now );
			now += frame;
			const bool stepped = bar.advance( now, 7 );
			now += frame;
			const bool waited = !bar.advance( now, 7 );
			now += frame;
			const bool shown = bar.advance( now, 8 ) && bar.advance( now + frame );

			return stepped && waited && shown;
		}

		// the finish glides from where the bar is to 100 in even steps, and stays there.
		bool bar_finishes( loading::ProgressBar& bar, std::int64_t& now ) {
			constexpr std::int64_t frame = loading::step_interval_us;

			// finish from 60.
			bar.start( 60.0f, now );
			bar.finish( now );
			float last      = bar.value( );
			float max_glide = 0.0f;

			int steps = 0;
			for( ; steps < 60 && !bar.full( ); ++steps ) {
				now += frame;
				bar.advance( now );
				max_glide = std::fmax( max_glide, bar.value( ) - last );
				last      = bar.value( );
			}

			const bool glides = bar.value( ) == 100.0f && max_glide <= loading::max_step + 0.01f && steps <= 8;
			const bool stays  = !bar.advance( now + frame ) && bar.value( ) == 100.0f;

			// a slow frame after the finish still steps no more than max_step.
			bar.start( 90.0f, now );
			bar.finish( now );
			const bool slow = bar.advance( now + 90000 ) && bar.value( ) == 95.0f && bar.advance( now + 130000 ) &&
			                  bar.full( );

			// a stage after the finish doesn't take it back.
			bar.reach( 99.0f, 100.0f, now );
			const bool full = bar.full( );

			return glides && slow && stays && full;
		}

		// the bar between stages at 60 a second: it never goes back, keeps moving in a long stage without reaching the
		// next one, never steps past max_step, ignores a lower stage, and glides to exactly 100 once done.
		bool test_progress_bar( ) {
			constexpr std::int64_t frame = loading::step_interval_us;

			// a bar in a stage from 20 towards 50.
			loading::ProgressBar bar;
			std::int64_t         now = 1000000;
			bar.start( 0.0f, now );
			bar.reach( 20.0f, 50.0f, now );
			bool  forward = true, bounded = true, small = true;
			float last   = bar.value( );
			float at_two = 0.0f;

			// five seconds of frames.
			for( int step = 0; step < 300; ++step ) {
				now += frame;
				bar.advance( now );
				forward = forward && bar.value( ) >= last;
				bounded = bounded && bar.value( ) < 50.0f;
				small   = small && bar.value( ) - last <= loading::max_step;
				last    = bar.value( );

				if( step == 120 )
					at_two = last;
			}

			// still moving after two seconds in one stage, and past most of it.
			const bool moving = last > at_two && at_two > 40.0f;

			// too soon for another step.
			const bool paced = !bar.advance( now + frame / 2 ) && bar.value( ) == last;

			// a lower stage changes nothing; a stage after a three second
			// stall makes no jump.
			bar.reach( 10.0f, 90.0f, now );
			now += frame;
			bar.advance( now );
			const bool ignored = bar.value( ) < 50.0f;
			now += 3000000;
			bar.reach( 80.0f, 81.0f, now );
			const float before = bar.value( );
			bar.advance( now );
			const bool stalled = bar.value( ) > before && bar.value( ) - before <= loading::max_step;

			// a second more, towards the new stage.
			for( int step = 0; step < 60; ++step ) {
				now += frame;
				bar.advance( now );
				bounded = bounded && bar.value( ) < 81.0f;
			}

			const bool caught_up = bar.value( ) > 79.0f;

			const bool presents = bar_waits_for_presents( bar, now );
			const bool finishes = bar_finishes( bar, now );

			return forward && bounded && small && moving && paced && ignored && stalled && caught_up && presents &&
			       finishes;
		}

		// how a bar's steps moved: its largest step, and the longest it
		// stood still before 100 (a still stretch runs from the step that
		// moved it to the one that moves it next).
		bool test_bar_motion( ) {
			// a time, a percent and a stage for each step.
			const loading::bar_sample_t samples[]{
			    { 0, 0.0f, -1 },
			    { 10000, 2.0f, 2 },
			    { 20000, 2.0f, 2 },
			    { 300000, 6.0f, 3 },
			    { 310000, 7.0f, 3 },
			    { 320000, 100.0f, 26 },
			    { 900000, 100.0f, 26 },
			};

			const loading::bar_motion_t motion = loading::bar_motion( samples, std::size( samples ) );
			const loading::bar_motion_t none   = loading::bar_motion( samples, 0 );
			const loading::bar_motion_t one    = loading::bar_motion( samples, 3 );

			return motion.m_max_step == 93.0f && motion.m_max_still_us == 290000 && none.m_max_step == 0.0f &&
			       none.m_max_still_us == 0 && one.m_max_step == 2.0f && one.m_max_still_us == 10000;
		}

		void count_close( void* context ) {
			++*static_cast< int* >( context );
		}

		int g_presents{ };

		bool count_present( void* ) {
			++g_presents;
			return true;
		}

		int g_settled{ };

		// the pictures the game has shown.
		std::uint32_t g_pictures{ };

		std::uint32_t count_pictures( void* ) {
			return g_pictures;
		}

		bool shown_since( void*, std::uint32_t before ) {
			return g_pictures != before;
		}

		void count_settled( void* ) {
			++g_settled;
		}

		bool run_time( void*, char* text, std::size_t size ) {
			std::snprintf( text, size, "%s", "1:02:03.45" );
			return true;
		}

		// later loads on the same screen: a remote one that is abandoned, and one right after it.
		bool later_loads( loading::LoadingScreen& screen, Events& events, const int& closed ) {
			game_state_t state{ };

			// a remote load starts again from 0; a map that isn't official
			// shows its file.
			const bool again = screen.begin( "maps/workshop_bridge.bsp", false ) &&
			                   text_is( screen.map_name( ), "workshop_bridge" ) && screen.percent( ) == 0;
			screen.progress( 3 );
			const bool remote = screen.percent( ) == 20;
			events.dispatch( frame_event_t{ 4, 3.0f, &state } );
			const bool abandoned = !screen.showing( ) && closed == 2;

			// a load right after keeps the one listener.
			const bool settling = screen.begin( "sp_a1_intro5", true ) && screen.covering( ) &&
			                      events.listener_count( event_t::frame ) == 1;

			// this load stays open while it is loading.
			state.m_loading = true;

			for( std::uint32_t frame = 0; frame < 40; ++frame )
				events.dispatch( frame_event_t{ 20 + frame, 0.016f, &state } );

			const bool stays = screen.showing( ) && events.listener_count( event_t::frame ) == 1;

			return again && remote && abandoned && settling && stays;
		}

		// the finish, the level start and the frames after it close a load that is open.
		bool load_closes( Ui& ui, loading::LoadingScreen& screen, Events& events, const int& closed ) {
			// frames while loading keep it; the finish fills the bar.
			game_state_t state{ };
			state.m_loading = true;
			events.dispatch( frame_event_t{ 1, 5.0f, &state } );
			screen.finish( );
			const bool kept = screen.showing( ) && screen.percent( ) == 100 && closed == 0;
			events.dispatch( frame_event_t{ 2, 0.016f, &state } );
			state.m_loading = false;
			events.dispatch( frame_event_t{ 3, 0.016f, &state } );
			const bool spawning = screen.showing( ) && closed == 0;

			// the level start closes it.
			events.dispatch( level_start_event_t{ } );
			const bool closing = !screen.showing( ) && screen.covering( ) &&
			                     !ui.showing( loading::LoadingScreen::screen_id ) && closed == 1;

			// it covers however many frames run until a picture shows, in which the UI applies the close.
			for( std::uint32_t frame = 0; frame < 40; ++frame )
				events.dispatch( frame_event_t{ 10 + frame, 0.001f, &state } );

			const bool covers = screen.covering( );
			++g_pictures;

			// then it listens until the bar has glided to 100 as it fades.

			for( std::uint32_t frame = 0; frame < 40 && events.listener_count( event_t::frame ) != 0; ++frame ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
				events.dispatch( frame_event_t{ 50 + frame, 0.02f, &state } );
			}

			const bool done = covers && !screen.covering( ) && screen.progress_bar( ).full( ) && g_settled == 1 &&
			                  events.listener_count( event_t::frame ) == 0 &&
			                  events.listener_count( event_t::level_start ) == 0;

			return kept && spawning && closing && done;
		}

		// a load opens it with the map and a fullgame run's time, moves the bar, and the first playable frame after the
		// finish closes it; no frame listener outside a load, and off keeps the stock screen.
		bool test_loading_screen( ) {
			Ui     ui;
			Events events;
			int    closed = 0;

			// a screen with counting stand-ins.
			loading::LoadingScreen            screen;
			loading::LoadingScreen::sources_t sources{ &ui, &events, &count_close, &closed, &count_present,
			                                           &run_time, &count_settled, nullptr };
			sources.m_pictures    = &count_pictures;
			sources.m_shown_since = &shown_since;

			g_presents = 0;
			g_settled  = 0;

			if( !screen.install( sources ) || events.listener_count( event_t::frame ) != 0 )
				return false;

			// a load of an official map opens it.
			screen.set_badge( { run_mode::badge_level_t::legal, "Run is legal", 0, 0 } );
			const bool opened = screen.begin( "sp_a1_intro4", true ) &&
			                    ui.showing( loading::LoadingScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == 1 &&
			                    text_is( screen.map_name( ), "Smooth Jazz" ) && text_is( screen.file( ), "sp_a1_intro4" ) &&
			                    screen.percent( ) == 0 && text_is( screen.run_time( ), "1:02:03.45" ) &&
			                    events.listener_count( event_t::level_start ) == 1;

			// an earlier stage leaves the bar.
			screen.progress( 9 );
			screen.progress( 2 );

			// every progress call offers the UI a present.
			const bool moved = screen.percent( ) == 20 && g_presents == 2;

			const bool ended = load_closes( ui, screen, events, closed );
			const bool later = later_loads( screen, events, closed );
			screen.remove( );

			// switched off, it never opens.
			if( !screen.install( { &ui, &events, &count_close, &closed, nullptr, nullptr, nullptr, nullptr } ) )
				return false;

			screen.set_enabled( false );
			const bool off = !screen.begin( "sp_a1_intro4", true ) && !screen.showing( ) && !screen.covering( ) &&
			                 events.listener_count( event_t::frame ) == 0;
			screen.remove( );

			return opened && moved && ended && later && off;
		}

		// a held screen stays through frames that load nothing. the map's own load takes it over: the bar goes on, and a
		// load without a name keeps the map's. without a load it closes when it is let go.
		bool test_held_screen( ) {
			checks_t     all;
			Ui           ui;
			Events       events;
			int          closed = 0;
			game_state_t menu{ };

			loading::LoadingScreen screen;
			all( screen.install( { &ui, &events, &count_close, &closed, nullptr, nullptr, nullptr, nullptr } ) );

			// held for a while.
			all( screen.hold( "mp_coop_doors", 0, 8 ) && screen.showing( ) );
			for( std::uint64_t frame = 1; frame < 20; ++frame )
				events.dispatch( frame_event_t{ frame, 1.0f, &menu } );

			all( screen.showing( ) && screen.hold( "mp_coop_doors", 8, 16 ) && closed == 0 );

			// the map loads.
			all( screen.begin( nullptr, false ) && text_is( screen.map_name( ), "Doors" ) );
			screen.release( );
			all( screen.showing( ) );
			screen.finish( );
			events.dispatch( level_start_event_t{ } );
			all( !screen.showing( ) && closed == 1 );

			// it never does.
			all( screen.hold( "mp_coop_doors", 0, 8 ) );
			screen.release( );
			all( !screen.showing( ) && closed == 2 );

			return all.m_passed;
		}

		// a load that ends at the menu: the screen stays for a level that follows within a few frames, and is gone soon when
		// none does.
		bool test_load_ends_at_menu( ) {
			checks_t     all;
			Ui           ui;
			Events       events;
			int          closed = 0;
			game_state_t menu{ };

			loading::LoadingScreen screen;
			all( screen.install( { &ui, &events, &count_close, &closed, nullptr, nullptr, nullptr, nullptr } ) );

			// the next level begins to load a few frames after the menu came.
			all( screen.begin( "sp_a1_intro4", true ) );
			screen.finish( );
			for( std::uint64_t frame = 1; frame < 6; ++frame )
				events.dispatch( frame_event_t{ frame, 0.016f, &menu } );

			all( screen.showing( ) && screen.begin( "sp_a1_intro5", true ) && closed == 0 );

			// nothing follows that one.
			screen.finish( );
			for( std::int32_t frame = 0; frame < loading::menu_frames; ++frame ) {
				all( screen.showing( ) );
				events.dispatch( frame_event_t{ 10, 0.016f, &menu } );
			}

			all( !screen.showing( ) && closed == 1 );

			return all.m_passed;
		}

		// seconds of frames at 60 a second while the game loads.
		void dispatch_loading( Events& events, float seconds ) {
			game_state_t state{ };
			state.m_loading = true;

			for( float passed = 0.0f; passed < seconds; passed += 0.016f )
				events.dispatch( frame_event_t{ 1, 0.016f, &state } );
		}

		// a coop load that stands still for a while offers the way out, by its button and its key, and starts the wait
		// over once it moves on.
		bool test_leave_hung_load( ) {
			checks_t all;
			Ui       ui;
			Events   events;
			int      left = 0;

			loading::LoadingScreen            screen;
			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_leave   = &count_close;
			sources.m_context = &left;
			all( screen.install( sources ) );

			// a guest waits for the server. before the button shows, neither it nor its key does anything.
			all( screen.begin( nullptr, false ) );
			dispatch_loading( events, loading::leave_seconds - 1.0f );
			screen.key( ui_key::escape );
			screen.leave( );
			all( !screen.can_leave( ) && left == 0 );
			dispatch_loading( events, 1.5f );
			all( screen.can_leave( ) );

			// it moves on: the button goes, and comes back only after another wait.
			screen.progress( 12 );
			screen.key( ui_key::escape );
			all( !screen.can_leave( ) && left == 0 );
			dispatch_loading( events, loading::leave_seconds - 1.0f );
			all( !screen.can_leave( ) );
			dispatch_loading( events, 1.5f );

			// another key leaves it; Escape ends the session once.
			screen.key( ui_key::enter );
			all( screen.can_leave( ) && left == 0 );
			screen.key( ui_key::escape );
			screen.key( ui_key::escape );
			all( !screen.can_leave( ) && left == 1 );

			// the screen goes with the load.
			game_state_t menu{ };
			events.dispatch( frame_event_t{ 1, loading::spawn_seconds, &menu } );
			all( !screen.showing( ) );

			return all.m_passed;
		}

		// loads that may take as long as they like: single player, a host swap's wait, and a slow computer's, whose frames
		// load a part of the map each.
		bool test_no_way_out( ) {
			checks_t all;
			Ui       ui;
			Events   events;
			int      left = 0;

			loading::LoadingScreen            screen;
			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_leave   = &count_close;
			sources.m_context = &left;
			all( screen.install( sources ) );

			const float long_wait = 2.0f * loading::leave_seconds;

			// a host swap, before its map loads.
			all( screen.hold( "mp_coop_doors", 0, 8 ) );
			dispatch_loading( events, long_wait );
			all( !screen.can_leave( ) );

			// that map's load: the wait counts from its start.
			all( screen.begin( "mp_coop_doors", true ) );
			dispatch_loading( events, loading::leave_seconds - 1.0f );
			all( !screen.can_leave( ) );

			// single player.
			all( screen.begin( "sp_a1_intro4", true ) );
			dispatch_loading( events, long_wait );
			all( !screen.can_leave( ) );

			// a slow computer.
			float waiting = 0.0f;
			for( int frame = 0; frame < 100; ++frame )
				all( !loading::load_hangs( loading::busy_frame_seconds, waiting ) );

			screen.key( ui_key::escape );
			all( left == 0 );

			return all.m_passed;
		}

		std::string relay_author( void*, const char* map ) {
			return text_is( map, "workshop/11/relay" ) ? "Chell" : "";
		}

		// a workshop map by the name Steam gave it, with its author under it.
		bool test_workshop_name( ) {
			Ui                                ui;
			Events                            events;
			loading::LoadingScreen            screen;
			loading::LoadingScreen::sources_t sources{ };
			sources.m_ui                  = &ui;
			sources.m_events              = &events;
			sources.m_names.m_find        = relay_name;
			sources.m_names.m_find_author = relay_author;

			const bool named = screen.install( sources ) && screen.begin( "workshop/11/relay", true ) &&
			                   text_is( screen.map_name( ), "Laser Relay" ) && text_is( screen.author( ), "Chell" ) &&
			                   text_is( screen.file( ), "relay" );

			// nothing of it stays for a map Steam gave no name.
			return named && screen.begin( "workshop/12/other", true ) && text_is( screen.map_name( ), "other" ) &&
			       text_is( screen.author( ), "" );
		}

		float g_cover_percent{ -1.0f };
		int   g_cover_closed{ };

		float cover_percent( void* ) {
			return g_cover_percent;
		}

		void close_cover( void* ) {
			++g_cover_closed;
		}

		bool present_always( void* ) {
			return true;
		}

		// a restart is one screen: ready once faded in, its bar at switching_percent; the next game's boot screen
		// carries the caption and bar on and closes the cover after its first present. without a cover nothing is
		// closed.
		bool test_restart_screens( ) {
			Ui     ui;
			Events events;

			// the switching screen: ready only after its fade, gone once closed.
			loading::SwitchingScreen switching;
			game_state_t             state{ };

			const bool opened = switching.install( ui, events ) && switching.open( "Switching to runs" ) &&
			                    ui.showing( loading::SwitchingScreen::screen_id ) && !switching.ready( ) &&
			                    events.listener_count( event_t::frame ) == 1;
			events.dispatch( frame_event_t{ 1, 0.1f, &state } );
			const bool waiting = !switching.ready( );
			events.dispatch( frame_event_t{ 2, 0.1f, &state } );
			const bool ready = switching.ready( );
			switching.close( );
			const bool closed = !ui.showing( loading::SwitchingScreen::screen_id ) &&
			                    events.listener_count( event_t::frame ) == 0;
			switching.remove( );

			// the boot screen takes over from a cover at 30 %.
			loading::BootScreen            boot;
			loading::BootScreen::sources_t sources{ };
			sources.m_ui            = &ui;
			sources.m_events        = &events;
			sources.m_present       = &present_always;
			sources.m_cover_percent = &cover_percent;
			sources.m_close_cover   = &close_cover;
			g_cover_percent         = 30.0f;
			g_cover_closed          = 0;
			const bool installed    = boot.install( sources, "Switching to runs" ) && boot.showing( );
			boot.stage( "CSourceAppSystemGroup::Create()" );

			// the cover's 30 % holds, the stage's 2 % is 2 % of the rest; the
			// cover stays until the second present.
			const bool handed = g_cover_closed == 0 && boot.presents( ) == 1 && boot.bar( ) >= 30.0f;
			boot.stage( "game->Init" );
			boot.stage( "SetMode - Finish" );
			const bool once = g_cover_closed == 1;
			boot.remove( );

			// without a cover.
			g_cover_percent = -1.0f;
			const bool none = boot.install( sources ) &&
			                  ( boot.stage( "game->Init" ), boot.stage( "SetMode - Finish" ), g_cover_closed == 1 );
			boot.remove( );

			return opened && waiting && ready && closed && installed && handed && once && none;
		}

		void listener_started( void*, const char*, bool ) {
		}

		// four listeners fit, one without a function doesn't count, and
		// removing one keeps the others.
		bool test_load_hooks_listeners( ) {
			// four of five fit.
			LoadHooks       hooks;
			int             contexts[ 5 ]{ };
			load_listener_t listener{ &listener_started, nullptr, nullptr, nullptr };
			bool            added = true;

			for( int& context : contexts ) {
				listener.m_context = &context;
				added              = added && ( hooks.add_listener( listener ) == ( &context != &contexts[ 4 ] ) );
			}

			// a removed one makes room for exactly one.
			const bool empty = !hooks.add_listener( { nullptr, nullptr, nullptr, &contexts[ 0 ] } );
			hooks.remove_listener( &contexts[ 1 ] );
			listener.m_context = &contexts[ 4 ];
			const bool room    = hooks.add_listener( listener ) && !hooks.add_listener( listener );

			return added && empty && room && !hooks.hooked( ) && !hooks.loading( );
		}

		// a load's presents: the first one, the covered ones, the longest
		// interval, other threads, the ones over a still, which
		// aren't gap frames; nothing counts while disarmed.
		bool test_present_trace( ) {
			// disarmed, nothing counts.
			PresentTrace trace;
			trace.record( 100, 0, false, 1 );
			const bool idle = !trace.armed( ) && trace.read( ).m_presents == 0;

			// five presents, one from another thread.
			trace.arm( 1000, 7 );
			trace.record( 1200, 0, true, 7 );
			trace.record( 1500, 400, false, 7 );
			trace.record( 2000, PresentTrace::covered, false, 7 );
			trace.record( 12000, PresentTrace::covered, false, 9 );
			trace.record( 14000, PresentTrace::covered, false, 7 );
			const present_stats_t stats   = trace.read( );
			const bool            counted = stats.m_presents == 5 && stats.m_uncovered == 1 && stats.m_stilled == 1 &&
			                     stats.m_other_thread == 1 && stats.m_first_us == 200 &&
			                     stats.m_first_covered_us == 200 && stats.m_max_interval_us == 10000 &&
			                     stats.m_total_interval_us == 12800;

			// frame by frame: each present's time, opacity, still and thread.
			const present_frame_t first  = trace.frame( 0 );
			const present_frame_t second = trace.frame( 1 );
			const present_frame_t fourth = trace.frame( 3 );
			const bool            frames = first.m_us == 200 && first.m_opacity == 0 && first.m_still == 1 &&
			                    second.m_opacity == 400 && second.m_still == 0 && second.m_thread == 0 &&
			                    fourth.m_us == 11000 && fourth.m_thread == 1 &&
			                    trace.frame( PresentTrace::max_frames ).m_us == 0;

			// disarmed again.
			trace.disarm( );
			trace.record( 20000, 0, false, 7 );
			const bool stopped = trace.read( ).m_presents == 5;

			// armed again, it starts over.
			trace.arm( 30000, 7 );
			const present_stats_t fresh = trace.read( );
			const bool            again = fresh.m_presents == 0 && fresh.m_stilled == 0 && fresh.m_first_us == -1 &&
			                   fresh.m_first_covered_us == -1 && fresh.m_total_interval_us == 0;

			return idle && counted && frames && stopped && again;
		}

		const test_t tests[]{
		    { "level_map", &test_level_map },
		    { "describe_map", &test_describe_map },
		    { "loading workshop name", &test_workshop_name },
		    { "stage_percent", &test_stage_percent },
		    { "boot_stage_percent", &test_boot_stage_percent },
		    { "startup_vtf", &test_startup_vtf },
		    { "load_over", &test_load_over },
		    { "load_over_at_menu", &test_load_over_at_menu },
		    { "continued_percent", &test_continued_percent },
		    { "next_stage_percent", &test_next_stage_percent },
		    { "progress_bar", &test_progress_bar },
		    { "bar_motion", &test_bar_motion },
		    { "loading_screen", &test_loading_screen },
		    { "leave_hung_load", &test_leave_hung_load },
		    { "loading_no_way_out", &test_no_way_out },
		    { "loading_held", &test_held_screen },
		    { "loading_ends_at_menu", &test_load_ends_at_menu },
		    { "restart_screens", &test_restart_screens },
		    { "load_hooks_listeners", &test_load_hooks_listeners },
		    { "present_trace", &test_present_trace },
		};
	}

	const add_tests_t add{ tests };
}
