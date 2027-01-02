#include "events.h"
#include "fake_game/fake_display.h"
#include "fake_game/test_client.h"
#include "fullgame/fullgame.h"
#include "game_state.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/progress_bar.h"
#include "loading/startup_files.h"
#include "render/present_trace.h"
#include "screen_input.h"
#include "shown.h"
#include "test_support.h"
#include "tests.h"
#include "vtf/vtf.h"
#include "workshop/local_maps.h"
#include "workshop/map_index.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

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
			bool  forward = true, bounded = true, small_steps = true;
			float last   = bar.value( );
			float at_two = 0.0f;

			// five seconds of frames.
			for( int step = 0; step < 300; ++step ) {
				now += frame;
				bar.advance( now );
				forward     = forward && bar.value( ) >= last;
				bounded     = bounded && bar.value( ) < 50.0f;
				small_steps = small_steps && bar.value( ) - last <= loading::max_step;
				last        = bar.value( );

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

			return forward && bounded && small_steps && moving && paced && ignored && stalled && caught_up && presents &&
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

		// what the screens keep to themselves.
		load_listener_t ( LoadHooks::*g_load_listeners )[ LoadHooks::max_listeners ]{ };
		std::int32_t loading::LoadingScreen::* g_stage_reached{ };
		void ( loading::BootScreen::*g_carry_on_from )( float ){ };
		bool loading::BootScreen::* g_cover_open{ };
	}

	template struct private_member_t< g_load_listeners, &LoadHooks::m_listeners >;
	template struct private_member_t< g_stage_reached, &loading::LoadingScreen::m_progress >;
	template struct private_member_t< g_carry_on_from, &loading::BootScreen::carry_on_from >;
	template struct private_member_t< g_cover_open, &loading::BootScreen::m_cover_open >;

	namespace {
		// what the loading screen says there.
		bool says( const char* name, const char* expected ) {
			return text_is( shown( loading::LoadingScreen::model_name, name ).c_str( ), expected );
		}

		// a client with the loading screen, in a game that loads when the test says so.
		struct load_rig_t {
			TestClient              m_client;
			FakeDisplay             m_display{ m_client.client( ) };
			RenderHook&             m_render{ m_client.get< GameDisplay >( ).render( ) };
			Events&                 m_events{ m_client.events( ) };
			loading::LoadingScreen& m_screen{ m_client.get< loading::LoadingScreen >( ) };

			bool start( ) {
				m_display.add_device( );
				return m_client.start< LoadHooks, loading::LoadingScreen >( );
			}

			// what the load hooks tell the client as the engine loads.
			const load_listener_t& hooks( ) const {
				return ( m_client.get< LoadHooks >( ).*g_load_listeners )[ 0 ];
			}

			// true when the screen covers the load.
			bool load( const char* level, bool local_server ) {
				hooks( ).m_started( hooks( ).m_context, level, local_server );
				return m_screen.showing( );
			}

			void progress( std::int32_t stage ) {
				hooks( ).m_progress( hooks( ).m_context, stage );
			}

			void finish( ) {
				hooks( ).m_finished( hooks( ).m_context );
			}

			void frame( float seconds, bool loading ) {
				m_client.game( ).m_state.m_loading = loading;
				m_events.dispatch( frame_event_t{ 1, seconds, &m_client.game( ).m_state } );
			}

			// seconds of frames at 60 a second while the game loads.
			void load_for( float seconds ) {
				for( float passed = 0.0f; passed < seconds; passed += 0.016f )
					frame( 0.016f, true );
			}

			// the percentage of the stage the engine reached, which the bar eases to.
			std::int32_t percent( ) const {
				return m_screen.*g_stage_reached;
			}
		};

		// later loads on the same screen: a remote one that is abandoned, and one right after it.
		bool later_loads( load_rig_t& rig ) {
			checks_t all;

			// a remote load starts again from 0; a map that isn't official
			// shows its file.
			all( rig.load( "maps/workshop_bridge.bsp", false ) && says( "name", "workshop_bridge" ) && rig.percent( ) == 0 );
			rig.progress( 3 );
			all( rig.percent( ) == 20 && rig.m_render.present_ui( 0 ) );

			// with the screen gone, the UI presents by itself no longer.
			rig.frame( 3.0f, false );
			all( !rig.m_screen.showing( ) && !rig.m_render.present_ui( 0 ) );

			// a load right after keeps the one listener.
			all( rig.load( "sp_a1_intro5", true ) && rig.m_screen.covering( ) &&
			     rig.m_events.listener_count( event_t::frame ) == 1 );

			// this load stays open while it is loading.
			rig.load_for( 0.6f );
			all( rig.m_screen.showing( ) && rig.m_events.listener_count( event_t::frame ) == 1 );

			return all.m_passed;
		}

		// the finish, the level start and the frames after it close a load that is open.
		bool load_closes( load_rig_t& rig ) {
			checks_t all;

			// frames while loading keep it; the finish fills the bar.
			rig.frame( 5.0f, true );
			rig.finish( );
			all( rig.m_screen.showing( ) && rig.percent( ) == 100 );
			rig.frame( 0.016f, true );
			rig.frame( 0.016f, false );
			all( rig.m_screen.showing( ) );

			// the level start closes it.
			rig.m_events.dispatch( level_start_event_t{ } );
			all( !rig.m_screen.showing( ) && rig.m_screen.covering( ) &&
			     !rig.m_client.ui( ).showing( loading::LoadingScreen::screen_id ) );

			// it covers however many frames run until a picture shows, in which the UI applies the close.
			for( int frame = 0; frame < 40; ++frame )
				rig.frame( 0.001f, false );

			all( rig.m_screen.covering( ) );
			rig.m_display.show_pictures( 2 );

			// then it listens until the bar has glided to 100 as it fades.
			for( int frame = 0; frame < 40 && rig.m_events.listener_count( event_t::frame ) != 0; ++frame ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
				rig.frame( 0.02f, false );
			}

			all( !rig.m_screen.covering( ) && says( "bar", "100" ) && says( "progress", "100" ) );
			all( rig.m_events.listener_count( event_t::frame ) == 0 &&
			     rig.m_events.listener_count( event_t::level_start ) == 0 );

			return all.m_passed;
		}

		// a load opens it with the map, moves the bar, and the first playable frame after the finish closes it; no frame
		// listener outside a load, and off keeps the stock screen.
		bool test_loading_screen( ) {
			load_rig_t rig;
			if( !rig.start( ) || rig.m_events.listener_count( event_t::frame ) != 0 )
				return false;

			// a load of an official map opens it.
			checks_t all;
			rig.m_screen.set_badge( { run_mode::badge_level_t::legal, "Run is legal", 0, 0 } );
			all( rig.load( "sp_a1_intro4", true ) && rig.m_client.ui( ).showing( loading::LoadingScreen::screen_id ) );
			all( rig.m_events.listener_count( event_t::frame ) == 1 &&
			     rig.m_events.listener_count( event_t::level_start ) == 1 );
			all( says( "name", "Smooth Jazz" ) && says( "file", "sp_a1_intro4" ) && says( "badge", "Run is legal" ) );
			all( says( "run_time", "" ) && says( "progress", "0" ) && rig.percent( ) == 0 );

			// every progress call presents the UI, if a frame is due. an earlier stage leaves the bar.
			for( const std::int32_t stage : { 9, 2 } ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
				rig.progress( stage );
			}

			all( rig.percent( ) == 20 && rig.m_render.load_presents( ) == 2 );

			all( load_closes( rig ) && later_loads( rig ) );

			// switched off, it never opens.
			rig.m_client.stop( );
			all( rig.m_client.client( ).set_feature( loading::LoadingScreen::which( ), 0 ) && rig.start( ) );
			all( !rig.load( "sp_a1_intro4", true ) && !rig.m_screen.covering( ) &&
			     rig.m_events.listener_count( event_t::frame ) == 0 );

			return all.m_passed;
		}

		// the running fullgame run's time stands under the map.
		bool test_loading_run_time( ) {
			load_rig_t       rig;
			fullgame::Timer& run = rig.m_client.get< fullgame::Timer >( );

			checks_t all;
			all( rig.start( ) && rig.m_client.start< fullgame::Timer >( ) );
			all( run.follow_start( "sp", 0 ) && run.follow_split( "Smooth Jazz", 223407 ) );
			all( rig.load( "sp_a1_intro4", true ) && says( "run_time", "1:02:03.45" ) );

			return all.m_passed;
		}

		// a held screen stays through frames that load nothing. the map's own load takes it over: the bar goes on, and a
		// load without a name keeps the map's. without a load it closes when it is let go.
		bool test_held_screen( ) {
			load_rig_t rig;
			checks_t   all;
			all( rig.start( ) );

			// held for a while.
			all( rig.m_screen.hold( "mp_coop_doors", 0, 8 ) && rig.m_screen.showing( ) );

			for( int frame = 1; frame < 20; ++frame )
				rig.frame( 1.0f, false );

			all( rig.m_screen.showing( ) && rig.m_screen.hold( "mp_coop_doors", 8, 16 ) );

			// the map loads.
			all( rig.load( nullptr, false ) && says( "name", "Doors" ) );
			rig.m_screen.release( );
			all( rig.m_screen.showing( ) );
			rig.finish( );
			rig.m_events.dispatch( level_start_event_t{ } );
			all( !rig.m_screen.showing( ) );

			// it never does.
			all( rig.m_screen.hold( "mp_coop_doors", 0, 8 ) );
			rig.m_screen.release( );
			all( !rig.m_screen.showing( ) );

			return all.m_passed;
		}

		// a load that ends at the menu: the screen stays for a level that follows within a few frames, and is gone soon when
		// none does.
		bool test_load_ends_at_menu( ) {
			load_rig_t rig;
			checks_t   all;
			all( rig.start( ) );

			// the next level begins to load a few frames after the menu came.
			all( rig.load( "sp_a1_intro4", true ) );
			rig.finish( );

			for( int frame = 1; frame < 6; ++frame )
				rig.frame( 0.016f, false );

			all( rig.m_screen.showing( ) && rig.load( "sp_a1_intro5", true ) );

			// nothing follows that one.
			rig.finish( );

			for( std::int32_t frame = 0; frame < loading::menu_frames; ++frame ) {
				all( rig.m_screen.showing( ) );
				rig.frame( 0.016f, false );
			}

			all( !rig.m_screen.showing( ) );

			return all.m_passed;
		}

		// a coop load that stands still for a while offers the way out, by its button and its key, and starts the wait
		// over once it moves on.
		bool test_leave_hung_load( ) {
			load_rig_t                        rig;
			loading::LoadingScreen&           screen = rig.m_screen;
			const std::vector< std::string >& ran    = rig.m_client.game( ).m_commands;

			checks_t all;
			all( rig.start( ) );

			// a guest waits for the server. before the button shows, neither it nor its key does anything.
			all( rig.load( nullptr, false ) );
			rig.load_for( loading::leave_seconds - 1.0f );
			screen.key( ui_key::escape );
			screen.leave( );
			all( !screen.can_leave( ) && ran.empty( ) );
			rig.load_for( 1.5f );
			all( screen.can_leave( ) && says( "can_leave", "1" ) );

			// it moves on: the button goes, and comes back only after another wait.
			rig.progress( 12 );
			screen.key( ui_key::escape );
			all( !screen.can_leave( ) && ran.empty( ) );
			rig.load_for( loading::leave_seconds - 1.0f );
			all( !screen.can_leave( ) );
			rig.load_for( 1.5f );

			// another key leaves it; Escape ends the session once.
			screen.key( ui_key::enter );
			all( screen.can_leave( ) && ran.empty( ) );
			screen.key( ui_key::escape );
			screen.key( ui_key::escape );
			all( !screen.can_leave( ) && ran == std::vector< std::string >{ "disconnect" } );

			// the screen goes with the load.
			rig.frame( loading::spawn_seconds, false );
			all( !screen.showing( ) );

			return all.m_passed;
		}

		// loads that may take as long as they like: single player, a host swap's wait, and a slow computer's, whose frames
		// load a part of the map each.
		bool test_no_way_out( ) {
			load_rig_t rig;
			checks_t   all;
			all( rig.start( ) );

			const float long_wait = 2.0f * loading::leave_seconds;

			// a host swap, before its map loads.
			all( rig.m_screen.hold( "mp_coop_doors", 0, 8 ) );
			rig.load_for( long_wait );
			all( !rig.m_screen.can_leave( ) );

			// that map's load: the wait counts from its start.
			all( rig.load( "mp_coop_doors", true ) );
			rig.load_for( loading::leave_seconds - 1.0f );
			all( !rig.m_screen.can_leave( ) );

			// single player.
			all( rig.load( "sp_a1_intro4", true ) );
			rig.load_for( long_wait );
			all( !rig.m_screen.can_leave( ) );

			// a slow computer.
			float waiting = 0.0f;
			for( int frame = 0; frame < 100; ++frame )
				all( !loading::load_hangs( loading::busy_frame_seconds, waiting ) );

			rig.m_screen.key( ui_key::escape );
			all( rig.m_client.game( ).m_commands.empty( ) );

			return all.m_passed;
		}

		// a workshop map by the name Steam gave it, with its author under it.
		bool test_workshop_name( ) {
			load_rig_t       rig;
			const TempFolder folder{ "loading_name" };

			workshop::index_t known;
			known[ 11 ].m_name   = "Laser Relay";
			known[ 11 ].m_author = "Chell";
			put_file( folder.file( "workshop/index.json" ), workshop::write_index( known ) );

			// the client's list of maps knows them without the maps.
			rig.m_client.get< workshop::LocalMaps >( ).connect( "", folder.path( ) );

			const bool named = rig.start( ) && rig.load( "workshop/11/relay", true ) && says( "name", "Laser Relay" ) &&
			                   says( "author", "Chell" ) && says( "file", "" );

			// nothing of it stays for a map Steam gave no name.
			return named && rig.load( "workshop/12/other", true ) && says( "name", "other" ) && says( "author", "" );
		}

		// a restart's switching screen: ready only after its fade, gone once closed.
		bool test_switching_screen( ) {
			TestClient                client;
			const FakeDisplay         display{ client.client( ) };
			loading::SwitchingScreen& switching = client.get< loading::SwitchingScreen >( );
			const game_state_t&       state     = client.client( ).game_state( );

			checks_t all;
			all( client.start< loading::SwitchingScreen >( ) && switching.open( "Switching to runs" ) );
			all( client.ui( ).showing( loading::SwitchingScreen::screen_id ) && !switching.ready( ) );
			all( text_is( shown( loading::SwitchingScreen::model_name, "caption" ).c_str( ), "Switching to runs" ) );
			all( client.events( ).listener_count( event_t::frame ) == 1 );

			client.events( ).dispatch( frame_event_t{ 1, 0.1f, &state } );
			all( !switching.ready( ) );
			client.events( ).dispatch( frame_event_t{ 2, 0.1f, &state } );
			all( switching.ready( ) );

			switching.close( );
			all( !client.ui( ).showing( loading::SwitchingScreen::screen_id ) );
			all( client.events( ).listener_count( event_t::frame ) == 0 );

			return all.m_passed;
		}

		// the boot screen of the next game: one stage after another, each with a present. a restart's cover is over it with
		// its bar at 30 %, or there is none.
		bool boots( bool covered ) {
			TestClient           client;
			FakeDisplay          display{ client.client( ) };
			loading::BootScreen& boot   = client.get< loading::BootScreen >( );
			const RenderHook&    render = client.get< GameDisplay >( ).render( );
			display.add_device( );

			checks_t all;
			all( client.start< loading::BootScreen >( ) && boot.open( "Switching to runs" ) && boot.showing( ) );
			all( text_is( shown( loading::BootScreen::model_name, "caption" ).c_str( ), "Switching to runs" ) );

			if( covered )
				( boot.*g_carry_on_from )( 30.0f );

			// the cover's 30 % holds, the stage's 2 % is 2 % of the rest. the cover stays until the second present.
			std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
			boot.stage( "CSourceAppSystemGroup::Create()" );

			const float bar = std::strtof( shown( loading::BootScreen::model_name, "bar" ).c_str( ), nullptr );
			all( render.load_presents( ) == 1 && boot.*g_cover_open == covered );
			all( covered ? bar >= 30.0f : bar < 2.0f );

			std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
			boot.stage( "game->Init" );
			all( render.load_presents( ) == 2 && !( boot.*g_cover_open ) );

			return all.m_passed;
		}

		// a restart is one screen: the next game's boot screen carries the caption and bar on, and lets the cover go after
		// its second present. without a cover it starts at 0.
		bool test_boot_screen( ) {
			return boots( true ) && boots( false );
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
		    { "loading_run_time", &test_loading_run_time },
		    { "switching_screen", &test_switching_screen },
		    { "boot_screen", &test_boot_screen },
		    { "load_hooks_listeners", &test_load_hooks_listeners },
		    { "present_trace", &test_present_trace },
		};
	}

	const add_tests_t add{ tests };
}
