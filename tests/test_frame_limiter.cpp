#include "tests.h"
#include "address.h"
#include "config.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "latency/frame_limiter.h"
#include "fps/frametime_uncap.h"
#include "latency/no_focus_sleep.h"
#include "precise_wait.h"
#include "qpc.h"
#include "settings/feature_settings.h"
#include "signature_patch.h"
#include "fixes_test_support.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace p2sr::tests {
	namespace {
		bool test_frame_phase_carry( ) {
			constexpr float epsilon = 0.000001f;
			return std::abs( carry_frame_overshoot( 0.0021f, 0.0020f, true ) - 0.0001f ) < epsilon &&
			       carry_frame_overshoot( 0.0026f, 0.0020f, true ) == 0.0f &&
			       carry_frame_overshoot( 0.0021f, 0.0020f, false ) == 0.0f &&
			       carry_frame_overshoot( 0.0019f, 0.0020f, true ) == 0.0f;
		}

		// what ten seconds of the engine's loop came to.
		struct limiter_run_t {
			double m_real;
			double m_simulated;
			int    m_frames;
		};

		// the engine's frame loop with the limiter's carry, polled at uneven times.
		limiter_run_t run_frame_limiter( bool limiter, bool take_back ) {
			constexpr float target = 1.0f / 300.0f;
			float           accumulated{ }, carried{ };
			double          now{ }, simulated{ }, last_frame{ };
			int             frames{ };

			for( int poll = 0; poll < 2000000 && now < 10.0; ++poll ) {
				// polls 37 to 163 us apart, a fixed pseudo-random walk.
				const double step = ( 37 + ( poll * 7919 ) % 127 ) * 0.000001;
				now += step;
				accumulated += static_cast< float >( step );

				if( accumulated < target )
					continue;

				simulated += take_back ? host_frame_time( accumulated, carried ) : accumulated;
				accumulated = carry_frame_overshoot( accumulated, target, limiter );
				carried     = accumulated;
				last_frame  = now;
				++frames;
			}

			return limiter_run_t{ last_frame, simulated, frames };
		}

		// CEngine::Frame's accumulator and fps_max check (docs/re/fixes.md, frame_host_call). with the leftover
		// carried, frames keep fps_max's schedule; with it taken back out at the host call, the host simulates exactly
		// the real time.
		bool test_frame_limiter_game_time( ) {
			const limiter_run_t stock     = run_frame_limiter( false, true );
			const limiter_run_t limited   = run_frame_limiter( true, true );
			const limiter_run_t untouched = run_frame_limiter( true, false );

			// stock and fixed: game time is real time (float rounding only).
			if( !( std::abs( stock.m_simulated - stock.m_real ) < 0.001 ) ||
			    !( std::abs( limited.m_simulated - limited.m_real ) < 0.001 ) )
				return false;

			// the carry without the take-back runs ahead by the overshoot.
			if( !( untouched.m_simulated - untouched.m_real > 0.05 ) )
				return false;

			// the limiter gets the 300 fps the engine's own check misses.
			if( limited.m_frames <= stock.m_frames || std::abs( limited.m_frames - 3000 ) > 3 )
				return false;

			// the take-back never goes below zero.
			return host_frame_time( 0.004f, 0.0f ) == 0.004f && host_frame_time( 0.001f, 0.002f ) == 0.0f;
		}

		// what ten seconds with the limiter's wait came to.
		struct wait_run_t {
			double m_real;
			double m_simulated;
			int    m_frames;
			int    m_polls;
		};

		// the frame loop with the limiter waiting on the engine's fps_max check.
		wait_run_t run_waiting_limiter( bool precise, double pace ) {
			constexpr float target = 1.0f / 300.0f;
			float           accumulated{ }, carried{ };
			double          now{ }, last_poll{ }, simulated{ }, last_start{ };
			int             frames{ }, polls{ };
			while( polls < 2000000 && now < 10.0 ) {
				++polls;
				accumulated += static_cast< float >( now - last_poll );
				last_poll = now;

				const double due = frame_due( { now, accumulated, target, precise, last_start, pace } );
				if( due > 0.0 ) {
					now = due + ( polls % 21 ) * 0.000001;
					continue;
				}

				if( accumulated < target ) {
					// the engine's own spin.
					now += ( 37 + ( polls * 7919 ) % 127 ) * 0.000001;
					continue;
				}

				last_start = now;
				simulated += host_frame_time( accumulated, carried );
				accumulated = carry_frame_overshoot( accumulated, target, precise );
				carried     = accumulated;
				now += 0.0015;
				++frames;
			}

			return wait_run_t{ last_start, simulated, frames, polls };
		}

		// the engine above with the limiter's hook on its fps_max check, woken 0 to 20 us late, with work in and
		// between frames. the rate is fps_max, or the pacing interval when that is longer than the cap; either way the
		// host simulates exactly the real time.
		bool test_frame_wait_game_time( ) {
			const wait_run_t limited = run_waiting_limiter( true, 0.0 );
			const wait_run_t paced   = run_waiting_limiter( true, 0.005 );
			const wait_run_t alone   = run_waiting_limiter( false, 0.005 );
			const wait_run_t stock   = run_waiting_limiter( false, 0.0 );

			// the precise wait needs about two calls a frame, the engine's spin dozens.
			if( !( std::abs( limited.m_simulated - limited.m_real ) < 0.001 ) ||
			    std::abs( limited.m_frames - 3000 ) > 3 || limited.m_polls >= limited.m_frames * 3 )
				return false;

			// a pacing interval longer than the cap sets the rate, 200 fps.
			if( !( std::abs( paced.m_simulated - paced.m_real ) < 0.001 ) || std::abs( paced.m_frames - 2000 ) > 30 )
				return false;

			// with the precise wait off, pacing still does.
			if( !( std::abs( alone.m_simulated - alone.m_real ) < 0.001 ) || std::abs( alone.m_frames - 2000 ) > 30 )
				return false;

			// neither: the engine spins as it always did.
			return std::abs( stock.m_simulated - stock.m_real ) < 0.001 && stock.m_polls > stock.m_frames * 10;
		}

		// what a minute with the fps cap switched halfway came to.
		struct carry_run_t {
			double m_drift;     // game time less real time, s
			float  m_shortest;  // the shortest frame time a carried frame passed
			float  m_switched;  // the first frame time after the switch
			float  m_pending;   // the carry that frame started with
			int    m_frames;
		};

		carry_run_t run_carry( float first, float second, int late_us, bool hold ) {
			float       target = first, accumulated{ }, carried{ };
			double      now{ }, last_poll{ }, simulated{ }, last_start{ };
			int         frames{ }, polls{ };
			bool        switched{ }, recorded{ };
			carry_run_t result{ 0.0, 1.0f, 0.0f, 0.0f, 0 };
			while( polls < 4000000 && now < 60.0 ) {
				++polls;
				accumulated += static_cast< float >( now - last_poll );
				last_poll = now;

				const double due = frame_due( { now, accumulated, target, true, 0.0, 0.0, hold ? carried : 0.0f } );
				if( due > 0.0 ) {
					now = due + ( ( polls * 7919 ) % ( late_us + 1 ) ) * 0.000001;
					continue;
				}

				if( accumulated < target ) {
					now += 0.000005;
					continue;
				}

				const float fresh = host_frame_time( accumulated, carried );

				if( carried > 0.0f )
					result.m_shortest = std::min( result.m_shortest, fresh );

				if( switched && !recorded ) {
					recorded          = true;
					result.m_switched = fresh;
					result.m_pending  = carried;
				}

				simulated += std::max( static_cast< double >( fresh ), 0.001 );
				last_start  = now;
				accumulated = carry_frame_overshoot( accumulated, target, true );
				carried     = accumulated;
				now += 0.0003;
				++frames;

				if( now >= 30.0 && !switched ) {
					switched = true;
					target   = second;
				}
			}

			result.m_drift  = simulated - last_start;
			result.m_frames = frames;

			return result;
		}

		// a carried frame waits for the engine's minimum of new time: the host counts a frame under 1 ms as 1 ms
		// (frametime_uncap off), and fps_max changes mid-run. without the hold game time runs ahead.
		bool test_frame_carry_minimum( ) {
			// the engine's minimum (1000 fps), 999, 901 and 900 fps, woken up to
			// 20 us late, then up to 105 us late (just under 10% at 901).
			for( const float fps : { 1000.0f, 999.0f, 901.0f, 900.0f } ) {
				for( const int late : { 20, 105 } ) {
					const float       target = 1.0f / fps;
					const carry_run_t fixed  = run_carry( target, target, late, true );

					const double frames = 60.0 * static_cast< double >( fps );

					if( !( std::abs( fixed.m_drift ) < 0.001 ) || fixed.m_shortest < min_fresh_time( target ) ||
					    fixed.m_frames < 0.9 * frames || fixed.m_frames > frames + 1.0 )
						return false;
				}
			}

			// without the hold: at 999 fps a 20 us late wake leaves a carry that the next frame starts on, and game
			// time gains about 0.2 s a minute.
			const carry_run_t before = run_carry( 1.0f / 999.0f, 1.0f / 999.0f, 20, false );

			if( !( before.m_drift > 0.01 ) || !( before.m_shortest < engine_min_frame_time ) )
				return false;

			// 300 to 999 fps with a carry of up to 0.2 ms pending at the switch.
			const carry_run_t switch_fixed  = run_carry( 1.0f / 300.0f, 1.0f / 999.0f, 200, true );
			const carry_run_t switch_before = run_carry( 1.0f / 300.0f, 1.0f / 999.0f, 200, false );

			if( !( std::abs( switch_fixed.m_drift ) < 0.001 ) || switch_fixed.m_shortest < engine_min_frame_time ||
			    !( switch_fixed.m_pending > 0.0001f ) || switch_fixed.m_switched < engine_min_frame_time ||
			    !( switch_before.m_switched < engine_min_frame_time ) )
				return false;

			// the minimum is the engine's, or the whole frame when that is shorter.
			return min_fresh_time( 0.0005f ) == 0.0005f && min_fresh_time( 0.004f ) == engine_min_frame_time &&
			       min_fresh_time( 0.0f ) == engine_min_frame_time &&
			       min_fresh_time( std::nanf( "" ) ) == engine_min_frame_time;
		}

		// the outer loop's time the wait leaves before a frame: it falls to a shorter gap fast, rises to a longer one
		// slowly, never past 2 ms, and ignores what isn't a time.
		bool test_call_gap( ) {
			// it starts at its default.
			call_gap_t gap;
			const bool start = gap.value( ) == call_gap_t::initial;

			// one short gap pulls it down at once, one long gap barely up.
			gap.observe( 0.0001 );
			const bool fell = std::abs( gap.value( ) - 0.0004 ) < 0.000001;
			gap.observe( 0.0013 );
			const bool slow = gap.value( ) < 0.00045;

			// many of them do raise it.
			for( int index = 0; index < 600; ++index )
				gap.observe( 0.0008 );

			const bool rose = std::abs( gap.value( ) - 0.0008 ) < 0.00001;

			// what isn't a time changes nothing.
			gap.observe( std::nan( "" ) );
			gap.observe( -1.0 );
			const bool ignored = std::abs( gap.value( ) - 0.0008 ) < 0.00001;

			// and it never passes its maximum.
			for( int index = 0; index < 600; ++index )
				gap.observe( 1.0 );

			return start && fell && slow && rose && ignored && gap.value( ) <= call_gap_t::maximum;
		}

		bool test_frame_due( ) {
			constexpr double epsilon = 1e-6;

			// the frame is due when the rest of its interval has passed, at once when it already has.
			if( !( std::abs( frame_due( { 10.0, 0.001f, 0.004f, true, 0.0, 0.0 } ) - 10.003 ) < epsilon ) ||
			    frame_due( { 10.0, 0.004f, 0.004f, true, 0.0, 0.0 } ) != 0.0 ||
			    frame_due( { 10.0, 0.005f, 0.004f, true, 0.0, 0.0 } ) != 0.0 )
				return false;

			// pacing counts from the last start and only ever makes it later.
			if( !( std::abs( frame_due( { 10.0, 0.001f, 0.004f, true, 9.999, 0.006 } ) - 10.005 ) < epsilon ) ||
			    !( std::abs( frame_due( { 10.0, 0.001f, 0.004f, true, 9.999, 0.002 } ) - 10.003 ) < epsilon ) ||
			    !( std::abs( frame_due( { 10.0, 0.005f, 0.004f, false, 9.999, 0.006 } ) - 10.005 ) < epsilon ) )
				return false;

			// nothing to wait for: no precise wait and no pacing, no cap, no time.
			if( frame_due( { 10.0, 0.001f, 0.004f, false, 9.999, 0.0 } ) != 0.0 ||
			    frame_due( { 10.0, 0.001f, 0.0f, true, 0.0, 0.0 } ) != 0.0 ||
			    !( frame_due( { 10.0, 0.001f, 0.004f, true, 0.0, 0.006 } ) - 10.003 < epsilon ) ||
			    frame_due( { std::nan( "" ), 0.001f, 0.004f, true, 0.0, 0.0 } ) != 0.0 )
				return false;

			// a carry of 20 us at 999 fps: the interval is reached, the new time isn't, with the limiter on or just
			// off.
			const double carried_on  = frame_due( { 10.0, 0.001001f, 0.001001f, true, 0.0, 0.0, 0.00002f } );
			const double carried_off = frame_due( { 10.0, 0.001001f, 0.001001f, false, 0.0, 0.0, 0.00002f } );

			if( !( std::abs( carried_on - 10.000019 ) < epsilon ) ||
			    !( std::abs( carried_off - 10.000019 ) < epsilon ) )
				return false;

			// enough new time, or no carry: the frame runs.
			if( frame_due( { 10.0, 0.00103f, 0.001001f, true, 0.0, 0.0, 0.00002f } ) != 0.0 ||
			    frame_due( { 10.0, 0.001001f, 0.001001f, true, 0.0, 0.0, 0.0f } ) != 0.0 )
				return false;

			// above 1000 fps the interval is the minimum.
			return std::abs( frame_due( { 10.0, 0.0005f, 0.0005f, true, 0.0, 0.0, 0.0001f } ) - 10.0001 ) < epsilon;
		}

		// the spin margin follows a late wake-up at once and decays slowly.
		bool test_spin_margin( ) {
			using std::chrono_literals::operator""us;

			// a very late wake-up raises it to the maximum at once.
			os::spin_margin_t margin;
			const bool        initial = margin.m_value == os::spin_margin_t::initial;
			margin.observe( 1800us );
			const bool rose = margin.m_value == os::spin_margin_t::maximum;

			// punctual ones bring it down, slowly, never below the minimum.
			for( int wake = 0; wake < 2000; ++wake )
				margin.observe( 20us );

			const auto settled = margin.m_value;
			margin.observe( 0us );

			return initial && rose && settled < 120us && settled >= os::spin_margin_t::minimum &&
			       margin.m_value <= settled;
		}

		bool test_qpc( ) {
			const auto      ticks = Qpc::ticks( 2.5 );
			const Stopwatch disabled{ false };
			const auto      first = Qpc::now( );

			return std::abs( Qpc::milliseconds( ticks ) - 2.5 ) < 0.001 && disabled.elapsed( ) == 0 &&
			       Qpc::frequency( ) > 0 && Qpc::now( ) >= first;
		}

		// what the focus sleep row told the client.
		struct focus_client_t {
			int value{ -1 };
		};

		// keeps the focus sleep row's value.
		void apply_focus_sleep( void* context, feature_t which, int value, bool ) {
			if( which == feature_t::no_focus_sleep )
				static_cast< focus_client_t* >( context )->value = value;
		}

		// off at first, listed under Fixes, and each switch reaches the client.
		bool focus_sleep_switches( Config& config, settings::FeatureSettings& rows, const focus_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_no_focus_sleep" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && std::strcmp( info->m_section, "Fixes" ) == 0 &&
			       std::strcmp( info->m_label, "Full speed in the background" ) == 0 && !config.toggle( setting ) &&
			       client.value == 0 ) )
				return false;

			// allowed in runs: no note under the row.
			char note[ 128 ]{ };
			if( settings::FeatureSettings::row_state( &rows, setting, note, sizeof( note ) ) || note[ 0 ] != '\0' )
				return false;

			// the setting, then the client.
			return config.set_toggle( setting, false ) && client.value == 0 && config.set_toggle( setting, true ) &&
			       client.value == 1;
		}

		// the settings row, against a client of its own.
		bool focus_sleep_row_switches( ) {
			focus_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_focus_sleep );

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && focus_sleep_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// CInputSystem::SleepUntilInput (docs/re/fixes.md), the wait it passes on, and the row "Full speed in
		// the background": off by default, allowed in runs, a fix outside the performance group.
		bool test_no_focus_sleep( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// the interface and slot of the game's wait.
			if( !game.input_system_interface ||
			    std::strcmp( game.input_system_interface, "InputSystemVersion001" ) != 0 ||
			    game.sleep_until_input_slot != 33 )
				return false;

			// the wait passed on: none while skipping, the caller's otherwise.
			if( no_focus_sleep_time( false, 5 ) != 5 || no_focus_sleep_time( false, 0 ) != 0 ||
			    no_focus_sleep_time( false, -1 ) != -1 || no_focus_sleep_time( true, 5 ) != 0 ||
			    no_focus_sleep_time( true, -1 ) != 0 )
				return false;

			// nothing to hook outside the game: install refuses and changes nothing.
			NoFocusSleep fix;

			if( fix.install( portal2_modules_t{ } ) || fix.installed( ) || fix.skipped_count( ) != 0 )
				return false;

			// the row: off by default, a fix outside the performance group.
			const auto& row = feature_info( feature_t::no_focus_sleep );
			if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::client ||
			    !fixes_row( static_cast< std::size_t >( feature_t::no_focus_sleep ) ) ||
			    performance_row( static_cast< std::size_t >( feature_t::no_focus_sleep ) ) ||
			    !settings::FeatureSettings::listed( feature_t::no_focus_sleep ) )
				return false;

			return focus_sleep_row_switches( );
		}

		// movss host_frametime_unbounded; the ceiling; fld 0.001 (at
		// 0x1034a8e0) and the floor; fst host_frametime; fstp; call.
		constexpr std::uint8_t frametime_clamp[]{
		    0xf3, 0x0f, 0x11, 0x05, 0x9c, 0xb5, 0x68, 0x10, 0xdb, 0xf1, 0x76, 0x04, 0xdd, 0xd8, 0xeb, 0x02, 0xdd, 0xd9,
		    0xdd, 0x05, 0xe0, 0xa8, 0x34, 0x10, 0xd9, 0xc9, 0xdb, 0xf1, 0x76, 0x04, 0xdd, 0xd9, 0xeb, 0x02, 0xdd, 0xd8,
		    0xd9, 0x15, 0x98, 0xb5, 0x68, 0x10, 0xd9, 0x1d, 0xa4, 0xb5, 0x68, 0x10, 0xe8, 0xea, 0x8f, 0xf0, 0xff };

		// the Linux clamp: movss the 2.0 ceiling; movss host_frametime_unbounded; the ceiling; comisd 0.001 and ja;
		// movss the float 0.001 (the floor); movss host_frametime; jmp.
		constexpr std::uint8_t linux_frametime_clamp[]{
		    0xf3, 0x0f, 0x10, 0x0d, 0x48, 0xff, 0x73, 0x00, 0xf3, 0x0f, 0x11, 0x05, 0x10, 0x3c, 0xbb, 0x00,
		    0x0f, 0x2f, 0xc8, 0x0f, 0x86, 0x66, 0x03, 0x00, 0x00, 0x66, 0x0f, 0xef, 0xc9, 0xf3, 0x0f, 0x5a,
		    0xc8, 0x66, 0x0f, 0x2f, 0x0d, 0x80, 0x3e, 0x73, 0x00, 0x77, 0x08, 0xf3, 0x0f, 0x10, 0x05, 0xc8,
		    0x3e, 0x73, 0x00, 0xf3, 0x0f, 0x11, 0x05, 0x14, 0x3c, 0xbb, 0x00, 0xe9, 0xb4, 0x00, 0x00, 0x00 };

		// the shared patch helper at an offset: inside, past the end, on a wildcard.
		bool offset_patch_holds( ) {
			std::vector< std::uint8_t > original, patched;

			if( !signature_patch( "55 8B EC 90", 2, "EB 00", original, patched ) ||
			    original != std::vector< std::uint8_t >{ 0xec, 0x90 } ||
			    patched != std::vector< std::uint8_t >{ 0xeb, 0x00 } ||
			    signature_patch( "55 8B EC", 2, "EB 00", original, patched ) ||
			    signature_patch( "55 8B EC", 4, "C3", original, patched ) ||
			    signature_patch( "55 ? EC", 1, "C3", original, patched ) || !original.empty( ) || !patched.empty( ) )
				return false;

			return true;
		}

		// nothing to patch outside the game: install refuses, frames change nothing.
		bool frametime_stays_out( ) {
			FrametimeUncap fix;
			fix.set_enabled( true );
			fix.frame( false );

			if( fix.install( portal2_modules_t{ } ) || fix.installed( ) || fix.uncapped( ) )
				return false;

			return true;
		}

		// the row: on, allowed, a fix outside the performance group, and listed.
		bool frametime_row_holds( ) {
			const auto& row = feature_info( feature_t::frametime_uncap );
			if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::client ||
			    !fixes_row( static_cast< std::size_t >( feature_t::frametime_uncap ) ) ||
			    performance_row( static_cast< std::size_t >( feature_t::frametime_uncap ) ) ||
			    !settings::FeatureSettings::listed( feature_t::frametime_uncap ) ||
			    default_features( )[ static_cast< std::size_t >( feature_t::frametime_uncap ) ] != 1 )
				return false;

			return true;
		}

		// the skip replaces movss's first two bytes with jmp short; it lands on movss host_frametime, past the floor.
		// the checked operand is the comparison's double 0.001 (at 0x733e80).
		bool linux_floor_skipped( const game::fixes_signatures_t& game, const std::size_t load ) {
			std::vector< std::uint8_t > original, patched;

			if( !signature_patch( game.frametime_floor, load, game.frametime_floor_skip, original, patched ) ||
			    original != std::vector< std::uint8_t >{ 0xf3, 0x0f } || patched.size( ) != 2 || patched[ 0 ] != 0xeb )
				return false;

			const std::size_t landing = load + 2 + patched[ 1 ];
			return landing + 3 < sizeof( linux_frametime_clamp ) && linux_frametime_clamp[ landing ] == 0xf3 &&
			       linux_frametime_clamp[ landing + 1 ] == 0x0f && linux_frametime_clamp[ landing + 2 ] == 0x11 &&
			       linux_frametime_clamp[ landing + 3 ] == 0x05 &&
			       Address( linux_frametime_clamp ).at< std::uint32_t >( landing + 4 ) == 0xbb3c14u &&
			       Address( linux_frametime_clamp ).at< std::uint32_t >( game.xref_frametime_floor ) == 0x733e80u &&
			       linux_frametime_clamp[ game.xref_frametime_floor - 1 ] == 0x0d &&
			       linux_frametime_clamp[ game.xref_frametime_floor - 2 ] == 0x2f;
		}

		// the skip replaces fld's first two bytes with jmp short; it lands on fst host_frametime, past the floor.
		bool windows_floor_skipped( const game::fixes_signatures_t& game, const std::size_t load ) {
			std::vector< std::uint8_t > original, patched;

			if( !matches_recorded( game.frametime_floor, frametime_clamp, sizeof( frametime_clamp ) ) ||
			    !signature_patch( game.frametime_floor, load, game.frametime_floor_skip, original, patched ) ||
			    original != std::vector< std::uint8_t >{ 0xdd, 0x05 } || patched.size( ) != 2 || patched[ 0 ] != 0xeb )
				return false;

			const std::size_t target = load + 2 + patched[ 1 ];
			return target + 1 < sizeof( frametime_clamp ) && frametime_clamp[ target ] == 0xd9 &&
			       frametime_clamp[ target + 1 ] == 0x15 &&
			       Address( frametime_clamp ).at< std::uint32_t >( game.xref_frametime_floor ) == 0x1034a8e0u &&
			       game.xref_frametime_floor == static_cast< std::ptrdiff_t >( load ) + 2;
		}

		// Host_AccumulateTime's clamp in both engines, the skip over its floor, when the floor is skipped, and the row.
		bool test_frametime_uncap( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// skipped only when wanted and not in a run.
			if( uncaps_frametime( false, false ) || !uncaps_frametime( true, false ) ||
			    uncaps_frametime( true, true ) || uncaps_frametime( false, true ) )
				return false;

			// the patch helper, then install outside the game, then the row.
			if( !offset_patch_holds( ) || !frametime_stays_out( ) || !frametime_row_holds( ) )
				return false;

			// the running OS's clamp, and the skip over its floor.
			const std::size_t load = game.frametime_floor_load;

			if( matches_recorded( game.frametime_floor, linux_frametime_clamp, sizeof( linux_frametime_clamp ) ) )
				return linux_floor_skipped( game, load );

			return windows_floor_skipped( game, load );
		}

		constexpr test_t tests[]{
		    { "fixes_phase", test_frame_phase_carry },
		    { "fixes_frame_limiter_game_time", test_frame_limiter_game_time },
		    { "fixes_frame_wait_game_time", test_frame_wait_game_time },
		    { "fixes_frame_due", test_frame_due },
		    { "fixes_frame_carry_minimum", test_frame_carry_minimum },
		    { "fixes_call_gap", test_call_gap },
		    { "fixes_spin_margin", test_spin_margin },
		    { "fixes_qpc", test_qpc },
		    { "fixes_no_focus_sleep", test_no_focus_sleep },
		    { "fixes_frametime_uncap", test_frametime_uncap },
		};
	}

	test_table_t frame_limiter_tests( ) noexcept {
		return make_table( tests );
	}
}
