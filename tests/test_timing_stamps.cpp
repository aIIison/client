#include "bridge/engine_bridge.h"
#include "bridge/rush.h"
#include "demo_support.h"
#include "demos/demo_stamps.h"
#include "demos/timing_meters.h"
#include "events.h"
#include "fake_cvars.h"
#include "fps/frametime_uncap.h"
#include "fullgame/fullgame.h"
#include "loading/load_uncap.h"
#include "menus/pause_screen.h"
#include "private_member.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// what a demo says of the game's speed, its clamped frames, its loads and its pauses, on a clock the test sets.
namespace p2sr::tests {
	namespace {
		namespace stamp = demos::stamp;
		using texts_t   = std::vector< std::string >;

		// -- what the client's parts know of a frame --

		const float* FrametimeUncap::* g_passed{ };
		const float* FrametimeUncap::* g_counted{ };
		BytePatch FrametimeUncap::* g_floor_patch{ };
		sdk::ConVar* LoadUncap::* g_fps_max{ };
		LoadUncapValue LoadUncap::* g_lifted_cap{ };
		float Rush::* g_fixed_step{ };
		bool pause::PauseScreen::* g_pause_open{ };

		bool fullgame::Timer::* g_own_map{ };
		bool fullgame::Timer::* g_in_level{ };
		char ( fullgame::Timer::*g_timer_map )[ max_store_map ]{ };
		double fullgame::Timer::* g_paused_seconds{ };
		timer::timer_state_t fullgame::Timer::* g_timer_state{ };
	}

	template struct private_member_t< g_passed, &FrametimeUncap::m_passed >;
	template struct private_member_t< g_counted, &FrametimeUncap::m_counted >;
	template struct private_member_t< g_floor_patch, &FrametimeUncap::m_patch >;
	template struct private_member_t< g_fps_max, &LoadUncap::m_fps_max >;
	template struct private_member_t< g_lifted_cap, &LoadUncap::m_value >;
	template struct private_member_t< g_fixed_step, &Rush::m_frame >;
	template struct private_member_t< g_pause_open, &pause::PauseScreen::m_open >;

	template struct private_member_t< g_own_map, &fullgame::Timer::m_own_map >;
	template struct private_member_t< g_in_level, &fullgame::Timer::m_in_level >;
	template struct private_member_t< g_timer_map, &fullgame::Timer::m_map >;
	template struct private_member_t< g_paused_seconds, &fullgame::Timer::m_wakeup_paused_seconds >;
	template struct private_member_t< g_timer_state, &fullgame::Timer::m_state >;

	namespace {

		constexpr double tick_seconds{ 1.0 / 60.0 };

		// -- the speed alone --

		// a level played at one speed: each frame goes that many ticks on.
		struct played_t {
			float        m_interval{ default_interval_per_tick };
			std::int32_t m_frame_ticks{ 1 };
			std::int32_t m_frames{ 300 };
		};

		std::uint32_t departures( const played_t& played, double frame_seconds ) {
			demos::SpeedMeter        meter;
			demos::speed_departure_t departure{ };
			meter.start( 0 );

			for( std::int32_t frame = 0; frame < played.m_frames; ++frame )
				meter.play( frame * played.m_frame_ticks, frame_seconds, played.m_interval, departure );

			return meter.departures( );
		}

		std::uint32_t departures_at( double speed ) {
			return departures( { }, tick_seconds / speed );
		}

		// the limits are SourceAutoRecord's: 0.9 and 1.1 themselves are fine, anything past them isn't.
		bool test_speed_limits( ) {
			const bool inside  = departures_at( 1.0 ) + departures_at( 0.91 ) + departures_at( 1.09 ) == 0;
			const bool outside = departures_at( 0.89 ) == 1 && departures_at( 1.11 ) == 1 && departures_at( 0.5 ) == 1 &&
			                     departures_at( 2.0 ) == 1;

			// 9 or 11 ticks of 1/64 s in 5/32 s are 0.9 and 1.1 to the last bit.
			const played_t   slow{ 1.0f / 64.0f, 9 };
			const played_t   fast{ 1.0f / 64.0f, 11 };
			constexpr double frame{ 5.0 / 32.0 };
			const bool       on  = departures( slow, frame ) + departures( fast, frame ) == 0;
			const bool       off = departures( slow, frame + 0.000001 ) == 1 && departures( fast, frame - 0.000001 ) == 1;

			if( !( inside && outside && on && off ) )
				std::printf( "  inside=%d outside=%d on=%d off=%d\n", inside, outside, on, off );

			return inside && outside && on && off;
		}

		// a level's first 60 ticks and less than 30 after them say nothing, however slow they are.
		bool test_speed_opening( ) {
			const played_t warm_up{ default_interval_per_tick, 1, 60 };
			const played_t partial{ default_interval_per_tick, 1, 60 + 30 };
			const played_t whole{ default_interval_per_tick, 1, 60 + 31 };

			return departures( warm_up, 1.0 ) == 0 && departures( partial, 1.0 ) == 0 && departures( whole, 1.0 ) == 1;
		}

		// one long frame, which SourceAutoRecord finds or not by where its windows start, is found wherever it is.
		bool test_speed_hitch( ) {
			for( std::int32_t phase = 0; phase < 30; ++phase ) {
				demos::SpeedMeter        meter;
				demos::speed_departure_t departure{ };
				bool                     ended{ };
				meter.start( 0 );

				for( std::int32_t tick = 0; tick < 120 + phase; ++tick )
					ended |= meter.play( tick, tick_seconds, default_interval_per_tick, departure );

				// 160 ms, of which the engine counts 100.
				for( std::int32_t tick = 125 + phase; tick < 300; ++tick ) {
					const double seconds = tick == 125 + phase ? 0.16 : tick_seconds;
					ended |= meter.play( tick, seconds, default_interval_per_tick, departure );
				}

				const double lost = departure.m_worst.m_seconds - departure.m_worst.m_ticks * tick_seconds;

				if( !ended || meter.departures( ) != 1 || departure.m_worst.m_ticks != 30 || std::abs( lost - 0.06 ) > 0.0001 ) {
					std::printf( "  phase %d: %u departures, %d ticks\n", phase, meter.departures( ),
					             departure.m_worst.m_ticks );
					return false;
				}
			}

			return true;
		}

		// -- a demo --

		// a recording in a level that comes in after 60 ticks of play, on a clock of the test's own.
		class TimedRun : public stamp_rig_t {
		public:
			TimedRun( ) {
				start( );

				// the run's timer is in the only map it counts pauses on.
				m_timer.*g_own_map  = true;
				m_timer.*g_in_level = true;
				copy_text( m_timer.*g_timer_map, "sp_a1_wakeup" );

				copy_text( m_state.m_map, "sp_a1_wakeup" );
				m_state.m_server_visible      = true;
				m_seen.m_times_known          = true;
				m_seen.m_setup.m_cap_known    = true;
				m_seen.m_setup.m_cap          = 300.0f;
				m_seen.m_setup.m_limits_known = true;
				m_events.dispatch( map_loaded_event_t{ "sp_a1_wakeup" } );
			}

			void open( ) {
				m_recorder.m_takes = true;
				m_recorder.open( );
			}

			// a frame that took this long: the engine counts it within its limits, and the game goes on by ticks.
			void frame( double seconds, std::int32_t ticks ) {
				const float floor = m_seen.m_setup.m_floor ? 0.001f : 0.0f;
				m_seen.m_passed   = static_cast< float >( seconds );
				m_seen.m_counted  = std::clamp( m_seen.m_passed, floor, 0.1f );

				const bool stands = m_state.m_paused || m_state.m_loading;
				m_state.m_tick += stands ? 0 : ticks;
				m_recorder.m_tick = m_state.m_tick;

				g_stamp_clock += static_cast< std::int64_t >( seconds * 1000.0 );
				show_frame( );
				m_events.dispatch( frame_event_t{ ++m_frames, static_cast< float >( seconds ), &m_state } );
			}

			void play( std::int32_t ticks ) {
				for( std::int32_t tick = 0; tick < ticks; ++tick )
					frame( tick_seconds, 1 );
			}

			// a load, then the level's first 60 ticks and one more.
			void load( ) {
				m_state.m_loading = true;
				frame( 2.0, 0 );
				m_state.m_loading = false;
				play( 62 );
			}

			// paused frames: the server's idle ticks and the timer's credit go up by this in each.
			void pause( std::int32_t frames, double seconds, std::uint32_t idle, std::int32_t credited ) {
				m_state.m_paused = true;

				for( std::int32_t index = 0; index < frames; ++index ) {
					m_seen.m_pause_counts.m_idle_ticks += idle;
					m_seen.m_pause_counts.m_credited += credited;
					frame( seconds, 0 );
				}
			}

			void resume( double seconds ) {
				m_state.m_paused = false;
				frame( seconds, 0 );
			}

			void start_run( timer_kind_t timer ) {
				m_events.dispatch( timer_start_event_t{ timer, "sp_a1_wakeup", "fullgame:sp", m_state.m_tick } );
			}

			stamp::report_t close( bool continues ) {
				const std::string path = m_folder.file( "demo.dem" );
				stamp::report_t   report;

				m_recorder.close( path, continues );
				m_recorder.m_takes = false;
				flush( );
				m_valid = stamp::read_file( path, report ) && stamp::valid( report ) && m_valid;

				return report;
			}

			bool valid( ) const noexcept {
				return m_valid;
			}

			demos::stamp_frame_t m_seen{ };  // the frame that comes, as the demo sees it

		private:
			// gives each part of the client what it says of the frame.
			void show_frame( ) {
				const stamp::frame_setup_t& setup = m_seen.m_setup;

				// its time, and the engine's floor.
				m_uncap.*g_passed  = m_seen.m_times_known ? &m_seen.m_passed : nullptr;
				m_uncap.*g_counted = m_seen.m_times_known ? &m_seen.m_counted : nullptr;

				if( setup.m_floor )
					( m_uncap.*g_floor_patch ).remove( );
				else
					( m_uncap.*g_floor_patch ).install( m_floor.data( ), { 0x90, 0x90 }, { 0xeb, 0x00 } );

				// fps_max, and whether a load lifted it.
				m_fps_max.m_fValue      = setup.m_cap;
				m_load_uncap.*g_fps_max = setup.m_cap_known ? &m_fps_max : nullptr;

				if( setup.m_cap_lifted )
					( m_load_uncap.*g_lifted_cap ).lift( "300", 300.0f );
				else
					( m_load_uncap.*g_lifted_cap ).restore( 0.0f );

				m_client.client( ).game( ).rush( ).*g_fixed_step = setup.m_step;

				// a pause: the server's ticks, and what the run's timer counts.
				const double seconds = static_cast< double >( m_seen.m_pause_counts.m_credited ) * tick_seconds;

				m_client.game( ).m_idle_ticks = m_seen.m_pause_counts.m_idle_ticks;
				m_timer.*g_paused_seconds     = seconds;
				m_timer.*g_timer_state        = m_seen.m_pauses_count ? timer::timer_state_t::running : timer::timer_state_t::idle;

				m_client.get< pause::PauseScreen >( ).*g_pause_open = m_seen.m_pause_cause != nullptr;
			}

			fullgame::Timer& m_timer{ m_client.get< fullgame::Timer >( ) };
			FrametimeUncap&  m_uncap{ m_client.get< FrametimeUncap >( ) };
			LoadUncap&       m_load_uncap{ m_client.get< LoadUncap >( ) };

			sdk::ConVar                   m_fps_max{ fake_variable( "fps_max", 300.0f, 0 ) };
			std::array< std::uint8_t, 2 > m_floor{ 0x90, 0x90 };  // the code of the engine's floor

			std::uint64_t m_frames{ };
			bool          m_valid{ true };
		};

		texts_t values( const stamp::report_t& report, stamp::message_t type ) {
			texts_t found;

			for( const stamp::entry_t& entry : report.m_entries ) {
				if( entry.m_type == type )
					found.push_back( entry.m_value );
			}

			return found;
		}

		bool same( const char* what, const texts_t& found, const texts_t& expected ) {
			if( found == expected )
				return true;

			std::printf( "  %s:\n", what );

			for( const std::string& text : found )
				std::printf( "    %s\n", text.c_str( ) );

			return false;
		}

		// a slow stretch is in the demo with its ticks and its time. a pause, a load, a new map and a wall clock that is
		// set forward aren't.
		bool test_speed_in_a_demo( ) {
			TimedRun run;
			run.load( );
			run.open( );
			run.play( 40 );

			// 20 slow ticks between two pauses are no window, and two times 20 aren't one either.
			for( int part = 0; part < 2; ++part ) {
				run.pause( 10, 1.0, 60, 0 );
				run.resume( 1.0 );

				for( int tick = 0; tick < 20; ++tick )
					run.frame( 0.05, 1 );
			}

			run.pause( 10, 1.0, 60, 0 );
			run.resume( 1.0 );
			run.play( 40 );
			const stamp::report_t paused = run.close( true );

			// the next map, at half speed for a second, and an hour's jump of the wall clock.
			run.m_state.m_tick = 0;
			run.load( );
			run.open( );
			run.play( 40 );

			for( int tick = 0; tick < 60; ++tick )
				run.frame( 2.0 * tick_seconds, 1 );

			g_stamp_clock += 3600 * 1000;
			run.play( 60 );

			const stamp::report_t slow = run.close( false );

			return run.valid( ) && same( "paused", values( paused, stamp::message_speed ), { } ) &&
			       same( "paused, all", values( paused, stamp::message_measured_speed ),
			             { "0.5980, 119 ticks in 3316.667 ms after tick 63, 0 departures; a tick is 16.66667 ms, by the "
			               "server's ticks" } ) &&
			       same( "slow", values( slow, stamp::message_speed ),
			             { "0.5000, 30 ticks in 1000.000 ms after tick 102; all of it 0.6512, 112 ticks in 2866.667 ms "
			               "after tick 76; a tick is 16.66667 ms" } );
		}

		// what isn't measured says so.
		bool test_nothing_measured( ) {
			TimedRun run;
			run.open( );
			run.frame( 1.0, 0 );

			return same( "nothing", values( run.close( false ), stamp::message_measured_speed ),
			             { "nothing: no play after a level's first 60 ticks" } );
		}

		// -- clamped frames --

		bool test_clamped_frames( ) {
			TimedRun run;
			run.load( );
			run.open( );

			// with the engine's floor: 1 ms itself is left alone, and so is an ordinary frame.
			run.m_seen.m_setup.m_floor = true;

			for( const double seconds : { 0.0005, 0.001, 0.005, 0.25 } )
				run.frame( seconds, 0 );

			// without it only the ceiling is left.
			run.m_seen.m_setup.m_floor = false;

			for( const double seconds : { 0.0005, 0.3 } )
				run.frame( seconds, 0 );

			// a fixed step isn't a clamp: the engine has no other time for it.
			run.m_seen.m_setup.m_step = 0.5f;
			run.frame( tick_seconds, 30 );

			// a load's frames are no play, a pause's are told apart.
			run.m_state.m_loading = true;
			run.frame( 3.0, 0 );
			run.m_state.m_loading = false;
			run.pause( 1, 0.4, 24, 0 );

			const stamp::report_t report = run.close( false );

			return run.valid( ) &&
			       same( "clamped", values( report, stamp::message_clamped_frames ),
			             { "at tick 62, 0.5 ms counted as 1 ms (floor); at tick 62, 250 ms counted as 100 ms (ceiling); "
			               "at tick 62, 300 ms counted as 100 ms (ceiling)",
			               "at tick 92, 400 ms counted as 100 ms (ceiling) while paused" } ) &&
			       same( "setup", values( report, stamp::message_frame_setup ),
			             { "fps_max 300, 1 ms floor on, fixed step none, forced pacing none",
			               "fps_max 300, 1 ms floor off, fixed step none, forced pacing none",
			               "fps_max 300, 1 ms floor off, fixed step 500 ms, forced pacing none" } );
		}

		// every one of thousands is there, in order, in few messages.
		bool test_many_clamped( ) {
			TimedRun run;
			run.load( );
			run.open( );
			run.m_seen.m_setup.m_floor = true;

			for( int frame = 0; frame < 4000; ++frame )
				run.frame( 0.0005, frame % 33 == 0 ? 1 : 0 );

			const texts_t  messages = values( run.close( false ), stamp::message_clamped_frames );
			std::ptrdiff_t frames{ };

			for( const std::string& message : messages )
				frames += std::count( message.begin( ), message.end( ), ';' ) + 1;

			if( run.valid( ) && messages.size( ) == 25 && frames == 4000 )
				return true;

			std::printf( "  %zu messages, %d frames\n", messages.size( ), static_cast< int >( frames ) );

			return false;
		}

		// -- a load's end --

		// the first frame is counted under the load's lifted cap, the next one under the player's, also when they set
		// another during the load.
		bool test_load_end( ) {
			for( const float cap : { 90.0f, 999.0f } ) {
				TimedRun              run;
				stamp::frame_setup_t& setup = run.m_seen.m_setup;
				run.m_state.m_loading       = true;
				setup.m_cap                 = 0.0f;
				setup.m_cap_lifted          = true;
				setup.m_floor               = true;
				run.frame( 2.0, 0 );
				run.open( );
				run.frame( 0.0004, 0 );

				// the first frame that is played, and what the client does in it.
				run.m_state.m_loading = false;
				setup.m_floor         = false;
				run.frame( 0.002, 0 );
				setup.m_cap        = cap;
				setup.m_cap_lifted = false;
				run.play( 3 );

				const stamp::report_t report = run.close( false );
				const std::string     number = cap == 90.0f ? "90" : "999";

				const bool told = same( "first", values( report, stamp::message_first_frame ),
				                        { "at tick 0: 2 ms passed, 2 ms to the engine, counted as 2 ms; fps_max 0 lifted for a "
				                          "load, 1 ms floor on, fixed step none, forced pacing none" } ) &&
				                  same( "setup", values( report, stamp::message_frame_setup ),
				                        { "fps_max 0 lifted for a load, 1 ms floor off, fixed step none, forced pacing none",
				                          "fps_max " + number + ", 1 ms floor off, fixed step none, forced pacing none" } );

				if( !run.valid( ) || !told || !values( report, stamp::message_clamped_frames ).empty( ) )
					return false;
			}

			return true;
		}

		// without the engine's clamp the frames' times are unknown, not 0.
		bool test_times_unknown( ) {
			TimedRun run;
			run.m_seen = { };
			run.load( );
			run.open( );
			run.play( 1 );

			const stamp::report_t report = run.close( false );

			return same( "first", values( report, stamp::message_first_frame ),
			             { "at tick 1: 16.66667 ms passed, the engine's time unknown; fps_max unknown, 1 ms floor "
			               "unknown, fixed step none, forced pacing none" } );
		}

		// -- pauses --

		// as long by the clock, but with other server ticks: each says its own.
		bool test_pause_counts( ) {
			TimedRun run;
			run.load( );
			run.open( );
			run.start_run( timer_kind_t::fullgame );
			run.m_seen.m_pauses_count = true;
			run.m_seen.m_pause_cause  = "the pause menu";
			run.pause( 7, 0.25, 15, 15 );
			run.resume( 0.25 );
			run.play( 5 );

			// the timer's rules hold here, and it counted nothing.
			run.m_seen.m_pause_cause = nullptr;
			run.pause( 7, 0.25, 0, 0 );
			run.resume( 0.25 );

			const stamp::report_t report = run.close( false );

			return run.valid( ) &&
			       same( "pauses", values( report, stamp::message_pause ),
			             { "105 ticks paused, timed: 105 ticks counted", "105 ticks paused, untimed" } ) &&
			       same( "measured", values( report, stamp::message_pause_part ),
			             { "at tick 62: 1750.000 ms, 105 idle server ticks; fullgame timer counts pauses here, 105 ticks "
			               "credited; by the pause menu, single player",
			               "at tick 67: 1750.000 ms, 0 idle server ticks; fullgame timer counts pauses here, 0 ticks "
			               "credited; by an unknown cause, single player" } );
		}

		// a run that starts while the game is paused has a count of its own, and a chamber's attempt gets none of it.
		bool test_pause_clocks( ) {
			TimedRun run;
			run.load( );
			run.open( );
			run.m_seen.m_pause_counts.m_credited = 500;
			run.play( 1 );
			run.pause( 2, 0.5, 30, 0 );

			run.start_run( timer_kind_t::fullgame );
			run.start_run( timer_kind_t::challenge_mode );
			run.m_seen.m_pause_counts.m_credited = 0;
			run.m_seen.m_pauses_count            = true;
			run.pause( 2, 0.5, 30, 30 );
			run.resume( 0.5 );

			// a partner's side: its server isn't here.
			run.m_state.m_coop_role      = coop_role_t::guest;
			run.m_state.m_server_visible = false;
			run.m_seen.m_pauses_count    = false;
			run.pause( 1, 0.5, 0, 0 );
			run.resume( 0.5 );

			const stamp::report_t report = run.close( false );

			return run.valid( ) &&
			       same( "clocks", values( report, stamp::message_pause_part ),
			             { "at tick 63: 2000.000 ms, 120 idle server ticks; fullgame timer counts pauses here, 60 ticks "
			               "credited; the challenge timer stood still; by an unknown cause, single player",
			               "at tick 63: 500.000 ms, unknown idle server ticks; fullgame timer doesn't count pauses here, 0 "
			               "ticks credited; the challenge timer stood still; by an unknown cause, guest" } );
		}

		// a pause from before the recording, one that a file ends in, and one that the recording stops in.
		bool test_pause_over_files( ) {
			TimedRun run;
			run.m_state.m_coop_role = coop_role_t::host;
			run.load( );
			run.pause( 4, 0.5, 30, 0 );
			run.open( );
			run.pause( 2, 0.5, 30, 0 );

			const stamp::report_t first = run.close( true );
			run.open( );
			run.pause( 2, 0.5, 30, 0 );
			run.resume( 0.5 );
			run.play( 1 );
			run.pause( 3, 0.5, 30, 0 );

			const stamp::report_t second = run.close( false );

			// each file starts it, and has as many ticks as pauses.
			const texts_t timer  = values( second, stamp::message_timer );
			const bool    events = timer.size( ) == 3 && starts_with( timer[ 0 ], "pause " ) &&
			                    starts_with( timer[ 1 ], "resume " ) && starts_with( timer[ 2 ], "pause " );

			return run.valid( ) && events &&
			       same( "first", values( first, stamp::message_pause_part ),
			             { "at tick 62: 1000.000 ms, 60 idle server ticks; no fullgame run; by an unknown cause, host; it "
			               "was on before; it goes on" } ) &&
			       same( "second", values( second, stamp::message_pause_part ),
			             { "at tick 62: 1500.000 ms, 60 idle server ticks; no fullgame run; by an unknown cause, host; it "
			               "was on before",
			               "at tick 63: 1000.000 ms, 90 idle server ticks; no fullgame run; by an unknown cause, host; it "
			               "goes on" } ) &&
			       same( "second, ticks", values( second, stamp::message_pause ),
			             { "90 ticks paused, untimed", "60 ticks paused, untimed" } );
		}

		constexpr test_t tests[]{
		    { "timing speed limits", test_speed_limits },
		    { "timing speed opening", test_speed_opening },
		    { "timing speed hitch", test_speed_hitch },
		    { "timing speed in a demo", test_speed_in_a_demo },
		    { "timing nothing measured", test_nothing_measured },
		    { "timing clamped frames", test_clamped_frames },
		    { "timing many clamped", test_many_clamped },
		    { "timing load end", test_load_end },
		    { "timing times unknown", test_times_unknown },
		    { "timing pause counts", test_pause_counts },
		    { "timing pause clocks", test_pause_clocks },
		    { "timing pause over files", test_pause_over_files },
		};
	}

	const add_tests_t add{ tests };
}
