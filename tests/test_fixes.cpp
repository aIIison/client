#include "test_support.h"
#include "tests.h"

#include "address.h"
#include "config.h"
#include "coop/coop_spawn.h"
#include "visuals/crosshair_scale.h"
#include "detour.h"
#include "dialogue_mute.h"
#include "latency/display_handover.h"
#include "engine_signatures.h"
#include "stability/entity_serials.h"
#include "feature_table.h"
#include "fixes.h"
#include "fixes_signatures.h"
#include "fps/flashlight_buckets.h"
#include "latency/frame_limiter.h"
#include "fps/frame_target.h"
#include "fps/frametime_uncap.h"
#include "fps/heavy_entities.h"
#include "visuals/help_text.h"
#include "coop/hide_sar_chat.h"
#include "visuals/hold_fov.h"
#include "json.h"
#include "latency/latency_pacer.h"
#include "latency_vendor.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"
#include "x86.h"
#include "loading/load_screen_delays.h"
#include "loading/load_trace.h"
#include "loading/load_uncap.h"
#include "latency/no_focus_sleep.h"
#include "material_buckets.h"
#include "fps/occlusion_skip.h"
#include "pattern.h"
#include "platform_signatures.h"
#include "stability/plugin_block.h"
#include "precise_wait.h"
#include "fps/projected_frustum.h"
#include "qpc.h"
#include "raw_mouse.h"
#include "settings/feature_settings.h"
#include "settings/settings_model.h"
#include "fps/shadow_depth_reuse.h"
#include "signature_patch.h"
#include "visuals/splitscreen_fullscreen.h"
#include "stability/steam_logon.h"
#include "visuals/stock_cm_timer.h"
#include "stability/ugc_download_guard.h"
#include "visuals/viewmodel_restore.h"
#include "visuals/viewmodel_shadow.h"
#include "visuals/viewmodel_sway.h"
#include "fps/xinput_throttle.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

// ported from p2boost: every fix's pure algorithms (run everywhere) and each OS's signatures against bytes recorded
// from the game's builds (docs/re/fixes.md). a null signature is unavailable here, so only filled ones are checked.
namespace p2sr::tests {
	namespace {

		bool test_frame_target( ) {
			// the display wins; fps_max only stands in when it is unknown.
			const auto display  = frame_target( 120.0, 300.0 );
			const auto fps_max  = frame_target( 0.0, 300.0 );
			const auto fallback = frame_target( 0.0, 0.0 );

			// each names where its rate came from.
			if( display.m_fps != 120.0 || std::strcmp( display.m_source, "display" ) != 0 )
				return false;

			if( fps_max.m_fps != 300.0 || std::strcmp( fps_max.m_source, "fps_max" ) != 0 ||
			    fallback.m_fps != fallback_refresh_rate )
				return false;

			// 120 Hz: 8.33 ms frames, a dropped frame is 16.7 ms or longer.
			const double frame = display.frame_ms( );

			if( !( std::abs( display.dropped_ms( ) - 2.0 * frame ) < 1e-9 ) )
				return false;

			// a frame is graded by its time and by the frames dropped.
			if( grade_frames( frame * 0.2, 0, display ) != frame_grade_t::good ||
			    grade_frames( frame * 1.05, 0, display ) != frame_grade_t::good ||
			    grade_frames( frame * 1.2, 0, display ) != frame_grade_t::warning ||
			    grade_frames( frame, 1, display ) != frame_grade_t::warning ||
			    grade_frames( frame, 3, display ) != frame_grade_t::bad ||
			    grade_frames( frame * 1.5, 0, display ) != frame_grade_t::bad )
				return false;

			// the graph draws longer frames with heavier characters.
			return graph_character( frame * 0.2, display ) == '.' && graph_character( frame * 0.3, display ) == '-' &&
			       graph_character( frame * 0.6, display ) == '=' && graph_character( frame, display ) == '^' &&
			       graph_character( frame * 2.0, display ) == '!';
		}

		bool test_frame_phase_carry( ) {
			constexpr float epsilon = 0.000001f;
			return std::abs( carry_frame_overshoot( 0.0021f, 0.0020f, true ) - 0.0001f ) < epsilon &&
			       carry_frame_overshoot( 0.0026f, 0.0020f, true ) == 0.0f &&
			       carry_frame_overshoot( 0.0021f, 0.0020f, false ) == 0.0f &&
			       carry_frame_overshoot( 0.0019f, 0.0020f, true ) == 0.0f;
		}

		// vgui_shadow_skip acts only in the co-op hub.
		bool test_vgui_shadow_skip_maps( ) {
			return vgui_shadow_skip_map( "mp_coop_lobby_3" ) && vgui_shadow_skip_map( "mp_coop_lobby_2" ) &&
			       !vgui_shadow_skip_map( "sp_a1_intro3" ) && !vgui_shadow_skip_map( "mp_coop_doors" ) &&
			       !vgui_shadow_skip_map( "" ) && !vgui_shadow_skip_map( nullptr );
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

				const double due = frame_due( now, accumulated, target, precise, last_start, pace );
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

				const double due = frame_due( now, accumulated, target, true, 0.0, 0.0, hold ? carried : 0.0f );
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
			if( !( std::abs( frame_due( 10.0, 0.001f, 0.004f, true, 0.0, 0.0 ) - 10.003 ) < epsilon ) ||
			    frame_due( 10.0, 0.004f, 0.004f, true, 0.0, 0.0 ) != 0.0 ||
			    frame_due( 10.0, 0.005f, 0.004f, true, 0.0, 0.0 ) != 0.0 )
				return false;

			// pacing counts from the last start and only ever makes it later.
			if( !( std::abs( frame_due( 10.0, 0.001f, 0.004f, true, 9.999, 0.006 ) - 10.005 ) < epsilon ) ||
			    !( std::abs( frame_due( 10.0, 0.001f, 0.004f, true, 9.999, 0.002 ) - 10.003 ) < epsilon ) ||
			    !( std::abs( frame_due( 10.0, 0.005f, 0.004f, false, 9.999, 0.006 ) - 10.005 ) < epsilon ) )
				return false;

			// nothing to wait for: no precise wait and no pacing, no cap, no time.
			if( frame_due( 10.0, 0.001f, 0.004f, false, 9.999, 0.0 ) != 0.0 ||
			    frame_due( 10.0, 0.001f, 0.0f, true, 0.0, 0.0 ) != 0.0 ||
			    !( frame_due( 10.0, 0.001f, 0.004f, true, 0.0, 0.006 ) - 10.003 < epsilon ) ||
			    frame_due( std::nan( "" ), 0.001f, 0.004f, true, 0.0, 0.0 ) != 0.0 )
				return false;

			// a carry of 20 us at 999 fps: the interval is reached, the new time isn't, with the limiter on or just
			// off.
			const double carried_on  = frame_due( 10.0, 0.001001f, 0.001001f, true, 0.0, 0.0, 0.00002f );
			const double carried_off = frame_due( 10.0, 0.001001f, 0.001001f, false, 0.0, 0.0, 0.00002f );

			if( !( std::abs( carried_on - 10.000019 ) < epsilon ) ||
			    !( std::abs( carried_off - 10.000019 ) < epsilon ) )
				return false;

			// enough new time, or no carry: the frame runs.
			if( frame_due( 10.0, 0.00103f, 0.001001f, true, 0.0, 0.0, 0.00002f ) != 0.0 ||
			    frame_due( 10.0, 0.001001f, 0.001001f, true, 0.0, 0.0, 0.0f ) != 0.0 )
				return false;

			// above 1000 fps the interval is the minimum.
			return std::abs( frame_due( 10.0, 0.0005f, 0.0005f, true, 0.0, 0.0, 0.0001f ) - 10.0001 ) < epsilon;
		}

		// Low latency's pacing: held Presents pace frames at their rate plus a share of the backlog; a game that isn't
		// held back, or one slow Present, is never paced; without holds the pacing gives way; a long gap starts over.
		bool test_latency_pacer( ) {
			// Presents that return at once are never paced.
			LatencyPacer free;

			for( int frame = 0; frame < 500; ++frame )
				free.present( 0.00005 + ( frame % 7 ) * 0.00001, 0.001 );

			const bool never_paced = free.interval( ) == 0.0;

			// nor is one slow one among them.
			LatencyPacer spike;

			for( int frame = 0; frame < 100; ++frame )
				spike.present( frame == 50 ? 0.003 : 0.00005, 0.001 );

			const bool spike_ignored = spike.interval( ) == 0.0;

			// vsync at 240 Hz from the first frame: every Present held about 3 ms.
			LatencyPacer held;

			for( int frame = 0; frame < 50; ++frame )
				held.present( 0.003, 1.0 / 240.0 );

			const double paced  = held.interval( );
			const bool   pacing = std::abs( paced - ( 1.0 / 240.0 + ( 0.003 - LatencyPacer::cost_limit ) /
                                                                      LatencyPacer::drain_frames ) ) < 0.0001;

			// when the holds stop, the pacing eases off.
			for( int frame = 0; frame < 30; ++frame )
				held.present( 0.00005, paced );

			const bool released = held.interval( ) < paced * 0.75 && held.interval( ) > 0.0;

			// and in the end is gone.
			for( int frame = 0; frame < 2000; ++frame )
				held.present( 0.00005, 0.001 );

			const bool gone = held.interval( ) == 0.0;

			// a long gap forgets the pacing.
			LatencyPacer stale;

			for( int frame = 0; frame < 10; ++frame )
				stale.present( 0.003, 1.0 / 240.0 );

			const bool before = stale.interval( ) > 0.0;
			stale.present( 0.00005, 1.0 );

			return never_paced && spike_ignored && pacing && released && gone && before && stale.interval( ) == 0.0 &&
			       stale.present_interval( ) == 0.0;
		}

		// the path chosen for a device with these abilities.
		latency_choice_t choose_path( std::uint32_t vendor, bool low_latency2, bool present_id, bool timeline,
		                              bool anti_lag ) {
			latency_device_t device{ };
			device.m_vendor       = vendor;
			device.m_low_latency2 = low_latency2;
			device.m_present_id   = present_id;
			device.m_timeline     = timeline;
			device.m_anti_lag     = anti_lag;

			return choose_latency_path( device );
		}

		// Low latency's path per GPU: Reflex or Anti-Lag 2 where the vendor's driver has what it needs, and the
		// client's pacing, with the vendor's reason, for everything else and every Intel GPU.
		bool test_latency_path_choice( ) {
			// the client paces, and the reason names what is missing.
			const auto client_because = []( const latency_choice_t& choice, const char* word ) {
				return choice.m_path == latency_path_t::client && std::strstr( choice.m_why, word ) != nullptr;
			};

			// each vendor, with and without what its path needs.
			const bool reflex = choose_path( vendor_nvidia, true, true, true, false ).m_path ==
			                        latency_path_t::reflex &&
			                    choose_path( vendor_nvidia, true, true, true, false ).m_why[ 0 ] == '\0';
			const bool old_nvidia = client_because( choose_path( vendor_nvidia, false, true, true, false ),
			                                        "VK_NV_low_latency2" );
			const bool no_ids = client_because( choose_path( vendor_nvidia, true, false, true, false ), "present_id" );
			const bool no_timeline = client_because( choose_path( vendor_nvidia, true, true, false, false ),
			                                         "timeline" );
			const bool anti_lag    = choose_path( vendor_amd, false, false, true, true ).m_path ==
			                      latency_path_t::anti_lag;
			const bool old_amd = client_because( choose_path( vendor_amd, false, false, true, false ),
			                                     "VK_AMD_anti_lag" );
			const bool intel   = client_because( choose_path( vendor_intel, false, false, true, false ), "Intel" );
			const bool other   = client_because( choose_path( 0x5143, false, false, true, false ),
			                                     "no Vulkan low-latency" );

			// the paths as they are shown.
			const bool names = std::strcmp( latency_path_name( latency_path_t::reflex ), "Reflex" ) == 0 &&
			                   std::strcmp( latency_path_name( latency_path_t::anti_lag ), "Anti-Lag 2" ) == 0 &&
			                   std::strcmp( latency_path_name( latency_path_t::client ), "client pacing" ) == 0;

			return reflex && old_nvidia && no_ids && no_timeline && anti_lag && old_amd && intel && other && names;
		}

		// a Present's id is its frame's, spaced apart, and always above the
		// last one: Presents without a frame take the ids between.
		bool test_latency_present_ids( ) {
			return next_present_id( 0, 1 ) == frame_id_stride &&
			       next_present_id( frame_id_stride, 0 ) == frame_id_stride + 1 &&
			       next_present_id( frame_id_stride + 1, 2 ) == 2 * frame_id_stride &&
			       next_present_id( 5000, 3 ) == 5001 && next_present_id( 0, 0 ) == 1;
		}

		// the frames' Presents: the render thread's Present shows the
		// oldest frame that ended, the game thread's the frame running, once;
		// a frame that never got a Present expires.
		bool test_latency_frames( ) {
			// the render thread takes the oldest ended frame, once.
			constexpr std::int64_t ms = 1'000'000;
			LatencyFrames          frames;
			const std::uint64_t    first = frames.begin( );
			frames.end( 0 );
			const std::uint64_t second = frames.begin( );
			const bool          queued = first == 1 && second == 2 && frames.present( false, 1 * ms ) == 1 &&
			                    frames.present( false, 1 * ms ) == 0;

			// the game thread takes the running frame's, once, and it isn't shown again.
			const bool own = frames.present( true, 2 * ms ) == 2 && frames.present( true, 2 * ms ) == 0;
			frames.end( 3 * ms );
			const bool not_twice = frames.present( false, 3 * ms ) == 0 && frames.running( ) == 0 &&
			                       frames.next( ) == 3;

			// frame 3 never gets a Present; frame 4's still pairs.
			frames.begin( );
			frames.end( 10 * ms );
			frames.begin( );
			frames.end( 10 * ms + LatencyFrames::stale_ns );
			const bool healed = frames.present( false, 20 * ms + LatencyFrames::stale_ns ) == 4;

			return queued && own && not_twice && healed;
		}

		// the next frames taken are `which` and its trace; 0 is none.
		bool took( PresentHandoff& handoff, std::uint64_t which ) {
			const handed_frames_t frames = handoff.take( );
			return frames.m_frame == which && frames.m_traced == ( which ? which + 100 : 0 );
		}

		// DXVK shows the D3D9 Presents in order; a swapchain made inside one
		// drops the older ones, which were shown or never will be.
		bool test_present_handoff( ) {
			PresentHandoff handoff;

			// the frames are handed over and come back in order.
			const auto frame = [ & ]( std::uint64_t which ) {
				return handoff.hand( { which, static_cast< std::uint32_t >( which + 100 ) } );
			};

			const bool sequences = handoff.next_sequence( ) == 1 && frame( 5 ) == 1 && frame( 6 ) == 2;
			const bool in_order  = took( handoff, 5 ) && took( handoff, 6 ) && took( handoff, 0 );

			// a remade swapchain drops the older ones.
			frame( 7 );
			const std::uint64_t remade = frame( 8 );
			handoff.resync( remade );
			const bool resynced = took( handoff, 8 ) && took( handoff, 0 );

			// a resync past the last one drops everything.
			frame( 9 );
			handoff.resync( handoff.next_sequence( ) );

			return sequences && in_order && resynced && took( handoff, 0 );
		}

		// the layer's manifest names the layer and the core's own library,
		// with the path escaped as JSON.
		bool test_vulkan_layer_manifest( ) {
			const std::string library  = "C:\\Games\\P2SR \"Client\"\\p2sr_core.dll";
			const std::string manifest = boot::vulkan_layer_manifest( library );
			json::value_t     parsed;

			if( !json::parse( manifest.data( ), manifest.size( ), parsed ) )
				return false;

			const json::value_t* layer = json::member( parsed, "layer" );
			return layer && json::text( *layer, "library_path" ) == library &&
			       json::text( *layer, "name" ) == VulkanLayer::layer_name &&
			       json::text( *layer, "type" ) == "GLOBAL" && !json::text( parsed, "file_format_version" ).empty( );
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

		bool test_projected_frustum_views( ) {
			// a camera frustum touches itself.
			sdk::CViewSetup view{ };
			view.zNear           = 1.0f;
			view.zFar            = 10.0f;
			view.fov             = 90.0f;
			view.m_flAspectRatio = 1.0f;
			const frustum::camera_view_t camera_view{ view.origin, view.angles, view.zNear,
			                                          view.zFar,   view.fov,    view.m_flAspectRatio };

			frustum::frustum_t camera{ };
			if( !frustum::camera_frustum( camera_view, camera ) || !frustum::frusta_intersect( camera, camera ) )
				return false;

			// translating the same finite volume far away must produce a separating axis.
			frustum::frustum_t distant = camera;
			for( vec3_t& corner : distant )
				corner = corner + vec3_t{ 1000.0f, 0.0f, 0.0f };

			if( frustum::frusta_intersect( camera, distant ) )
				return false;

			// the camera looks down +x: a box ahead is inside, one behind or far to
			// the side is not.
			const auto box = []( float x0, float y0, float x1, float y1 ) {
				return frustum::box( { x0, y0, -1.0f }, { x1, y1, 1.0f } );
			};

			return frustum::frusta_intersect( camera, box( 4.0f, -1.0f, 6.0f, 1.0f ) ) &&
			       !frustum::frusta_intersect( camera, box( -6.0f, -1.0f, -4.0f, 1.0f ) ) &&
			       !frustum::frusta_intersect( camera, box( 4.0f, 40.0f, 6.0f, 42.0f ) );
		}

		// the engine's material buckets over our own memory, filled and flushed as the game does it.
		struct reference_buckets_t {
			static constexpr std::uint16_t invalid = invalid_list_index;

			std::vector< sort_id_node_t >     sort_ids = std::vector< sort_id_node_t >( 64 );
			std::vector< surface_node_t >     surfaces = std::vector< surface_node_t >( 512 );
			std::vector< MaterialSortInfo_t > infos    = std::vector< MaterialSortInfo_t >( 16 );
			CMaterialsBuckets                 buckets{ };

			reference_buckets_t( ) {
				init( buckets.m_UsedSortIDs, sort_ids.data( ), static_cast< int >( sort_ids.size( ) ) );
				init( buckets.m_elements, surfaces.data( ), static_cast< int >( surfaces.size( ) ) );

				for( MaterialSortInfo_t& info : infos )
					info = { -1, invalid, 0 };

				buckets.m_sort_info      = infos.data( );
				buckets.m_sort_info_size = static_cast< int >( infos.size( ) );
				buckets.m_flush_count    = -1;
			}

			reference_buckets_t( const reference_buckets_t& other )
			    : sort_ids( other.sort_ids ), surfaces( other.surfaces ), infos( other.infos ),
			      buckets( other.buckets ) {
				buckets.m_UsedSortIDs.m_pMemory = reinterpret_cast< std::uint8_t* >( sort_ids.data( ) );
				buckets.m_elements.m_pMemory    = reinterpret_cast< std::uint8_t* >( surfaces.data( ) );
				buckets.m_sort_info             = infos.data( );
			}

			template < typename node_t >
			static void init( CUtlLinkedList& list, node_t* memory, int count ) {
				list                    = { };
				list.m_pMemory          = reinterpret_cast< std::uint8_t* >( memory );
				list.m_nAllocationCount = count;
				list.m_Head = list.m_Tail = list.m_FirstFree = list.m_LastAlloc = invalid;
			}

			template < typename node_t >
			static node_t& node( CUtlLinkedList& list, std::uint16_t index ) {
				return reinterpret_cast< node_t* >( list.m_pMemory )[ index ];
			}

			template < typename node_t >
			static std::uint16_t alloc( CUtlLinkedList& list, bool multilist ) {
				std::uint16_t element;

				if( list.m_FirstFree == invalid ) {
					element = list.m_LastAlloc == invalid ? 0 : static_cast< std::uint16_t >( list.m_LastAlloc + 1 );
					list.m_LastAlloc = element;
					++list.m_NumAlloced;
				}
				else {
					element          = list.m_FirstFree;
					list.m_FirstFree = node< node_t >( list, element ).m_Next;
				}

				node< node_t >( list, element ).m_Next     = multilist ? invalid : element;
				node< node_t >( list, element ).m_Previous = multilist ? invalid : element;

				return element;
			}

			template < typename node_t >
			static void link_before( CUtlLinkedList& list, std::uint16_t before, std::uint16_t element ) {
				node_t& added = node< node_t >( list, element );
				if( added.m_Previous != element ) {
					// Unlink: a fresh multilist node counts as linked with invalid neighbors.
					if( added.m_Previous != invalid )
						node< node_t >( list, added.m_Previous ).m_Next = added.m_Next;
					else
						list.m_Head = added.m_Next;

					if( added.m_Next != invalid )
						node< node_t >( list, added.m_Next ).m_Previous = added.m_Previous;
					else
						list.m_Tail = added.m_Previous;

					added.m_Previous = added.m_Next = element;
					--list.m_ElementCount;
				}

				added.m_Next = before;
				std::uint16_t previous;

				if( before == invalid ) {
					previous    = list.m_Tail;
					list.m_Tail = element;
				}
				else {
					previous                                  = node< node_t >( list, before ).m_Previous;
					node< node_t >( list, before ).m_Previous = element;
				}

				added.m_Previous = previous;

				if( previous == invalid )
					list.m_Head = element;
				else
					node< node_t >( list, previous ).m_Next = element;

				++list.m_ElementCount;
			}

			void add_element( std::uint16_t sort_id, void* surface ) {
				const std::uint16_t element   = alloc< surface_node_t >( buckets.m_elements, true );
				surfaces[ element ].m_Element = surface;

				if( infos[ sort_id ].m_flush_count != buckets.m_flush_count ) {
					infos[ sort_id ].m_flush_count = buckets.m_flush_count;
					const std::uint16_t used       = alloc< sort_id_node_t >( buckets.m_UsedSortIDs, false );
					link_before< sort_id_node_t >( buckets.m_UsedSortIDs, invalid, used );
					sort_ids[ used ].m_Element = sort_id;
				}
				else {
					link_before< surface_node_t >( buckets.m_elements, infos[ sort_id ].m_head, element );
				}

				infos[ sort_id ].m_head = element;
			}

			bool valid_surface( std::uint16_t index ) const {
				const CUtlLinkedList& list = buckets.m_elements;
				return list.m_LastAlloc != invalid && index <= list.m_LastAlloc &&
				       ( surfaces[ index ].m_Previous != index || surfaces[ index ].m_Next == index );
			}

			// the stock multilist RemoveAll: scan every slot ever allocated.
			void remove_all_surfaces( ) {
				CUtlLinkedList& list = buckets.m_elements;
				if( list.m_LastAlloc == invalid )
					return;

				for( std::uint16_t index = 0;; ++index ) {
					if( valid_surface( index ) ) {
						surfaces[ index ].m_Previous = index;
						surfaces[ index ].m_Next     = list.m_FirstFree;
						list.m_FirstFree             = index;
					}

					if( index == list.m_LastAlloc )
						break;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void remove_all_sort_ids( ) {
				CUtlLinkedList& list = buckets.m_UsedSortIDs;
				for( std::uint16_t index = list.m_Head; index != invalid; ) {
					const std::uint16_t next = sort_ids[ index ].m_Next;
					sort_ids[ index ].m_Next = list.m_FirstFree;
					list.m_FirstFree         = index;
					index                    = next;
				}

				list.m_Head = list.m_Tail = invalid;
				list.m_ElementCount       = 0;
			}

			void flush( bool used_only ) {
				++buckets.m_flush_count;

				if( !used_only || !release_used_surface_elements( buckets ) )
					remove_all_surfaces( );

				remove_all_sort_ids( );
			}

			// the observable state: each used sort id with its surfaces in draw order.
			std::vector< std::vector< void* > > draw_lists( ) {
				std::vector< std::vector< void* > > out;

				for( std::uint16_t used = buckets.m_UsedSortIDs.m_Head; used != invalid;
				     used               = sort_ids[ used ].m_Next ) {
					std::vector< void* > list{
					    reinterpret_cast< void* >( static_cast< std::uintptr_t >( sort_ids[ used ].m_Element ) ) };

					for( std::uint16_t element = infos[ sort_ids[ used ].m_Element ].m_head; element != invalid;
					     element               = surfaces[ element ].m_Next )
                        list.push_back( surfaces[ element ].m_Element );

					out.push_back( list );
				}

				return out;
			}
		};

		// -- the flashlight clear --

		// Windows: CShadowMgr::ClearAllFlashlightMaterialBuckets at engine.dll
		// 0x101222c0 in build 23973718; its calls reach RemoveAll at 0x10120bd0
		// and 0x10094e30.
		constexpr std::uint8_t recorded_windows_clear[]{
		    0x53, 0x8b, 0xd9, 0x80, 0xbb, 0xb8, 0x41, 0x01, 0x00, 0x00, 0x75, 0x59, 0x0f, 0xb7, 0x83, 0x9c, 0x41, 0x01,
		    0x00, 0xb9, 0xff, 0xff, 0x00, 0x00, 0x66, 0x3b, 0xc1, 0x74, 0x48, 0x8b, 0x8b, 0x90, 0x41, 0x01, 0x00, 0x56,
		    0x57, 0x0f, 0xb7, 0xc0, 0x8d, 0x34, 0x40, 0xc1, 0xe6, 0x08, 0xff, 0x84, 0x31, 0x8c, 0x02, 0x00, 0x00, 0x8d,
		    0xbc, 0x31, 0x40, 0x02, 0x00, 0x00, 0x8d, 0x4f, 0x30, 0xe8, 0xcc, 0xe8, 0xff, 0xff, 0x8b, 0xcf, 0xe8, 0x25,
		    0x2b, 0xf7, 0xff, 0x8b, 0x8b, 0x90, 0x41, 0x01, 0x00, 0x0f, 0xb7, 0x84, 0x31, 0xf2, 0x02, 0x00, 0x00, 0xba,
		    0xff, 0xff, 0x00, 0x00, 0x66, 0x3b, 0xc2, 0x75, 0xc2, 0x5f, 0x5e, 0x5b, 0xc3 };

		// Linux: the clear inlined at engine.so 0x5317fb; its calls reach
		// RemoveAll at 0x538910 and 0x5389a0 (docs/re/fixes.md).
		constexpr std::uint8_t recorded_linux_clear[]{
		    0x75, 0x58, 0x0f, 0xb7, 0x93, 0x9c, 0x41, 0x01, 0x00, 0x66, 0x83, 0xfa, 0xff, 0x74, 0x4b, 0x8b, 0x83,
		    0x90, 0x41, 0x01, 0x00, 0x0f, 0xb7, 0xd2, 0x83, 0xec, 0x0c, 0x8d, 0x34, 0x52, 0xc1, 0xe6, 0x08, 0x01,
		    0xf0, 0x83, 0x80, 0x8c, 0x02, 0x00, 0x00, 0x01, 0x8d, 0xb8, 0x40, 0x02, 0x00, 0x00, 0x05, 0x70, 0x02,
		    0x00, 0x00, 0x50, 0xe8, 0xda, 0x70, 0x00, 0x00, 0x89, 0x3c, 0x24, 0xe8, 0x62, 0x71, 0x00, 0x00 };

		// one build's clear and where its calls go.
		struct flashlight_build_t {
			const std::uint8_t* m_bytes;
			std::size_t         m_size;
			std::uintptr_t      m_address;
			std::uintptr_t      m_elements;
			std::uintptr_t      m_sort_ids;
		};

		// both call operands of a match, rebased onto its build, reach that build's RemoveAll.
		bool reaches_remove_all( const game::fixes_signatures_t& game, const flashlight_build_t& build,
		                         const Address match ) {
			const std::uintptr_t base = reinterpret_cast< std::uintptr_t >( build.m_bytes );
			const std::uintptr_t elements =
			    match.rel32( game.xref_flashlight_elements_remove_all ).as< std::uintptr_t >( ) - base +
			    build.m_address;

			const std::uintptr_t sort_ids =
			    match.rel32( game.xref_flashlight_sort_ids_remove_all ).as< std::uintptr_t >( ) - base +
			    build.m_address;

			return !( elements != build.m_elements || sort_ids != build.m_sort_ids );
		}

		// an inlined clear comes with its second site, the push of the register it is in, and room for the 14-byte
		// rewrite at both.
		bool inlined_clear_complete( const game::fixes_signatures_t& game ) {
			return !game.flashlight_bucket_flush_second ||
			       ( game.flashlight_bucket_flush_push >= 0x50 && game.flashlight_bucket_flush_push <= 0x57 &&
			         game.flashlight_bucket_flush_epilogue >= 14 &&
			         game.flashlight_bucket_flush_second_epilogue >= 14 &&
			         pattern::parse( game.flashlight_bucket_flush_second ).size( ) >= 14 );
		}

		bool test_flashlight_bucket_signature( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.flashlight_bucket_flush )
				return true;

			const flashlight_build_t builds[]{
			    { recorded_windows_clear, sizeof( recorded_windows_clear ), 0x101222c0u, 0x10120bd0u, 0x10094e30u },
			    { recorded_linux_clear, sizeof( recorded_linux_clear ), 0x005317fbu, 0x00538910u, 0x005389a0u },
			};

			// the running OS's signature matches exactly one build's bytes, and its calls reach that build's RemoveAll.
			std::size_t matched = 0;

			for( const flashlight_build_t& build : builds ) {
				const auto signature = pattern::parse( game.flashlight_bucket_flush );
				if( signature.size( ) != build.m_size )
					continue;

				const Address match = pattern::find( Address( build.m_bytes ), build.m_size, signature );
				if( match.as< const std::uint8_t* >( ) != build.m_bytes )
					continue;

				if( !reaches_remove_all( game, build, match ) )
					return false;

				++matched;
			}

			return matched == 1 && inlined_clear_complete( game );
		}

		bool test_xinput_throttle( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// the signature finds the call, and its operand is the stored pointer's address.
			if( game.xinput_get_state_call ) {
				// inputsystem.dll PollXDevices at 0x10006eb4 in build 23973718: the
				// per-slot call through the stored XInputGetState pointer 0x100275f8.
				constexpr std::uint8_t poll_bytes[]{ 0x8b, 0x47, 0x2c, 0x03, 0xc0, 0x8d, 0x4c, 0xc7, 0x0c,
				                                     0x51, 0x53, 0xff, 0x15, 0xf8, 0x75, 0x02, 0x10, 0x85,
				                                     0xc0, 0x0f, 0x84, 0x8d, 0x00, 0x00, 0x00 };

				const auto    signature = pattern::parse( game.xinput_get_state_call );
				const Address match     = pattern::find( Address( poll_bytes ), sizeof( poll_bytes ), signature );
				if( match.as< const std::uint8_t* >( ) != poll_bytes ||
				    match.at< std::uintptr_t >( game.xref_xinput_get_state_pointer ) != 0x100275f8u )
					return false;
			}

			// only a slot already known absent may skip, and only until its next probe.
			return !xinput_probe_skippable( false, 100, 200 ) && xinput_probe_skippable( true, 100, 200 ) &&
			       !xinput_probe_skippable( true, 200, 200 ) && !xinput_probe_skippable( true, 300, 200 );
		}

		// whether a signature matches the bytes one build recorded, at their start.
		bool matches_recorded( const char* signature, const std::uint8_t* bytes, std::size_t size ) {
			return signature &&
			       pattern::find( Address( bytes ), size, pattern::parse( signature ) ).as< const std::uint8_t* >( ) ==
			           bytes;
		}

		// one build's recorded bytes for the occlusion skip: RecomputeOccluderEdgeList's
		// worldbrush load and the client's call to ExtractOccludedRenderables.
		struct occlusion_build_t {
			const std::uint8_t* m_world;
			std::size_t         m_world_size;
			std::uintptr_t      m_world_brush;  // the global the load reads
			const std::uint8_t* m_call;
			std::size_t         m_call_size;
			std::uintptr_t      m_call_address;  // where the call bytes are in the module
			std::uintptr_t      m_callee;        // ExtractOccludedRenderables
		};

		// the running OS's two signatures match exactly one build's recorded bytes, and their operands give its
		// addresses.
		bool occlusion_signatures_hold( const game::fixes_signatures_t& game ) {
			// Windows: engine.dll 0x10105b2b and client.dll 0x100e66ba in build 23973718.
			static constexpr std::uint8_t windows_world[]{ 0xa1, 0x2c, 0xf0, 0x43, 0x10, 0x8b, 0x50,
			                                               0x24, 0x8b, 0x58, 0x2c, 0x89, 0x55, 0xd8,
			                                               0x8b, 0x50, 0x3c, 0x8b, 0x40, 0x28, 0x48 };
			static constexpr std::uint8_t windows_call[]{ 0x8b, 0x55, 0xfc, 0x52, 0x56, 0x50, 0x8b,
			                                              0xcf, 0xe8, 0xf9, 0xba, 0xff, 0xff, 0x8b,
			                                              0x8d, 0xbc, 0x5f, 0xff, 0xff, 0x8b, 0x95 };

			// Linux: engine.so 0x4fd9d8 and client.so 0x953a21 (docs/re/fixes.md).
			static constexpr std::uint8_t linux_world[]{
			    0xa1, 0x5c, 0x3e, 0xbb, 0x00, 0xc7, 0x87, 0xcc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87,
			    0xfc, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x00, 0xc7, 0x87, 0x70, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x01, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x84, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0x98,
			    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x87, 0xac, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			    0x8b, 0x58, 0x24, 0x8b, 0x50, 0x2c, 0x89, 0x5d, 0x94, 0x8b, 0x58, 0x3c, 0x8b, 0x40, 0x28 };
			static constexpr std::uint8_t linux_call[]{ 0x8b, 0xbd, 0xa4, 0x5f, 0xff, 0xff, 0x57, 0x56, 0x50, 0x53,
			                                            0xe8, 0x90, 0xdc, 0xff, 0xff, 0x83, 0xc4, 0x0c, 0xff, 0xb5,
			                                            0xd0, 0x7f, 0xff, 0xff, 0xff, 0x75, 0xe0, 0x57, 0x56, 0x50 };
			const occlusion_build_t       builds[]{
                { windows_world, sizeof( windows_world ), 0x1043f02cu, windows_call, sizeof( windows_call ),
			            0x100e66bau, 0x100e21c0u },
                { linux_world, sizeof( linux_world ), 0x00bb3e5cu, linux_call, sizeof( linux_call ), 0x00953a21u,
			            0x009516c0u },
            };

			// does a build match, and do the operands give its addresses?
			std::size_t matched = 0;

			for( const occlusion_build_t& build : builds ) {
				if( !matches_recorded( game.world_occluder_count, build.m_world, build.m_world_size ) )
					continue;

				if( !matches_recorded( game.occluded_renderables_call, build.m_call, build.m_call_size ) )
					return false;

				const Address        world = Address( build.m_world );
				const Address        call  = Address( build.m_call );
				const std::uintptr_t base  = reinterpret_cast< std::uintptr_t >( build.m_call );

				const std::uintptr_t target =
				    call.add( game.xref_occluded_renderables_call ).rel32( 1 ).as< std::uintptr_t >( ) - base +
				    build.m_call_address;

				if( world.at< std::uintptr_t >( game.xref_world_brush_pointer ) != build.m_world_brush ||
				    target != build.m_callee )
					return false;

				++matched;
			}

			return matched == 1;
		}

		bool test_occlusion_skip( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( game.world_occluder_count && !occlusion_signatures_hold( game ) )
				return false;

			// only a loaded world with zero occluders makes the pass redundant.
			sdk::worldbrushdata_t brush{ };
			if( !occlusion_pass_redundant( &brush ) || occlusion_pass_redundant( nullptr ) )
				return false;

			brush.numoccluders = 3;
			return !occlusion_pass_redundant( &brush );
		}

		// the vgui screen shadow skip's two signatures against each build's
		// bytes: C_VGuiScreen's DrawModel slot target and the g_CurrentViewID load.
		bool test_vgui_shadow_skip_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.vgui_screen_draw_model )
				return true;

			// Windows client.dll: DrawModel 0x100cdc80 and SetupCurrentView's
			// store 0x101e7d20 into 0x10937f40, build 23973718.
			static constexpr std::uint8_t windows_draw[]{
			    0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x8b, 0xf1, 0x8d, 0x8e, 0x08, 0x0b, 0x00, 0x00, 0xe8, 0x9d,
			    0xdc, 0x09, 0x00, 0x8b, 0xd8, 0x85, 0xdb, 0x75, 0x0a, 0x5e, 0x33, 0xc0, 0x5b, 0x8b, 0xe5, 0x5d,
			    0xc2, 0x08, 0x00, 0x8a, 0x8e, 0xb0, 0x0a, 0x00, 0x00, 0x8b, 0x03, 0x8b, 0x40, 0x6c };
			static constexpr std::uint8_t windows_view[]{ 0x8b, 0x40, 0x68, 0x8d, 0x55, 0x0c, 0x52,
			                                              0x89, 0x3d, 0x40, 0x7f, 0x93, 0x10, 0xff,
			                                              0xd0, 0x8b, 0x0d, 0x48, 0xa2, 0x9a, 0x10 };

			// Linux client.so: the DrawModel thunk 0xa5cfe0 and the CurrentViewID( )
			// getter at 0xd9a450 reading 0x018b5174 (docs/re/fixes.md).
			static constexpr std::uint8_t linux_draw[]{
			    0x83, 0x6c, 0x24, 0x04, 0x04, 0xe9, 0x56, 0xfe, 0xff, 0xff, 0x8d, 0xb6, 0x00, 0x00, 0x00, 0x00,
			    0x8b, 0x44, 0x24, 0x04, 0x8b, 0x0d, 0x94, 0xb5, 0x8a, 0x01, 0x8b, 0x80, 0xfc, 0x0a, 0x00, 0x00 };
			static constexpr std::uint8_t linux_view[]{ 0x0f, 0xb6, 0x05, 0x98, 0x3f, 0x99, 0x01, 0xc3,
			                                            0x8d, 0xb4, 0x26, 0x00, 0x00, 0x00, 0x00, 0x90,
			                                            0xa1, 0x74, 0x51, 0x8b, 0x01, 0xc3 };

			const bool on_windows =
			    matches_recorded( game.vgui_screen_draw_model, windows_draw, sizeof( windows_draw ) ) &&
			    matches_recorded( game.current_view_id_store, windows_view, sizeof( windows_view ) ) &&
			    Address( windows_view ).at< std::uintptr_t >( game.xref_current_view_id ) == 0x10937f40u;
			const bool on_linux = matches_recorded( game.vgui_screen_draw_model, linux_draw, sizeof( linux_draw ) ) &&
			                      matches_recorded( game.current_view_id_store, linux_view, sizeof( linux_view ) ) &&
			                      Address( linux_view ).at< std::uintptr_t >( game.xref_current_view_id ) ==
			                          0x018b5174u;

			return on_windows != on_linux;
		}

		// one step of a small xorshift generator, below range.
		std::uint32_t next_random( std::uint32_t& seed, std::uint32_t range ) {
			seed ^= seed << 13u;
			seed ^= seed >> 17u;
			seed ^= seed << 5u;

			return seed % range;
		}

		// a flushed pair released every element, left the same list headers and a free list of every slot.
		bool flushed_alike( const reference_buckets_t& stock, const reference_buckets_t& fast ) {
			// the same headers.
			const CUtlLinkedList& a = stock.buckets.m_elements;
			const CUtlLinkedList& b = fast.buckets.m_elements;
			if( a.m_Head != b.m_Head || a.m_Tail != b.m_Tail || a.m_ElementCount != b.m_ElementCount ||
			    a.m_LastAlloc != b.m_LastAlloc || stock.buckets.m_flush_count != fast.buckets.m_flush_count )
				return false;

			// no element is still in use.
			for( std::uint16_t index = 0; a.m_LastAlloc != reference_buckets_t::invalid && index <= a.m_LastAlloc;
			     ++index ) {
				if( stock.valid_surface( index ) || fast.valid_surface( index ) )
					return false;
			}

			// the free list ends, and holds every slot ever allocated.
			std::size_t free_count = 0;

			for( std::uint16_t index = b.m_FirstFree; index != reference_buckets_t::invalid;
			     index               = fast.surfaces[ index ].m_Next ) {
				if( ++free_count > fast.surfaces.size( ) )
					return false;
			}

			return !( a.m_LastAlloc != reference_buckets_t::invalid &&
			          free_count != static_cast< std::size_t >( a.m_LastAlloc ) + 1u );
		}

		bool test_flashlight_bucket_flush( ) {
			if( !test_flashlight_bucket_signature( ) )
				return false;

			reference_buckets_t stock;
			reference_buckets_t fast{ stock };
			std::uint32_t       seed = 0x2545f491u;

			// varying fill levels leave a high-water mark far above later frames.
			for( int round = 0; round < 200; ++round ) {
				// fill both the same way; every seventh round much fuller.
				const std::uint32_t count = round % 7 == 0 ? 400u : next_random( seed, 40u );
				for( std::uint32_t index = 0; index < count; ++index ) {
					const auto  sort_id = static_cast< std::uint16_t >( next_random( seed, 16u ) );
					void* const surface =
					    reinterpret_cast< void* >( static_cast< std::uintptr_t >( next_random( seed, 100000u ) + 1u ) );
					stock.add_element( sort_id, surface );
					fast.add_element( sort_id, surface );
				}

				if( stock.draw_lists( ) != fast.draw_lists( ) )
					return false;

				// flush the stock one by the full scan, the other by its used elements.
				const int flushes = 1 + static_cast< int >( next_random( seed, 3u ) );
				for( int flush = 0; flush < flushes; ++flush ) {
					stock.flush( false );
					fast.flush( true );
				}

				if( !flushed_alike( stock, fast ) )
					return false;
			}

			return true;
		}

		// a signature parses, and every byte the code reads at an offset into it
		// lies inside it.
		bool signature_holds( const char* signature, std::ptrdiff_t operand ) {
			if( !signature )
				return true;

			const pattern::bytes_t bytes = pattern::parse( signature );
			if( bytes.empty( ) )
				return false;

			return !operand || ( operand > 0 && static_cast< std::size_t >( operand ) + 4 <= bytes.size( ) );
		}

		// every signature parses and holds the operands read from it.
		bool operands_hold( const game::fixes_signatures_t& game ) {
			if( !signature_holds( game.frame_complete, 0 ) ||
			    !signature_holds( game.shadow_manager, game.xref_shadow_manager_object ) ||
			    !signature_holds( game.flashlight_models, game.xref_flashlight_models_global ) ||
			    !signature_holds( game.active_shadow_depth_call, 0 ) ||
			    !signature_holds( game.active_shadow_depth_list, 0 ) ||
			    !signature_holds( game.active_shadow_manager, game.xref_active_shadow_manager_global ) ||
			    !signature_holds( game.depth_slot_capacity, game.xref_depth_slot_capacity ) ||
			    !signature_holds( game.flashlight_bucket_flush, game.xref_flashlight_sort_ids_remove_all ) ||
			    !signature_holds( game.xinput_get_state_call, game.xref_xinput_get_state_pointer ) ||
			    !signature_holds( game.world_occluder_count, game.xref_world_brush_pointer ) ||
			    !signature_holds( game.occluded_renderables_call, game.xref_occluded_renderables_call + 1 ) ||
			    !signature_holds( game.occluded_renderables, 0 ) ||
			    !signature_holds( game.vgui_screen_draw_model, 0 ) ||
			    !signature_holds( game.current_view_id_store, game.xref_current_view_id ) ||
			    !signature_holds( game.view_render, 0 ) ||
			    !signature_holds( game.globals_frame, game.xref_globals_pointer ) ||
			    !signature_holds( game.split_view_player, game.xref_split_view_local_mask ) ||
			    !signature_holds( game.split_view_player, game.xref_split_view_remote_players ) ||
			    !signature_holds( game.materials_end_frame, 0 ) || !signature_holds( game.materials_begin_frame, 0 ) ||
			    !signature_holds( game.materials_queued_context_ctor, 0 ) ||
			    !signature_holds( game.materials_lock_render_data, 0 ) ||
			    !signature_holds( game.materials_memory_stack_init, 0 ) ||
			    !signature_holds( game.materials_memory_stack_term, 0 ) ||
			    !signature_holds( game.materials_force_single_threaded, 0 ) ||
			    !signature_holds( game.fov_layout_add, 0 ) || !signature_holds( game.fov_layout_remove, 0 ) ||
			    !signature_holds( game.fov_cvar_ref, game.xref_fov_cvar_ref ) ||
			    !signature_holds( game.fov_cvar_ref, game.xref_fov_cvar_name ) ||
			    !signature_holds( game.fov_write, game.xref_fov_write_ref ) )
				return false;

			return true;
		}

		// the frame limiter's two call sites have room for what replaces them.
		bool limiter_sites_hold( const game::fixes_signatures_t& game ) {
			// the frame-limiter call site is the whole clear it replaces (at
			// least the 5-byte call), and the host register is one of the eight.
			if( game.frame_complete &&
			    ( game.frame_complete_length < 5 ||
			      pattern::parse( game.frame_complete ).size( ) <
			          static_cast< std::size_t >( game.xref_frame_complete + game.frame_complete_length ) ||
			      game.frame_host_register % 4 != 0 ||
			      game.frame_host_register >= static_cast< std::ptrdiff_t >( sizeof( os::registers_t ) ) ) )
				return false;

			// the host frame call is a direct call (E8 rel32) inside its
			// signature, never wildcarded at the opcode.
			if( game.frame_host_call ) {
				const pattern::bytes_t call = pattern::parse( game.frame_host_call );
				const auto             at   = static_cast< std::size_t >( game.xref_frame_host_call );
				if( game.xref_frame_host_call < 0 || call.size( ) < at + 5 || call[ at ].m_wildcard ||
				    call[ at ].m_value != 0xe8 )
					return false;
			}

			return true;
		}

		// hold_fov's and hold_viewmodel_fov's entries come as whole sets and make a patch.
		bool fov_entries_hold( const game::fixes_signatures_t& game ) {
			// hold_fov's fields come as one set (the second copy only where
			// the update is inlined twice), and the call it swaps is the end
			// of fov_write, as many fixed bytes as the replacement.
			const bool fov = game.fov_layout_add && game.fov_cvar_ref && game.fov_write && game.fov_write_skip &&
			                 game.fov_search_length > 0;
			if( ( game.fov_layout_add || game.fov_layout_remove || game.fov_write ) && !fov )
				return false;

			std::vector< std::uint8_t > original, skip;

			if( game.fov_write && !cvar_write_patch( held_write( game, held_cvar_t::fov ), original, skip ) )
				return false;

			// hold_viewmodel_fov's come as one set too, only with hold_fov's
			// layout entries, and swap a fixed call as well.
			const bool viewmodel = game.viewmodel_fov_cvar_ref && game.viewmodel_fov_write &&
			                       game.viewmodel_fov_write_skip;
			if( ( game.viewmodel_fov_cvar_ref || game.viewmodel_fov_write ) && ( !viewmodel || !fov ) )
				return false;

			if( game.viewmodel_fov_write &&
			    ( !cvar_write_patch( held_write( game, held_cvar_t::viewmodel_fov ), original, skip ) ||
			      !signature_holds( game.viewmodel_fov_cvar_ref, game.xref_viewmodel_fov_cvar_ref ) ||
			      !signature_holds( game.viewmodel_fov_cvar_ref, game.xref_viewmodel_fov_cvar_name ) ||
			      !signature_holds( game.viewmodel_fov_write, game.xref_viewmodel_fov_write_ref ) ) )
				return false;

			return true;
		}

		// what the queued frames need comes as one set.
		bool queued_frames_hold( const game::fixes_signatures_t& game ) {
			// the queued frames need a complete layout, the constructor signature where the build doesn't create its
			// contexts through CreateRenderContext, and the OS functions as one set (kernel32's for MSVC, TLS and
			// tier0's for GCC).
			if( game.materials_end_frame ) {
				const material_system::layout_t* layout = game::portal2_engine_signatures( ).materials_layout;
				if( !layout || !material_system::complete( *layout ) || !game.thread_module )
					return false;

				if( !layout->vmt_materials_create_context && !game.materials_queued_context_ctor )
					return false;

				const bool msvc_functions = game.tls_get_value_export && game.tls_set_value_export &&
				                            game.wait_for_object_export;

				const bool gcc_functions = game.tls_address_export && game.event_wait_export && game.mem_alloc_export;
				if( layout->build == material_system::build_t::gcc ? !gcc_functions : !msvc_functions )
					return false;
			}

			// the ring needs the ForceSingleThreaded detour, whose moved bytes
			// fit the detour and lie inside the signature.
			const std::size_t prologue = game.materials_force_single_threaded_prologue;

			if( game.materials_end_frame &&
			    ( !game.materials_force_single_threaded || prologue < Detour::min_prologue ||
			      prologue > Detour::max_prologue ||
			      pattern::parse( game.materials_force_single_threaded ).size( ) < prologue ) )
				return false;

			return true;
		}

		// the shape of every fix signature: a null one is unavailable on this
		// OS, a filled one must parse and hold the operands read from it, and
		// a whole OS without any (Linux) reports the fixes unsupported.
		bool test_fix_signatures( ) {
			// a null signature is unavailable on this OS; a filled one must hold up.
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			return operands_hold( game ) && limiter_sites_hold( game ) && fov_entries_hold( game ) &&
			       queued_frames_hold( game );
		}

		// a DisplayHooks that keeps its Reset listeners as DisplayAdjustments
		// does (two slots, one per context) and runs them at reset( ).
		class test_display_t final : public DisplayHooks {
		public:
			bool add_reset_listener( reset_listener_fn_t listener, void* context ) noexcept override {
				for( listener_t& slot : m_listeners ) {
					if( slot.m_listener )
						continue;

					slot = { listener, context };
					return true;
				}

				return false;
			}

			void remove_reset_listener( void* context ) noexcept override {
				for( listener_t& slot : m_listeners )
					if( slot.m_context == context )
						slot = { };
			}

			void finish_scaled_view( IDirect3DDevice9*, const RECT& ) override {
			}

			void reset( ) const {
				for( const listener_t& slot : m_listeners )
					if( slot.m_listener )
						slot.m_listener( slot.m_context );
			}

			std::size_t listeners( ) const noexcept {
				return static_cast< std::size_t >(
				    std::count_if( m_listeners.begin( ), m_listeners.end( ),
				                   []( const listener_t& slot ) { return slot.m_listener != nullptr; } ) );
			}

		private:
			struct listener_t {
				reset_listener_fn_t m_listener{ };
				void*               m_context{ };
			};

			std::array< listener_t, 2 > m_listeners{ };
		};

		// the display adjustments reach the fixes once, whichever of the two comes second: the fixes usually install
		// first and the hooks attach frames later, but the hooks can come first or never.
		bool test_display_handover( ) {
			// a stand-in for the display hooks.
			test_display_t display;

			// fixes first, hooks later: handed over when the hooks attach.
			DisplayHandover later;

			if( later.fixes_installed( ) || later.display( ) || !later.display_known( &display ) ||
			    later.display( ) != &display )
				return false;

			// only the first attach counts, and nothing is handed over twice.
			if( later.display_known( nullptr ) || later.fixes_installed( ) || later.display( ) != &display )
				return false;

			// hooks first: they wait for the fixes.
			DisplayHandover earlier;

			if( earlier.display_known( &display ) || earlier.display( ) || !earlier.fixes_installed( ) ||
			    earlier.display( ) != &display )
				return false;

			// hooks never: the fixes learn it once and get nothing.
			DisplayHandover never;

			if( never.fixes_installed( ) || !never.display_known( nullptr ) || never.display( ) ||
			    never.display_known( &display ) || never.display( ) )
				return false;

			// fixes that never install (an unrecognized game) get nothing.
			DisplayHandover no_fixes;

			if( no_fixes.display_known( &display ) || no_fixes.display( ) )
				return false;

			// at quit the hooks go back; nothing is handed over after that.
			later.reset( );
			return !later.display( ) && !later.display_known( &display ) && !later.display( );
		}

		// a device Reset drops the depth reuse's recorded maps: its one
		// listener on the display hooks invalidates them, and remove( ) takes
		// it back.
		bool test_shadow_depth_reuse_reset( ) {
			test_display_t   display;
			ShadowDepthReuse reuse;

			// attaching twice leaves one listener.
			reuse.attach_display( display );
			reuse.attach_display( display );

			if( display.listeners( ) != 1 || reuse.invalidated( ) )
				return false;

			display.reset( );

			if( !reuse.invalidated( ) )
				return false;

			reuse.remove( );
			return display.listeners( ) == 0;
		}

		// the fixes report nothing available before they installed, the way a
		// Linux build (or a failed engine bridge) leaves them.
		bool test_fixes_unavailable_before_install( ) {
			Fixes fixes;

			// no feature is available.
			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( fixes.available( static_cast< feature_t >( index ) ) )
					return false;
			}

			// display hooks that attach before the fixes install wait: nothing
			// registers on them, and giving them back is safe.
			test_display_t display;
			fixes.attach_display( &display );
			fixes.release_display( );

			if( display.listeners( ) != 0 || fixes.available( feature_t::partner_view_fps ) )
				return false;

			// applying any state to fixes that never installed is a safe no-op.
			fixes.apply( default_features( ) );
			fixes.invalidate_render_caches( );
			char detail[ 64 ]{ 'x' };
			fixes.describe( feature_t::frame_limiter, detail, sizeof( detail ) );

			return !fixes.installed( ) && fixes.problem_count( ) == 0 && detail[ 0 ] == '\0';
		}

		// the p2boost performance rows the client keeps, in its order, then the rows added after them: all allowed in
		// runs and in the performance group.
		bool test_performance_rows( ) {
			const feature_t rows[]{
			    feature_t::frame_limiter,    feature_t::shadow_cache,       feature_t::multicore,
			    feature_t::flashlight_flush, feature_t::xinput_throttle,    feature_t::occlusion_skip,
			    feature_t::vgui_shadow_skip, feature_t::shadow_depth_reuse, feature_t::partner_view_fps,
			    feature_t::shadow_depth_fps, feature_t::frame_queue_depth,  feature_t::load_screen_delays,
			    feature_t::load_uncap,       feature_t::low_latency,        feature_t::raw_mouse_thread };

			// no other row is in the group, and the old eleven stay in their places.
			std::size_t count = 0;

			for( std::size_t index = 0; index < feature_count; ++index ) {
				if( feature_table[ index ].m_group == feature_group_t::performance )
					++count;
			}

			for( const feature_t row : rows ) {
				if( feature_info( row ).m_group != feature_group_t::performance ||
				    feature_info( row ).m_run_status != run_status_t::allowed )
					return false;
			}

			return count == std::size( rows ) && static_cast< std::size_t >( feature_t::frame_queue_depth ) -
			                                             static_cast< std::size_t >( feature_t::frame_limiter ) ==
			                                         10;
		}

		// one copy of the layout update as build 23973718 has it (docs/re/fov.md):
		// the ConVarRef( "cl_fov" ) construction at 0x40 and the SetValue
		// through it at 0x100, with the name and the ref in the same image.
		struct fov_image_t {
			static constexpr std::size_t construct{ 0x40 };
			static constexpr std::size_t write{ 0x100 };
			static constexpr std::size_t name{ 0x500 };
			static constexpr std::size_t reference{ 0x520 };

			std::vector< std::uint8_t > bytes = std::vector< std::uint8_t >( 0x600, 0xcc );

			fov_image_t( ) {
				const std::uint8_t construct_bytes[]{ 0xf6, 0x05, 0, 0,    0, 0, 0x01, 0x75, 0x16,
				                                      0x83, 0x0d, 0, 0,    0, 0, 0x01, 0x68, 0,
				                                      0,    0,    0, 0xb9, 0, 0, 0,    0,    0xe8 };
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0,    0,    0,    0,    0x8b, 0x11, 0xf3,
				                                  0x0f, 0x10, 0x45, 0xf8, 0x8b, 0x42, 0x08, 0x83, 0xc4,
				                                  0x14, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &bytes[ construct ], construct_bytes, sizeof( construct_bytes ) );
				std::memcpy( &bytes[ write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &bytes[ name ], "cl_fov", 7 );
				put( construct + 17, address( name ) );
				put( construct + 22, address( reference ) );
				put( write + 2, address( reference ) );
			}

			std::uintptr_t address( std::size_t offset ) const noexcept {
				return reinterpret_cast< std::uintptr_t >( bytes.data( ) + offset );
			}

			void put( std::size_t offset, std::uintptr_t value ) noexcept {
				std::memcpy( &bytes[ offset ], &value, sizeof( value ) );
			}

			Address find( const game::fixes_signatures_t& signatures ) const noexcept {
				return cvar_write_call( bytes.data( ), bytes.data( ), bytes.data( ) + bytes.size( ),
				                        signatures.fov_search_length, held_write( signatures, held_cvar_t::fov ) );
			}
		};

		// the same copy with the cl_viewmodelfov write after it, as the game's second copy is (docs/re/fov.md): three
		// ConVarRefs built with the shared tail, the named one at 0x80 and its SetValue at 0x140.
		struct viewmodel_image_t : fov_image_t {
			static constexpr std::size_t viewmodel_construct{ 0x80 };
			static constexpr std::size_t desired_construct{ 0xc0 };
			static constexpr std::size_t viewmodel_write{ 0x140 };
			static constexpr std::size_t viewmodel_name{ 0x540 };
			static constexpr std::size_t viewmodel_reference{ 0x560 };

			viewmodel_image_t( ) {
				const std::uint8_t tail[]{ 0x68, 0, 0, 0, 0, 0xb9, 0, 0, 0, 0, 0xe8 };
				const std::uint8_t write_bytes[]{ 0x8b, 0x0d, 0,    0,    0,    0,    0x8b, 0x11,
				                                  0xf3, 0x0f, 0x10, 0x45, 0xf4, 0x8b, 0x42, 0x08,
				                                  0x51, 0xf3, 0x0f, 0x11, 0x04, 0x24, 0xff, 0xd0 };
				std::memcpy( &bytes[ viewmodel_construct ], tail, sizeof( tail ) );
				std::memcpy( &bytes[ desired_construct ], tail, sizeof( tail ) );
				std::memcpy( &bytes[ viewmodel_write ], write_bytes, sizeof( write_bytes ) );
				std::memcpy( &bytes[ viewmodel_name ], "cl_viewmodelfov", 16 );
				std::memcpy( &bytes[ viewmodel_name + 0x10 ], "fov_desired", 12 );
				put( viewmodel_construct + 1, address( viewmodel_name ) );
				put( viewmodel_construct + 6, address( viewmodel_reference ) );
				put( desired_construct + 1, address( viewmodel_name + 0x10 ) );
				put( desired_construct + 6, address( viewmodel_reference + 8 ) );
				put( viewmodel_write + 2, address( viewmodel_reference ) );
			}

			Address find_viewmodel( const game::fixes_signatures_t& signatures ) const noexcept {
				return cvar_write_call( bytes.data( ), bytes.data( ), bytes.data( ) + bytes.size( ),
				                        signatures.fov_search_length,
				                        held_write( signatures, held_cvar_t::viewmodel_fov ) );
			}
		};

		// -- hold_fov --

		// the Windows fov entries, the layout ones aside.
		game::fixes_signatures_t fov_signatures( ) {
			game::fixes_signatures_t signatures{ };
			signatures.fov_search_length  = 0x400;
			signatures.fov_cvar_ref       = "F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_fov_cvar_name = 17;
			signatures.xref_fov_cvar_ref  = 22;
			signatures.fov_write          = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F8 8B 42 08 83 C4 14 F3 0F 11 04 24 FF D0";
			signatures.xref_fov_write_ref = 2;
			signatures.fov_write_call     = 24;
			signatures.fov_write_skip     = "58 90";

			return signatures;
		}

		// the patch is the call from fov_write_call to the end and as many replacement bytes; a wildcard there or a
		// length that differs is refused.
		bool fov_patch_holds( const game::fixes_signatures_t& signatures ) {
			std::vector< std::uint8_t > original, skip;

			if( !cvar_write_patch( held_write( signatures, held_cvar_t::fov ), original, skip ) ||
			    original != std::vector< std::uint8_t >{ 0xff, 0xd0 } ||
			    skip != std::vector< std::uint8_t >{ 0x58, 0x90 } )
				return false;

			game::fixes_signatures_t wrong = signatures;
			wrong.fov_write_skip           = "90 90 90";

			if( cvar_write_patch( held_write( wrong, held_cvar_t::fov ), original, skip ) )
				return false;

			wrong.fov_write_skip = "58 ?";

			if( cvar_write_patch( held_write( wrong, held_cvar_t::fov ), original, skip ) )
				return false;

			// the viewmodel fields are empty here: nothing to patch.
			if( cvar_write_patch( held_write( signatures, held_cvar_t::viewmodel_fov ), original, skip ) )
				return false;

			return true;
		}

		// the shipped Windows values are exactly these; Linux has its own (docs/re/fov.md).
		bool fov_values_shipped( const game::fixes_signatures_t& signatures ) {
			// the table in use is the Windows one when its patch is Windows' pop eax; nop.
			const game::fixes_signatures_t& windows = game::portal2_fixes_signatures( );
			if( windows.fov_write && windows.fov_write_skip && std::strcmp( windows.fov_write_skip, "58 90" ) == 0 &&
			    ( std::strcmp( windows.fov_write, signatures.fov_write ) != 0 ||
			      std::strcmp( windows.fov_cvar_ref, signatures.fov_cvar_ref ) != 0 ||
			      windows.xref_fov_cvar_name != 17 || windows.xref_fov_cvar_ref != 22 ||
			      windows.xref_fov_write_ref != 2 || windows.fov_write_call != 24 ||
			      windows.fov_search_length != 0x400 ) )
				return false;

			return true;
		}

		// the write is found in the copy, also beside another ConVarRef.
		bool fov_write_found( const game::fixes_signatures_t& signatures ) {
			// the plain copy, and nothing with no entries.
			{
				const fov_image_t image;

				if( image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;

				if( image.find( game::fixes_signatures_t{ } ) )
					return false;
			}

			return true;
		}

		// every copy that leaves a doubt about the write is refused.
		bool fov_write_refused( const game::fixes_signatures_t& signatures ) {
			{
				// another ConVarRef built in the same copy (cl_viewmodelfov,
				// fov_desired on Linux) is passed over for the one named cl_fov.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::construct + 0x60 ], &image.bytes[ fov_image_t::construct ],
				             27 );
				std::memcpy( &image.bytes[ fov_image_t::name + 0x10 ], "cl_viewmodelfov", 16 );
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name + 0x10 ) );

				if( image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;

				// two named cl_fov: which one the write uses is unknown.
				image.put( fov_image_t::construct + 0x60 + 17, image.address( fov_image_t::name ) );

				if( image.find( signatures ) )
					return false;
			}

			{
				// another cvar's ref.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::name ], "cl_fob", 7 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the write goes through some other ref.
				fov_image_t image;
				image.put( fov_image_t::write + 2, image.address( fov_image_t::reference + 8 ) );

				if( image.find( signatures ) )
					return false;
			}

			{
				// a second write in the copy: which one is cl_fov's is unknown.
				fov_image_t image;
				std::memcpy( &image.bytes[ fov_image_t::write + 0x80 ], &image.bytes[ fov_image_t::write ], 26 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the ref lies outside the module.
				fov_image_t image;
				image.put( fov_image_t::construct + 22, 0x10 );
				image.put( fov_image_t::write + 2, 0x10 );

				if( image.find( signatures ) )
					return false;
			}

			{
				// the copy reaches past the module's end.
				const fov_image_t        image;
				game::fixes_signatures_t longer = signatures;
				longer.fov_search_length        = 0x700;

				if( image.find( longer ) )
					return false;
			}

			return true;
		}

		// hold_fov finds the `call eax` only when the write goes through the
		// ConVarRef named "cl_fov", once, inside the copy and the module; and
		// it stays off before install.
		bool test_hold_fov( ) {
			const game::fixes_signatures_t signatures = fov_signatures( );

			if( !fov_patch_holds( signatures ) || !fov_values_shipped( signatures ) )
				return false;

			// the write is found only when there is no doubt about it.
			if( !fov_write_found( signatures ) || !fov_write_refused( signatures ) )
				return false;

			// before install (no game detected here) nothing is patched.
			HoldFov hold;
			hold.set_enabled( true );

			if( hold.installed( ) || hold.enabled( ) || hold.install( portal2_modules_t{ }, held_cvar_t::fov ) ||
			    hold.install( portal2_modules_t{ }, held_cvar_t::viewmodel_fov ) )
				return false;

			// a row of its own: on by default, allowed in runs, served by
			// Fixes but outside what p2sr_performance switches.
			const auto  index = static_cast< std::size_t >( feature_t::hold_fov );
			const auto& row   = feature_info( feature_t::hold_fov );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client && fixes_row( index ) && !performance_row( index );
		}

		// -- hold_viewmodel_fov --

		// hold_fov's entries with the viewmodel's beside them.
		game::fixes_signatures_t viewmodel_fov_signatures( ) {
			game::fixes_signatures_t signatures     = fov_signatures( );
			signatures.viewmodel_fov_cvar_ref       = "68 ? ? ? ? B9 ? ? ? ? E8";
			signatures.xref_viewmodel_fov_cvar_name = 1;
			signatures.xref_viewmodel_fov_cvar_ref  = 6;
			signatures.viewmodel_fov_write = "8B 0D ? ? ? ? 8B 11 F3 0F 10 45 F4 8B 42 08 51 F3 0F 11 04 24 FF D0";
			signatures.xref_viewmodel_fov_write_ref = 2;
			signatures.viewmodel_fov_write_call     = 22;
			signatures.viewmodel_fov_write_skip     = "58 90";

			return signatures;
		}

		// the shipped values are exactly these on Windows, and on Linux the cl_fov construction's shape with their own
		// write.
		bool viewmodel_values_shipped( const game::fixes_signatures_t& signatures ) {
			// the shipped values are exactly these on Windows, and on Linux
			// the cl_fov construction's shape with their own write.
			const game::fixes_signatures_t& shipped = game::portal2_fixes_signatures( );
			const bool                      windows_values =
			    shipped.viewmodel_fov_write &&
			    std::strcmp( shipped.viewmodel_fov_write, signatures.viewmodel_fov_write ) == 0 &&
			    std::strcmp( shipped.viewmodel_fov_cvar_ref, signatures.viewmodel_fov_cvar_ref ) == 0 &&
			    shipped.xref_viewmodel_fov_cvar_name == 1 && shipped.xref_viewmodel_fov_cvar_ref == 6 &&
			    shipped.xref_viewmodel_fov_write_ref == 2 && shipped.viewmodel_fov_write_call == 22 &&
			    std::strcmp( shipped.viewmodel_fov_write_skip, "58 90" ) == 0;

			const bool linux_values =
			    shipped.viewmodel_fov_write &&
			    std::strcmp( shipped.viewmodel_fov_write, "A1 ? ? ? ? 59 5B 8B 10 FF 75 C0 50 FF 52 04" ) == 0 &&
			    std::strcmp( shipped.viewmodel_fov_cvar_ref, shipped.fov_cvar_ref ) == 0 &&
			    shipped.xref_viewmodel_fov_cvar_name == shipped.xref_fov_cvar_name &&
			    shipped.xref_viewmodel_fov_cvar_ref == shipped.xref_fov_cvar_ref &&
			    shipped.xref_viewmodel_fov_write_ref == 1 && shipped.viewmodel_fov_write_call == 13 &&
			    std::strcmp( shipped.viewmodel_fov_write_skip, "90 90 90" ) == 0 && shipped.fov_search_length == 0x500;
			return windows_values || linux_values;
		}

		// both writes are found in one copy; a doubtful or too distant viewmodel write is refused.
		bool viewmodel_write_found( const game::fixes_signatures_t& signatures ) {
			{
				// both writes found in the same copy, each at its own call.
				const viewmodel_image_t image;

				if( image.find_viewmodel( signatures ).as< std::uintptr_t >( ) !=
				        image.address( viewmodel_image_t::viewmodel_write + 22 ) ||
				    image.find( signatures ).as< std::uintptr_t >( ) != image.address( fov_image_t::write + 24 ) )
					return false;
			}

			{
				// the write through fov_desired's ref instead: not ours.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::viewmodel_write + 2,
				           image.address( viewmodel_image_t::viewmodel_reference + 8 ) );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// no construction named cl_viewmodelfov.
				viewmodel_image_t image;
				std::memcpy( &image.bytes[ viewmodel_image_t::viewmodel_name ], "cl_viewmodelfob", 16 );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// two named cl_viewmodelfov: which one the write uses is unknown.
				viewmodel_image_t image;
				image.put( viewmodel_image_t::desired_construct + 1,
				           image.address( viewmodel_image_t::viewmodel_name ) );

				if( image.find_viewmodel( signatures ) )
					return false;
			}

			{
				// beyond the search length: not found.
				const viewmodel_image_t  image;
				game::fixes_signatures_t shorter = signatures;
				shorter.fov_search_length        = 0x100;

				if( image.find_viewmodel( shorter ) )
					return false;
			}

			return true;
		}

		// hold_viewmodel_fov finds the cl_viewmodelfov write beside the cl_fov one, through the construction carrying
		// its name among several of the same shape.
		bool test_hold_viewmodel_fov( ) {
			const game::fixes_signatures_t signatures = viewmodel_fov_signatures( );

			if( !viewmodel_values_shipped( signatures ) )
				return false;

			// the patch swaps its call for as many bytes.
			std::vector< std::uint8_t > original, skip;

			if( !cvar_write_patch( held_write( signatures, held_cvar_t::viewmodel_fov ), original, skip ) ||
			    original != std::vector< std::uint8_t >{ 0xff, 0xd0 } ||
			    skip != std::vector< std::uint8_t >{ 0x58, 0x90 } )
				return false;

			if( !viewmodel_write_found( signatures ) )
				return false;

			// its own row, like hold_fov's, and the Video page row unlocked.
			const auto  index = static_cast< std::size_t >( feature_t::hold_viewmodel_fov );
			const auto& row   = feature_info( feature_t::hold_viewmodel_fov );

			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client && fixes_row( index ) && !performance_row( index );
		}

		// SAR's sync lines and its hello are hidden; every other chat line is kept, also one with SAR's bytes later in
		// the text.
		bool test_sar_chat_filter( ) {
			for( const char* hidden :
			     { "&^!$", "&^!%abc", "&^?$\x01\x02", "&^?%0123",
			       "&^@$Yes hello I also have \x07SourceAutoRecord\x07 thank you",
			       "Hello! I have \x07SourceAutoRecord\x07, a plugin mainly used for speedrunning.",
			       "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning.\n",
			       // SAR 1.12.2.2 to 1.12.4: type and payload
			       "!SAR:srtimer:", "!SAR:srtimer:AB12#00#FF\n", "!SAR:__sync:ready#00", "!SAR:coop-name:Name",
			       // SAR 1.12.5 to 1.13.0-pre3: sender first, blue and orange
			       "!SAR:b:srtimer:x1#2A", "!SAR:o:nettoast:Split#20time#3A", "!SAR:o:teleport:" } ) {
				if( !sar_chat_line( hidden ) )
					return false;
			}

			for( const char* kept : { "",
			                          "gg",
			                          "&^",
			                          "&^!",
			                          "&^!x",
			                          " &^!$",
			                          "nice &^!$ there",
			                          "lol &^@$",
			                          "Hello! I have SourceAutoRecord",
			                          "Hello! I have SourceAutoRecord, a plugin mainly used for speedrunning. me too",
			                          "hello! i have sourceautorecord, a plugin mainly used for speedrunning.",
			                          "!SAR",
			                          "!SAR:",
			                          "!SAR:srtimer",
			                          "!SAR::x",
			                          "!SAR:b:",
			                          "!SAR:b::x",
			                          "!SAR:x:srtimer:1",
			                          "!sar:srtimer:1",
			                          " !SAR:srtimer:1",
			                          "gg !SAR:srtimer:1",
			                          "!SAR:srtimer:nice split",
			                          "!SAR:srtimer:1 2",
			                          "!SAR:srtimer:#4",
			                          "!SAR:srtimer:#4g",
			                          "!SAR:srtimer:#4a",
			                          "!SAR:srtimer:1\n\n",
			                          "!SAR:srtimer:1!",
			                          "!SAR: is a plugin",
			                          "!SAR:Srtimer:1" } ) {
				if( sar_chat_line( kept ) )
					return false;
			}

			return !sar_chat_line( nullptr );
		}

		// adds `length` bytes of a message being packed.
		void append_bytes( std::uint8_t* bytes, std::size_t& size, const char* value, std::size_t length ) {
			std::memcpy( bytes + size, value, length );
			size += length;
		}

		// a SayText2 message as the game packs it: the bytes in little-endian
		// words, read lowest bit first, from any bit of a word.
		bool test_say_text2_text( ) {
			// pack a chat line as the game does.
			const char   text[]{ "&^!$sync" };
			std::uint8_t bytes[ 64 ]{ };
			std::size_t  size{ };

			append_bytes( bytes, size, "\x02\x01", 2 );                           // sender 2, a chat line
			append_bytes( bytes, size, "\x01Portal2_Coloured_Chat_Format", 30 );  // the format, with its zero
			append_bytes( bytes, size, "partner", 8 );                            // the name
			append_bytes( bytes, size, text, sizeof( text ) );                    // the text
			append_bytes( bytes, size, "\0\0", 2 );                               // two empty parameters
			std::uint32_t words[ sizeof( bytes ) / 4 ]{ };
			std::memcpy( words, bytes, sizeof( bytes ) );
			const std::size_t word_count = ( size + 3 ) / 4;

			// from the start, with the first word loaded as the game loads it.
			char         out[ 32 ]{ };
			bit_reader_t reader{ words[ 0 ], 32, words + 1, words + word_count };
			if( !say_text2_text( reader, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 ||
			    !sar_chat_line( out ) )
				return false;

			// the same message 3 bits into a word: the reads cross words.
			std::uint32_t shifted[ sizeof( words ) / 4 + 1 ]{ };

			for( std::size_t index = 0; index < word_count; ++index ) {
				shifted[ index ] |= words[ index ] << 3;
				shifted[ index + 1 ] |= words[ index ] >> 29;
			}

			bit_reader_t late{ shifted[ 0 ] >> 3, 29, shifted + 1, shifted + word_count + 1 };
			if( !say_text2_text( late, out, sizeof( out ) ) || std::strcmp( out, text ) != 0 )
				return false;

			// cut to fit, still a prefix.
			char cut[ 6 ]{ };

			if( !say_text2_text( reader, cut, sizeof( cut ) ) || std::strcmp( cut, "&^!$s" ) != 0 )
				return false;

			// a message that ends inside the text can't be read, so it is shown.
			bit_reader_t ended{ words[ 0 ], 32, words + 1, words + 11 };
			return !say_text2_text( ended, out, sizeof( out ) );
		}

		// the Windows client's two functions.
		bool coop_hud_on_windows( const game::fixes_signatures_t& game ) {
			// CHudMultiplayerBasicInfo::ShouldDraw, 0x103b2d00.
			static constexpr std::uint8_t should_draw[]{
			    0x8b, 0x0d, 0xcc, 0x9c, 0x9a, 0x10, 0x85, 0xc9, 0x74, 0x28, 0x8b, 0x01, 0x8b, 0x90,
			    0x84, 0x00, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0, 0x74, 0x1a, 0x8b, 0x0d, 0x88, 0xaf,
			    0xa0, 0x10, 0x8b, 0x01, 0x8b, 0x90, 0x0c, 0x01, 0x00, 0x00, 0xff, 0xd2, 0x84, 0xc0,
			    0x75, 0x06, 0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3, 0x33, 0xc0, 0xc3 };

			// CHudChat::MsgFunc_SayText2, 0x10138000.
			static constexpr std::uint8_t say_text2[]{ 0x55, 0x8b, 0xec, 0x81, 0xec, 0x04, 0x0f, 0x00, 0x00,
			                                           0x53, 0x56, 0x8b, 0x75, 0x08, 0x89, 0x4d, 0xfc, 0x8b,
			                                           0x4e, 0x14, 0x57, 0x83, 0xf9, 0x08, 0x7c, 0x60 };

			return matches_recorded( game.coop_score_should_draw, should_draw, sizeof( should_draw ) ) &&
			       matches_recorded( game.chat_say_text2, say_text2, sizeof( say_text2 ) );
		}

		// the same two in client.so.
		bool coop_hud_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the ShouldDraw copy at 0xd29eb0 and the 13 bytes after
			// it, and MsgFunc_SayText2 at 0xb294f0.
			static constexpr std::uint8_t linux_should_draw[]{
			    0xa1, 0x30, 0xc4, 0x95, 0x01, 0x85, 0xc0, 0x74, 0x3f, 0x83, 0xec, 0x18, 0x8b, 0x10, 0x50, 0xff, 0x92,
			    0x88, 0x00, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x84, 0xc0, 0x75, 0x0c, 0x31, 0xc0, 0x83, 0xc4, 0x0c, 0xc3,
			    0x8d, 0xb6, 0x00, 0x00, 0x00, 0x00, 0xa1, 0x58, 0xae, 0x8f, 0x01, 0x83, 0xec, 0x0c, 0x8b, 0x10, 0x50,
			    0xff, 0x92, 0x10, 0x01, 0x00, 0x00, 0x83, 0xc4, 0x10, 0x83, 0xf0, 0x01, 0x83, 0xc4, 0x0c, 0xc3, 0x8d,
			    0x74, 0x26, 0x00, 0x90, 0x31, 0xc0, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x90, 0x53, 0x83, 0xec, 0x20 };
			static constexpr std::uint8_t linux_say_text2[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0x1c, 0x1b, 0x00, 0x00, 0x8b, 0x9c, 0x24, 0x34,
			    0x1b, 0x00, 0x00, 0x8b, 0x43, 0x14, 0x8b, 0x53, 0x10, 0x83, 0xf8, 0x07, 0x89, 0x54,
			    0x24, 0x04, 0x0f, 0x8f, 0x6c, 0x01, 0x00, 0x00, 0x8b, 0x73, 0x1c, 0x8b, 0x4b, 0x18 };
			return matches_recorded( game.coop_score_should_draw, linux_should_draw, sizeof( linux_should_draw ) ) &&
			       matches_recorded( game.chat_say_text2, linux_say_text2, sizeof( linux_say_text2 ) );
		}

		// the coop score and chat signatures against both clients (docs/re/coop_hud.md); both rows are on by default,
		// allowed in runs and served by Fixes.
		bool test_coop_hud( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// exactly one OS's bytes match.
			const bool on_windows = coop_hud_on_windows( game );
			const bool on_linux   = coop_hud_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the two rows.
			for( const feature_t which : { feature_t::hide_coop_score, feature_t::hide_sar_chat } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || !fixes_row( static_cast< std::size_t >( which ) ) )
					return false;
			}

			return true;
		}

		// -- settings rows --

		// every feature is there.
		bool every_feature( void*, feature_t ) {
			return true;
		}

		// the client is in a run.
		run_mode_t in_a_run( void* ) {
			return run_mode_t::run;
		}

		// the settings rows' way to a test's client.
		settings::FeatureSettings::sources_t row_sources(
		    void* context, decltype( settings::FeatureSettings::sources_t::m_apply ) apply ) {
			settings::FeatureSettings::sources_t sources{ };
			sources.m_context   = context;
			sources.m_apply     = apply;
			sources.m_available = &every_feature;

			return sources;
		}

		// what the stock timer's row told the client.
		struct timer_client_t {
			int value{ -1 };
			int applied{ };
		};

		// keeps the stock timer row's value and counts the switches.
		void apply_stock_timer( void* context, feature_t which, int value, bool ) {
			if( which != feature_t::stock_cm_timer )
				return;

			auto& self = *static_cast< timer_client_t* >( context );
			self.value = value;
			++self.applied;
		}

		// off at first, and each switch reaches the client.
		bool stock_timer_switches( Config& config, settings::FeatureSettings& rows, const timer_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_stock_cm_timer" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, "Timer" ) == 0 &&
			       std::strcmp( info->m_label, "Game's challenge mode timer" ) == 0 && !config.toggle( setting ) &&
			       client.value == 0 && client.applied == 1 ) )
				return false;

			// on and off again.
			settings::SettingsModel model( config );
			model.set_row_state( &settings::FeatureSettings::row_state, &rows );

			return model.toggle( setting ) && config.toggle( setting ) && client.value == 1 &&
			       model.toggle( setting ) && !config.toggle( setting ) && client.value == 0 && client.applied == 3;
		}

		// the settings row, against a client of its own.
		bool stock_timer_row_switches( ) {
			timer_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_stock_timer );
			sources.m_mode                               = &in_a_run;

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && stock_timer_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the signature against both clients (docs/re/cm_hud.md). the row is off by default, under Timer; switching it
		// reaches the client, and the hooked test keeps the game's yes only while it is on.
		bool test_stock_cm_timer( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// CHUDChallengeStats::ShouldDraw, 0x103b1b40, whole.
			static constexpr std::uint8_t should_draw[]{ 0x56, 0x8b, 0xf1, 0xe8, 0x68, 0xfe, 0xff, 0xff,
			                                             0x84, 0xc0, 0x74, 0x08, 0x8b, 0xce, 0x5e, 0xe9,
			                                             0x5c, 0xea, 0xd7, 0xff, 0x32, 0xc0, 0x5e, 0xc3 };

			// client.so: CHUDChallengeStats::ShouldDraw at 0xd26100 and the 4
			// bytes after it.
			static constexpr std::uint8_t linux_should_draw[]{
			    0x53, 0x83, 0xec, 0x14, 0x8b, 0x5c, 0x24, 0x1c, 0x53, 0xe8, 0x12, 0xfa, 0xff, 0xff, 0x83, 0xc4, 0x10,
			    0x84, 0xc0, 0x75, 0x0b, 0x83, 0xc4, 0x08, 0x31, 0xc0, 0x5b, 0xc3, 0x8d, 0x74, 0x26, 0x00, 0x89, 0x5c,
			    0x24, 0x10, 0x83, 0xc4, 0x08, 0x5b, 0xe9, 0xd3, 0x3e, 0xdf, 0xff, 0x66, 0x90, 0x90, 0xb8 };

			// exactly one OS's bytes match.
			if( matches_recorded( game.cm_stats_should_draw, should_draw, sizeof( should_draw ) ) ==
			    matches_recorded( game.cm_stats_should_draw, linux_should_draw, sizeof( linux_should_draw ) ) )
				return false;

			// the row: off by default, a fix.
			const auto  index = static_cast< std::size_t >( feature_t::stock_cm_timer );
			const auto& row   = feature_info( feature_t::stock_cm_timer );
			if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::client || !fixes_row( index ) || default_features( )[ index ] != 0 )
				return false;

			// drawn only when the game says yes and the row is on.
			if( StockCmTimer::draws( false, true ) || !StockCmTimer::draws( true, true ) ||
			    StockCmTimer::draws( true, false ) || StockCmTimer::draws( false, false ) )
				return false;

			return stock_timer_row_switches( );
		}

		// the Windows client's two signatures and prologues.
		bool ugc_on_windows( const game::fixes_signatures_t& game ) {
			// the workshop manager's update at 0x10416e60, whole.
			static constexpr std::uint8_t update[]{ 0x56, 0x8b, 0xf1, 0x80, 0xbe, 0x44, 0x01, 0x00, 0x00, 0x00,
			                                        0x75, 0x0b, 0x8d, 0x8e, 0x10, 0x01, 0x00, 0x00, 0xe8, 0x49,
			                                        0xea, 0xff, 0xff, 0x8d, 0x4e, 0x70, 0x5e, 0xe9 };

			// the finished handler at 0x10416100, up to its GetUGCDetails slot.
			static constexpr std::uint8_t finished[]{
			    0x55, 0x8b, 0xec, 0x81, 0xec, 0x20, 0x02, 0x00, 0x00, 0x80, 0x7d, 0x0c, 0x00, 0x56, 0x57, 0x8b,
			    0x7d, 0x08, 0x8b, 0xf1, 0x0f, 0x85, 0xf9, 0x02, 0x00, 0x00, 0x83, 0x3f, 0x01, 0x0f, 0x85, 0xf0,
			    0x02, 0x00, 0x00, 0xa1, 0xc0, 0xb0, 0x92, 0x10, 0x53, 0x33, 0xdb, 0xc7, 0x45, 0x0c, 0xff, 0xff,
			    0xff, 0xff, 0x89, 0x5d, 0xec, 0x89, 0x5d, 0xf0, 0x3b, 0xc3, 0x74, 0x08, 0x8b, 0x48, 0x28, 0x89,
			    0x4d, 0xfc, 0xeb, 0x05, 0x89, 0x5d, 0xfc, 0x8b, 0xcb, 0x8b, 0x01, 0x8b, 0x40, 0x68 };
			return matches_recorded( game.ugc_workshop_update, update, sizeof( update ) ) &&
			       game.ugc_workshop_update_prologue == 10 &&
			       matches_recorded( game.ugc_download_finished, finished, sizeof( finished ) ) &&
			       game.ugc_download_finished_prologue == 9;
		}

		// the same in client.so.
		bool ugc_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the update at 0x8f6e70, whole, and the finished
			// handler at 0x8f6540, up to its GetUGCDetails call.
			static constexpr std::uint8_t linux_update[]{
			    0x53, 0x83, 0xec, 0x08, 0x8b, 0x5c, 0x24, 0x10, 0x80, 0xbb, 0x44, 0x01, 0x00, 0x00, 0x00, 0x75,
			    0x12, 0x8d, 0x83, 0x10, 0x01, 0x00, 0x00, 0x83, 0xec, 0x0c, 0x50, 0xe8, 0x50, 0xa7, 0xff, 0xff,
			    0x83, 0xc4, 0x10, 0x83, 0xc3, 0x74, 0x89, 0x5c, 0x24, 0x10, 0x83, 0xc4, 0x08, 0x5b, 0xe9 };
			static constexpr std::uint8_t linux_finished[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0x2c, 0x01, 0x00, 0x00, 0x8b, 0x84, 0x24, 0x44, 0x01, 0x00,
			    0x00, 0x80, 0xbc, 0x24, 0x48, 0x01, 0x00, 0x00, 0x00, 0x8b, 0x9c, 0x24, 0x40, 0x01, 0x00, 0x00,
			    0x8b, 0x00, 0x0f, 0x85, 0x58, 0x01, 0x00, 0x00, 0x83, 0xf8, 0x01, 0x0f, 0x85, 0x4f, 0x01, 0x00,
			    0x00, 0x8b, 0x35, 0xbc, 0xb5, 0x8a, 0x01, 0xc7, 0x44, 0x24, 0x10, 0xff, 0xff, 0xff, 0xff, 0xc7,
			    0x44, 0x24, 0x14, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x44, 0x24, 0x18, 0x00, 0x00, 0x00, 0x00, 0x85,
			    0xf6, 0x74, 0x03, 0x8b, 0x76, 0x28, 0x83, 0xec, 0x04, 0x8b, 0x06, 0x8d, 0x4c, 0x24, 0x18, 0x51,
			    0x8d, 0x4c, 0x24, 0x18, 0x51, 0x8d, 0x4c, 0x24, 0x18, 0x51, 0x8d, 0x4c, 0x24, 0x18, 0x51, 0xff,
			    0xb3, 0x90, 0x03, 0x00, 0x00, 0xff, 0xb3, 0x8c, 0x03, 0x00, 0x00, 0x56, 0xff, 0x50, 0x68 };

			return matches_recorded( game.ugc_workshop_update, linux_update, sizeof( linux_update ) ) &&
			       game.ugc_workshop_update_prologue == 8 &&
			       matches_recorded( game.ugc_download_finished, linux_finished, sizeof( linux_finished ) ) &&
			       game.ugc_download_finished_prologue == 10;
		}

		// the two signatures against both clients (docs/re/steam_ugc.md); the row is on by default, allowed in runs and
		// served by Fixes.
		bool test_ugc_download_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// exactly one OS's bytes and prologues match.
			const bool on_windows = ugc_on_windows( game );
			const bool on_linux   = ugc_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the row.
			const auto& row = feature_info( feature_t::ugc_download_guard );
			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::ugc_download_guard ) );
		}

		// the paused update wins over the finished handler, which only drops downloads in the fallback, with the row
		// on, and leaves one Steam already failed to the game; p2sr_status names the mode.
		bool test_ugc_download_guard( ) {
			// which mode wins.
			if( ugc_guard_mode( true, false ) != ugc_guard_mode_t::paused ||
			    ugc_guard_mode( true, true ) != ugc_guard_mode_t::paused ||
			    ugc_guard_mode( false, true ) != ugc_guard_mode_t::dropped ||
			    ugc_guard_mode( false, false ) != ugc_guard_mode_t::off )
				return false;

			// which finished downloads are dropped.
			if( !ugc_drop_finished( ugc_guard_mode_t::dropped, true, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::dropped, false, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::dropped, true, true ) ||
			    ugc_drop_finished( ugc_guard_mode_t::paused, true, false ) ||
			    ugc_drop_finished( ugc_guard_mode_t::off, true, false ) )
				return false;

			// what p2sr_status says per mode.
			char text[ 64 ]{ };
			ugc_guard_status( ugc_guard_mode_t::paused, 0, text, sizeof( text ) );

			if( std::strcmp( text, "workshop sync paused, nothing downloads" ) != 0 )
				return false;

			ugc_guard_status( ugc_guard_mode_t::dropped, 3, text, sizeof( text ) );

			if( std::strcmp( text, "fallback, 3 finished downloads dropped unread" ) != 0 )
				return false;

			ugc_guard_status( ugc_guard_mode_t::off, 0, text, sizeof( text ) );
			return text[ 0 ] == '\0';
		}

		// the help format's patch, on a copy of the game's text: a long description prints whole, a short one as
		// before, and the bytes come back.
		bool test_help_text( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			static constexpr char           stock[]{ "%-80s - %.80s\n" };
			char                            format[ sizeof( stock ) ];
			std::memcpy( format, stock, sizeof( stock ) );
			std::vector< std::uint8_t > original, patched;

			if( !matches_recorded( game.help_format, reinterpret_cast< const std::uint8_t* >( format ),
			                       sizeof( format ) ) ||
			    !signature_patch( game.help_format, game.help_format_text, game.help_format_full, original, patched ) )
				return false;

			// patched: a short line prints as before, a long one whole.
			const std::string long_help( 200, 'x' );
			char              before[ 400 ], after[ 400 ];
			std::snprintf( before, sizeof( before ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );
			BytePatch patch;

			if( !patch.install( format + game.help_format_text, original, patched ) )
				return false;

			std::snprintf( after, sizeof( after ), format, "\"sv_cheats\" = \"0\"", "Allow cheats on server" );

			if( std::strcmp( before, after ) != 0 )
				return false;

			std::snprintf( after, sizeof( after ), format, "name", long_help.c_str( ) );

			if( std::string{ after } != "name" + std::string( 76, ' ' ) + " - " + long_help + "\n" )
				return false;

			// the bytes come back; outside the game nothing installs.
			HelpText fix;
			return patch.remove( ) && std::memcmp( format, stock, sizeof( stock ) ) == 0 &&
			       !fix.install( portal2_modules_t{ } );
		}

		// C_BaseViewModel::CalcViewModelLag, 0x100512d0, up to its first
		// m_vecLastFacing read.
		constexpr std::uint8_t recorded_view_model_lag[]{
		    0x53, 0x8b, 0xdc, 0x83, 0xec, 0x08, 0x83, 0xe4, 0xf0, 0x83, 0xc4, 0x04, 0x55, 0x8b, 0x6b, 0x04,
		    0x89, 0x6c, 0x24, 0x04, 0x8b, 0xec, 0x83, 0xec, 0x1c, 0x56, 0x6a, 0x00, 0x6a, 0x00, 0x8d, 0x45,
		    0xf4, 0x8b, 0xf1, 0x8b, 0x4b, 0x0c, 0x50, 0x51, 0xe8, 0x53, 0x50, 0x53, 0x00, 0x8b, 0x15, 0x7c,
		    0xa3, 0x92, 0x10, 0xf3, 0x0f, 0x10, 0x42, 0x10, 0x83, 0xc4, 0x10, 0x0f, 0x2e, 0x05, 0xa0, 0x90,
		    0x73, 0x10, 0x9f, 0xf6, 0xc4, 0x44, 0x0f, 0x8b, 0x83, 0x01, 0x00, 0x00, 0xf3, 0x0f, 0x10, 0x6d,
		    0xf8, 0xf3, 0x0f, 0x10, 0x75, 0xfc, 0xf3, 0x0f, 0x5c, 0xae, 0xbc, 0x0d, 0x00, 0x00 };

		// the Windows modules' patch, prologue, offsets and slots.
		bool view_model_on_windows( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// CClientShadowMgr::AddShadowToReceiver, 0x100f1230.
			static constexpr std::uint8_t receiver[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x57, 0x0f, 0xb7, 0x7d,
			                                          0x08, 0x69, 0xff, 0x14, 0x01, 0x00, 0x00, 0x03, 0x79, 0x2c };

			// CBasePlayer::CreateViewModel, 0x101eae70 in server.dll, up to
			// the "viewmodel" push.
			static constexpr std::uint8_t create[]{
			    0x55, 0x8b, 0xec, 0x53, 0x8b, 0x5d, 0x08, 0x57, 0x8b, 0xf9, 0x8b, 0x84, 0x9f, 0x04, 0x0e, 0x00,
			    0x00, 0x83, 0xf8, 0xff, 0x74, 0x22, 0x8b, 0x15, 0xf8, 0x39, 0x73, 0x10, 0x8b, 0xc8, 0x81, 0xe1,
			    0xff, 0xff, 0x00, 0x00, 0x8d, 0x0c, 0x49, 0x8d, 0x4c, 0xca, 0x04, 0xc1, 0xe8, 0x10, 0x39, 0x41,
			    0x04, 0x75, 0x05, 0x83, 0x39, 0x00, 0x75, 0x7e, 0x56, 0x6a, 0x01, 0x6a, 0xff, 0x68, 0xcc };

			std::vector< std::uint8_t > original, patched;

			// push ebp; mov ebp, esp; push ecx; push ebx; push esi; push edi.
			// mov eax, [edi + ebx*4 + 0xe04] at 10; mov edx, [0x107339f8] at 22.
			return signature_patch( game.view_model_lag, 0, game.view_model_lag_return, original, patched ) &&
			       original == std::vector< std::uint8_t >{ 0x53, 0x8b, 0xdc } &&
			       patched == std::vector< std::uint8_t >{ 0xc2, 0x0c, 0x00 } &&
			       matches_recorded( game.shadow_add_to_receiver, receiver, sizeof( receiver ) ) &&
			       game.shadow_add_to_receiver_prologue == 7 &&
			       game.shadow_add_to_receiver_prologue >= Detour::min_prologue &&
			       matches_recorded( game.player_create_view_model, create, sizeof( create ) ) &&
			       Address( create ).at< std::int32_t >( game.xref_player_view_models ) == 0xe04 &&
			       create[ game.xref_server_entity_list - 2 ] == 0x8b &&
			       create[ game.xref_server_entity_list - 1 ] == 0x15 &&
			       Address( create ).at< std::uint32_t >( game.xref_server_entity_list ) == 0x107339f8u &&
			       engine.player_view_model == 0xe04 && engine.player_active_weapon == 0x85c &&
			       engine.weapon_set_view_model_slot == 255;
		}

		// the same in client.so and server.so.
		bool view_model_on_linux( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// client.so: CalcViewModelLag at 0x79aa60, up to its first
			// m_vecLastFacing read; AddShadowToReceiver at 0x962420. server.so:
			// CreateViewModel at 0x9262d0, whole up to the jump to its helper.
			static constexpr std::uint8_t linux_lag[]{
			    0x56, 0x53, 0x83, 0xec, 0x24, 0x8b, 0x74, 0x24, 0x30, 0x8b, 0x5c, 0x24, 0x34, 0x6a, 0x00,
			    0x6a, 0x00, 0x8d, 0x44, 0x24, 0x1c, 0x50, 0xff, 0x74, 0x24, 0x44, 0xe8, 0x71, 0xb5, 0x69,
			    0x00, 0xa1, 0x50, 0xb5, 0x8a, 0x01, 0x83, 0xc4, 0x10, 0x66, 0x0f, 0xef, 0xc9, 0xf3, 0x0f,
			    0x10, 0x40, 0x10, 0x0f, 0x2e, 0xc1, 0x7a, 0x0b, 0x0f, 0x2f, 0xc1, 0x75, 0x06, 0x83, 0xc4,
			    0x24, 0x5b, 0x5e, 0xc3, 0xf3, 0x0f, 0x10, 0x64, 0x24, 0x18, 0xf3, 0x0f, 0x10, 0x74, 0x24,
			    0x14, 0x0f, 0x28, 0xd4, 0xf3, 0x0f, 0x10, 0xae, 0xa0, 0x0d, 0x00, 0x00 };
			static constexpr std::uint8_t linux_receiver[]{ 0x55, 0x89, 0xe5, 0x57, 0x56, 0x53, 0x83, 0xec, 0x44, 0x8b,
			                                                0x45, 0x0c, 0x8b, 0x5d, 0x08, 0x8b, 0x55, 0x14, 0x8b, 0x75,
			                                                0x10, 0x89, 0x45, 0xc8, 0x0f, 0xb7, 0xc0, 0x8b, 0x7b, 0x2c,
			                                                0x89, 0x45, 0xd4, 0x69, 0xc0, 0x14, 0x01, 0x00, 0x00 };
			static constexpr std::uint8_t linux_create[]{
			    0x56, 0x8b, 0x35, 0x9c, 0x0d, 0x1b, 0x01, 0x53, 0x8b, 0x4c, 0x24, 0x0c, 0x8b, 0x5c,
			    0x24, 0x10, 0x8b, 0x84, 0x99, 0x1c, 0x0e, 0x00, 0x00, 0x83, 0xf8, 0xff, 0x74, 0x24,
			    0x0f, 0xb7, 0xd0, 0xc1, 0xe8, 0x10, 0x8d, 0x14, 0x52, 0x8d, 0x14, 0xd6, 0x39, 0x42,
			    0x08, 0x75, 0x13, 0x8b, 0x42, 0x04, 0x85, 0xc0, 0x74, 0x0c, 0x5b, 0x5e, 0xc3 };

			std::vector< std::uint8_t > original, patched;

			// push esi becomes ret. push ebp; mov ebp, esp; push edi; push esi;
			// push ebx. mov eax, [ecx + ebx*4 + 0xe1c] at 16; mov esi,
			// [0x11b0d9c] at 1.
			return matches_recorded( game.view_model_lag, linux_lag, sizeof( linux_lag ) ) &&
			       signature_patch( game.view_model_lag, 0, game.view_model_lag_return, original, patched ) &&
			       original == std::vector< std::uint8_t >{ 0x56 } && patched == std::vector< std::uint8_t >{ 0xc3 } &&
			       matches_recorded( game.shadow_add_to_receiver, linux_receiver, sizeof( linux_receiver ) ) &&
			       game.shadow_add_to_receiver_prologue == 6 &&
			       game.shadow_add_to_receiver_prologue >= Detour::min_prologue &&
			       matches_recorded( game.player_create_view_model, linux_create, sizeof( linux_create ) ) &&
			       Address( linux_create ).at< std::int32_t >( game.xref_player_view_models ) == 0xe1c &&
			       linux_create[ game.xref_server_entity_list - 2 ] == 0x8b &&
			       linux_create[ game.xref_server_entity_list - 1 ] == 0x35 &&
			       Address( linux_create ).at< std::uint32_t >( game.xref_server_entity_list ) == 0x11b0d9cu &&
			       engine.player_view_model == 0xe1c && engine.player_active_weapon == 0x874 &&
			       engine.weapon_set_view_model_slot == 256;
		}

		// the three signatures against the client and server modules of both builds (docs/re/viewmodel.md).
		bool test_viewmodel_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );

			// the model name lookup is the slot after the index one.
			if( engine.model_info_get_model_name_slot != engine.model_info_get_model_index_slot + 1 )
				return false;

			// the entity list's address is read with mov reg, [address] on
			// both: 8B 15 on Windows, 8B 35 on Linux.
			// the Windows bytes, or else the Linux ones.
			if( matches_recorded( game.view_model_lag, recorded_view_model_lag, sizeof( recorded_view_model_lag ) ) )
				return view_model_on_windows( game, engine );

			return view_model_on_linux( game, engine );
		}

		// a small deterministic random source for the raw mouse model.
		struct mouse_random_t {
			std::uint32_t m_state;

			std::uint32_t next( std::uint32_t below ) noexcept {
				m_state = m_state * 1664525u + 1013904223u;
				return ( m_state >> 8 ) % below;
			}
		};

		// one run of reports, polls and reads through the game's own path and through the raw mouse thread's.
		struct mouse_stream_t {
			mouse_random_t m_random;
			bool           m_late_batches{ };  // some batches end only after the poll

			// stock: the input system's sums, and the reports waiting for the pump.
			std::int32_t  m_stock_x{ 7 };
			std::int32_t  m_stock_y{ -3 };
			std::uint32_t m_queued_x{ };
			std::uint32_t m_queued_y{ };

			// thread: the same leftover sums, the thread's shared sums and the latch, and the batch it is reading.
			std::int32_t       m_game_x{ 7 };
			std::int32_t       m_game_y{ -3 };
			os::RawMouseDeltas m_pending;
			RawMouseLatch      m_latch;
			std::uint32_t      m_batch_x{ };
			std::uint32_t      m_batch_y{ };

			// what was reported, what came late and what the reads handed out.
			std::uint64_t m_total_x{ };
			std::uint64_t m_late_x{ };
			std::uint64_t m_read_x{ };

			void end_batch( ) {
				m_pending.add( static_cast< std::int32_t >( m_batch_x ), static_cast< std::int32_t >( m_batch_y ) );
				m_batch_x = m_batch_y = 0;
			}

			// a report: big ones too, so the sums wrap.
			void report( ) {
				const std::int32_t x = m_random.next( 8 ) == 0
				                           ? static_cast< std::int32_t >( m_random.next( 0x7fffffff ) )
				                           : static_cast< std::int32_t >( m_random.next( 200 ) ) - 100;
				const std::int32_t y = static_cast< std::int32_t >( m_random.next( 200 ) ) - 100;
				m_queued_x += static_cast< std::uint32_t >( x );
				m_queued_y += static_cast< std::uint32_t >( y );
				m_batch_x += static_cast< std::uint32_t >( x );
				m_batch_y += static_cast< std::uint32_t >( y );
				m_total_x += static_cast< std::uint32_t >( x );

				// the thread ends a batch whenever it likes.
				if( m_random.next( 3 ) == 0 )
					end_batch( );
			}

			// PollInputState: the stock pump handles what is queued; the thread has read everything before the poll,
			// unless this run tests batches that arrive late.
			void poll( ) {
				m_stock_x  = static_cast< std::int32_t >( static_cast< std::uint32_t >( m_stock_x ) + m_queued_x );
				m_stock_y  = static_cast< std::int32_t >( static_cast< std::uint32_t >( m_stock_y ) + m_queued_y );
				m_queued_x = m_queued_y = 0;

				if( !m_late_batches || m_random.next( 2 ) == 0 )
					end_batch( );
				else
					m_late_x += m_batch_x != 0;

				m_latch.latch( m_pending );
			}

			// the getter: both paths give the same, unless a batch may be late.
			bool read( ) {
				int x    = m_game_x;
				int y    = m_game_y;
				m_game_x = m_game_y = 0;
				m_latch.read( x, y );
				m_read_x += static_cast< std::uint32_t >( x );

				if( !m_late_batches && ( x != m_stock_x || y != m_stock_y ) )
					return false;

				m_stock_x = m_stock_y = 0;
				return true;
			}

			// what is left: the last poll and read hand out everything.
			bool drains( ) {
				end_batch( );
				m_latch.latch( m_pending );
				int x{ };
				int y{ };
				m_latch.read( x, y );
				m_read_x += static_cast< std::uint32_t >( x );

				return !( !m_latch.empty( ) ||
				          static_cast< std::uint32_t >( m_read_x ) != static_cast< std::uint32_t >( m_total_x + 7 ) ||
				          ( m_late_batches && m_late_x == 0 ) );
			}
		};

		// the raw mouse thread gives the same deltas at every read as the game's own path without it, over a random
		// stream of reports, polls and reads with wrapping deltas. a batch read only after a poll moves to the next one
		// whole: nothing is lost or counted twice.
		bool test_raw_mouse_equality( ) {
			for( std::uint32_t seed = 1; seed <= 64; ++seed ) {
				mouse_stream_t stream{ { seed }, seed % 2 == 0 };

				for( int step = 0; step < 4000; ++step ) {
					const std::uint32_t what = stream.m_random.next( 10 );
					if( what < 6 )
						stream.report( );

					else if( what < 8 )
						stream.poll( );

					else if( !stream.read( ) )
						return false;
				}

				if( !stream.drains( ) )
					return false;
			}

			return true;
		}

		// a read the game drops (it takes the mouse after a load, or clears it
		// while leaving a level) empties the sums and leaves the divider's
		// carry alone; the same read, not dropped, moves it.
		bool test_dropped_mouse_read( ) {
			for( const bool dropped : { true, false } ) {
				// a read with counts waiting, dropped or not.
				os::RawMouseDeltas pending;
				RawMouseLatch      latch;
				CountDivider       divider;
				divider.set( 100, 60 );
				pending.add( 30, -20 );
				latch.latch( pending );
				int x{ 10 };  // the game's own sums
				int y{ -5 };
				hand_out_mouse_read( latch, divider, x, y, dropped );

				if( !latch.empty( ) || divider.carry_x( ) != ( dropped ? 0 : 40 ) ||
				    divider.carry_y( ) != ( dropped ? 0 : -25 ) )
					return false;

				// the next read that turns the view: 45 counts is within half a
				// bin of the middle, and past it only after the 40 above.
				x = 45;
				y = 0;
				hand_out_mouse_read( latch, divider, x, y, false );

				if( x != ( dropped ? 0 : 1 ) || y != 0 )
					return false;
			}

			return true;
		}

		// the counts x, y come out of the divider as want_x, want_y.
		bool reads_as( CountDivider& divider, int x, int y, int want_x, int want_y ) {
			divider.apply( x, y );
			return x == want_x && y == want_y;
		}

		// the bin of n raw counts a net total is in, the hand starting mid-bin.
		std::int64_t bin_of( std::int64_t total, std::int64_t n ) {
			const std::int64_t shifted = total + n / 2;
			return shifted >= 0 ? shifted / n : -( ( -shifted + n - 1 ) / n );
		}

		// one read's sum: mostly small, now and then one that wraps.
		int random_counts( mouse_random_t& random ) {
			if( random.next( 16 ) == 0 )
				return static_cast< int >( random.next( 0x7fffffff ) ) * ( random.next( 2 ) ? 1 : -1 );

			return static_cast< int >( random.next( 2000 ) ) - 1000;
		}

		// a random stream: every raw count is handed out or carried on each axis, and the carry stays below n, across
		// sums that wrap.
		bool divider_keeps_every_count( std::uint32_t seed ) {
			mouse_random_t random{ seed };
			CountDivider   stream;
			std::int64_t   left_x{ };  // raw counts not handed out as n each
			std::int64_t   left_y{ };
			std::int64_t   total_x{ };  // net raw counts since set( )
			std::int64_t   total_y{ };
			std::int64_t   given_x{ };  // net game counts since set( )
			std::int64_t   given_y{ };

			// reads of random sums, with the divider changed now and then.
			for( int step = 0; step < 4000; ++step ) {
				if( random.next( 20 ) == 0 ) {
					left_x  = 0;
					left_y  = 0;
					total_x = 0;
					total_y = 0;
					given_x = 0;
					given_y = 0;
					stream.set( random.next( 3 ) == 0 ? 1 : random.next( 3000 ),
					            random.next( 3 ) == 0 ? 1 : random.next( 3000 ) );
				}
				else {
					const int x = random_counts( random );
					const int y = random_counts( random );
					int       read_x{ x };
					int       read_y{ y };
					stream.apply( read_x, read_y );
					const std::int64_t nx = stream.divider_x( );
					const std::int64_t ny = stream.divider_y( );
					left_x += x - static_cast< std::int64_t >( read_x ) * nx;
					left_y += y - static_cast< std::int64_t >( read_y ) * ny;
					total_x += x;
					total_y += y;
					given_x += read_x;
					given_y += read_y;

					if( ( nx != 1 && given_x != bin_of( total_x, nx ) ) ||
					    ( ny != 1 && given_y != bin_of( total_y, ny ) ) )
						return false;

					if( stream.carry_x( ) >= nx || stream.carry_x( ) <= -nx || stream.carry_y( ) >= ny ||
					    stream.carry_y( ) <= -ny )
						return false;
				}

				if( left_x != stream.carry_x( ) || left_y != stream.carry_y( ) )
					return false;
			}

			return true;
		}

		// one divider on both axes: bins, reversals and the way back.
		bool divider_bins_hold( CountDivider& divider ) {
			// 500: half a bin, 250 raw counts, either way to the first count;
			// each next one 500 further.
			divider.set( 500, 500 );

			if( !reads_as( divider, 249, -250, 0, 0 ) || !reads_as( divider, 1, -1, 1, -1 ) ||
			    divider.carry_x( ) != -250 || divider.carry_y( ) != 249 || !reads_as( divider, 499, 0, 0, 0 ) ||
			    !reads_as( divider, 1, 0, 1, 0 ) )
				return false;

			// a reversal inside one read counts as across two: 800 then -300 is 500.
			divider.set( 500, 500 );

			if( !reads_as( divider, 800, 0, 2, 0 ) || !reads_as( divider, -300, 0, -1, 0 ) )
				return false;

			divider.set( 500, 500 );

			if( !reads_as( divider, 500, 0, 1, 0 ) )
				return false;

			// back where it started: every count back.
			divider.set( 500, 500 );

			if( !reads_as( divider, 1000, 7, 2, 0 ) || !reads_as( divider, -1000, -7, -2, 0 ) || divider.carry_x( ) )
				return false;

			return true;
		}

		// the count divider (viewsnaps): at 1 1 the sums pass untouched; at n it is a coarser sensor, with the hand in
		// the middle of a bin at set( ): the game counts floor( ( total + n / 2 ) / n ) of the net raw counts, per
		// axis.
		bool test_count_divider( ) {
			CountDivider divider;

			// 1 1: untouched, wrapped sums too.
			for( const int counts : { 0, 1, -1, 12345, INT32_MAX, INT32_MIN } ) {
				int x = counts;
				int y = counts;
				divider.apply( x, y );

				if( x != counts || y != counts )
					return false;
			}

			if( !divider_bins_hold( divider ) )
				return false;

			// per axis: 2045 on x, 1328 on y; an axis at 1 passes its counts
			// (wrap and all) while the other divides.
			divider.set( 2045, 1328 );

			if( divider.divider_x( ) != 2045 || divider.divider_y( ) != 1328 ||
			    !reads_as( divider, 1022, -664, 0, 0 ) || !reads_as( divider, 1, -1, 1, -1 ) )
				return false;

			divider.set( 1, 7 );

			if( !reads_as( divider, INT32_MIN, 3, INT32_MIN, 0 ) || !reads_as( divider, INT32_MAX, 1, INT32_MAX, 1 ) ||
			    divider.carry_y( ) != -3 )
				return false;

			divider.set( 0, 0 );

			if( divider.divider_x( ) != 1 || !reads_as( divider, 5, -3, 5, -3 ) )
				return false;

			// a random stream of reads, over several seeds.
			for( std::uint32_t seed = 1; seed <= 32; ++seed ) {
				if( !divider_keeps_every_count( seed ) )
					return false;
			}

			return true;
		}

		// the four virtuals at their starts (docs/re/raw_mouse.md); Windows has no GetMouseDelta signature.
		bool raw_mouse_on_windows( const game::platform_signatures_t& ported ) {
			static constexpr std::uint8_t attached_window[]{ 0x8b, 0x81, 0x90, 0x09, 0x00, 0x00, 0xc3 };
			static constexpr std::uint8_t set_cursor_icon[]{ 0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x50, 0x89,
			                                                 0x81, 0x60, 0x3e, 0x00, 0x00, 0xff, 0x15 };
			static constexpr std::uint8_t set_mouse_capture[]{ 0x55, 0x8b, 0xec, 0x56, 0x8b, 0x75, 0x08, 0x57,
			                                                   0x8b, 0xf9, 0x39, 0xb7, 0xc4, 0x3d, 0x00, 0x00 };
			static constexpr std::uint8_t accumulators[]{ 0x55, 0x8b, 0xec, 0x8b, 0x81, 0xbc, 0x3d, 0x00, 0x00, 0x8b,
			                                              0x55, 0x08, 0x89, 0x02, 0x8b, 0x81, 0xc0, 0x3d, 0x00, 0x00 };
			return !ported.mouse_delta_code &&
			       matches_recorded( ported.attached_window_code, attached_window, sizeof( attached_window ) ) &&
			       matches_recorded( ported.set_cursor_icon_code, set_cursor_icon, sizeof( set_cursor_icon ) ) &&
			       matches_recorded( ported.set_mouse_capture_code, set_mouse_capture, sizeof( set_mouse_capture ) ) &&
			       matches_recorded( ported.raw_mouse_accumulators_code, accumulators, sizeof( accumulators ) );
		}

		// Linux has GetMouseDelta whole and none of the checks.
		bool raw_mouse_on_linux( const game::platform_signatures_t& ported ) {
			static constexpr std::uint8_t mouse_delta[]{ 0xa1, 0xf4, 0x6f, 0xc3, 0x00, 0x0f, 0xb6, 0x4c,
			                                             0x24, 0x10, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04,
			                                             0x89, 0x4c, 0x24, 0x10, 0xff, 0x62, 0x54 };
			return matches_recorded( ported.mouse_delta_code, mouse_delta, sizeof( mouse_delta ) ) &&
			       !ported.attached_window_code && !ported.set_cursor_icon_code && !ported.set_mouse_capture_code &&
			       !ported.raw_mouse_accumulators_code;
		}

		// the thread takes Windows' legacy mouse messages only while the game holds the mouse for mouse look: captured,
		// no cursor, m_rawinput on. a menu, the console, focus loss or m_rawinput 0 bring them back.
		bool test_raw_mouse_capture( ) {
			// only captured, without a cursor and with m_rawinput on.
			if( !raw_mouse_game_capture( true, true, 1 ) || raw_mouse_game_capture( false, true, 1 ) ||
			    raw_mouse_game_capture( true, false, 1 ) || raw_mouse_game_capture( true, true, 0 ) ||
			    raw_mouse_game_capture( false, false, 0 ) )
				return false;

			// nothing to hook outside the game: install refuses and changes nothing.
			RawMouse mouse;
			mouse.set_enabled( true );

			if( mouse.install( portal2_modules_t{ }, nullptr ) ||
			    mouse.install_mouse_delta( portal2_modules_t{ }, nullptr ) || mouse.installed( ) ||
			    mouse.divider_installed( ) || mouse.running( ) || mouse.reads( ) != 0 )
				return false;

			mouse.set_enabled( false );

			const game::platform_signatures_t& ported = game::portal2_platform_signatures( );

			// exactly one OS's bytes match.
			const bool on_windows = raw_mouse_on_windows( ported );
			const bool on_linux   = raw_mouse_on_linux( ported );

			return on_windows != on_linux;
		}

		// what the raw mouse row told the client.
		struct raw_mouse_client_t {
			int value{ -1 };
		};

		// keeps the raw mouse thread row's value.
		void apply_raw_mouse( void* context, feature_t which, int value, bool ) {
			if( which == feature_t::raw_mouse_thread )
				static_cast< raw_mouse_client_t* >( context )->value = value;
		}

		// on at first, listed under Input, and each switch reaches the client.
		bool raw_mouse_switches( Config& config, settings::FeatureSettings& rows, const raw_mouse_client_t& client ) {
			// the row as it appears.
			const setting_id_t    setting = config.find( "feature_raw_mouse_thread" );
			const setting_info_t* info    = config.info( setting );
			if( !( info && std::strcmp( info->m_section, "Input" ) == 0 &&
			       std::strcmp( info->m_label, "Mouse on its own thread" ) == 0 && config.toggle( setting ) &&
			       client.value == 1 ) )
				return false;

			// allowed in runs: no note under the row.
			char note[ 128 ]{ };
			settings::FeatureSettings::row_state( &rows, setting, note, sizeof( note ) );

			return note[ 0 ] == '\0' && config.set_toggle( setting, false ) && client.value == 0 &&
			       config.set_toggle( setting, true ) && client.value == 1;
		}

		// the settings row, against a client of its own.
		bool raw_mouse_row_switches( ) {
			raw_mouse_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_raw_mouse );

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && raw_mouse_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the row: on by default, allowed in runs, served by Fixes as a performance row and listed under Input.
		bool test_raw_mouse_row( ) {
			const auto& row = feature_info( feature_t::raw_mouse_thread );
			if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
			    row.m_group != feature_group_t::performance ||
			    !fixes_row( static_cast< std::size_t >( feature_t::raw_mouse_thread ) ) ||
			    !performance_row( static_cast< std::size_t >( feature_t::raw_mouse_thread ) ) ||
			    !settings::FeatureSettings::listed( feature_t::raw_mouse_thread ) )
				return false;

			return raw_mouse_row_switches( );
		}

		// the mouse still: yaw kept; pitch kept upright past 15, or tilted under 45; a moved axis or the minimum keeps
		// the game's angle.
		bool unmoved_angles_held( ) {
			// each case is a new angle against the last one.
			float still[ 3 ]{ 89.0f - 0.0002f, 10.0001f, 0.0f };
			hold_unmoved_angles( { 89.0f, 10.0f, 0.0f }, still, 0.0f, 0.0f, true, 15.0f );
			float moved[ 3 ]{ 88.5f, 12.0f, 0.0f };
			hold_unmoved_angles( { 89.0f, 10.0f, 0.0f }, moved, 1.0f, 1.0f, true, 15.0f );
			float tilted[ 3 ]{ 60.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 60.0f, 10.0f, 0.0f }, tilted, 0.0f, 0.0f, false, 15.0f );
			float low[ 3 ]{ 10.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 10.0f, 10.0f, 0.0f }, low, 0.0f, 0.0f, true, 15.0f );
			float low_linux[ 3 ]{ 10.5f, 10.0f, 0.0f };
			hold_unmoved_angles( { 10.0f, 10.0f, 0.0f }, low_linux, 0.0f, 0.0f, true, 0.0f );

			if( still[ 0 ] != 89.0f || still[ 1 ] != 10.0f || moved[ 0 ] != 88.5f || moved[ 1 ] != 12.0f ||
			    tilted[ 0 ] != 60.5f || low[ 0 ] != 10.5f || low_linux[ 0 ] != 10.0f )
				return false;

			return true;
		}

		// both rows are on by default, allowed in runs as SAR's patches are, and listed.
		bool angle_decay_rows_hold( ) {
			for( const feature_t which : { feature_t::no_minor_angle_decay, feature_t::no_small_angle_decay } ) {
				const auto& row = feature_info( which );

				// on by default, allowed in runs as SAR's patches are.
				if( row.m_default != 1 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    !fixes_row( static_cast< std::size_t >( which ) ) || !settings::FeatureSettings::listed( which ) )
					return false;
			}

			return true;
		}

		// ApplyMouse and its arc cosine call in client.dll.
		bool apply_mouse_on_windows( const game::fixes_signatures_t& game ) {
			// C_Paint_Input::ApplyMouse, 0x10389100, through its up vector read,
			// and its arc cosine call's surroundings from 0x103894d9.
			static constexpr std::uint8_t apply[]{ 0x55, 0x8b, 0xec, 0x81, 0xec, 0x98, 0x00, 0x00, 0x00, 0x56, 0x6a,
			                                       0xff, 0x89, 0x4d, 0xfc, 0xe8, 0xec, 0x4b, 0xd0, 0xff, 0x8b, 0xf0,
			                                       0x83, 0xc4, 0x04, 0x85, 0xf6, 0x0f, 0x84, 0xa7, 0x05, 0x00, 0x00,
			                                       0x53, 0x8b, 0xce, 0xe8, 0x47, 0xf3, 0xf1, 0xff, 0xf3, 0x0f, 0x7e,
			                                       0x80, 0xc4, 0x00, 0x00, 0x00, 0x66, 0x0f, 0xd6, 0x45, 0xe4 };
			static constexpr std::uint8_t acos_site[]{
			    0xf3, 0x0f, 0x11, 0x45, 0x0c, 0xd9, 0x45, 0x0c, 0xe8, 0x9a, 0xd1, 0x32, 0x00, 0xd8, 0x0d,
			    0xf0, 0xfd, 0x73, 0x10, 0x8b, 0x0d, 0x24, 0xe8, 0x92, 0x10, 0x8b, 0x11, 0xd8, 0x2d, 0x00,
			    0xfe, 0x73, 0x10, 0x8b, 0x42, 0x4c, 0xd9, 0x5d, 0x0c, 0xff, 0xd0, 0xd8, 0x4d, 0x18 };

			// CHLClient's forwarders to IInput slots 26 to 28, 0x100d12f0,
			// reading the IInput* at 0x1093e7ec.
			static constexpr std::uint8_t forwarders[]{
			    0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x68, 0xff, 0xe2, 0xcc, 0xcc,
			    0xcc, 0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x6c, 0xff, 0xe2, 0xcc,
			    0xcc, 0xcc, 0x8b, 0x0d, 0xec, 0xe7, 0x93, 0x10, 0x8b, 0x01, 0x8b, 0x50, 0x70, 0xff, 0xe2 };

			// the call at 0x103894e1 goes to _CIacos at 0x106b6680.
			return matches_recorded( game.apply_mouse, apply, sizeof( apply ) ) &&
			       matches_recorded( game.apply_mouse_acos, acos_site, sizeof( acos_site ) ) &&
			       x86::movable_prologue( apply, Detour::min_prologue, Detour::max_prologue ) ==
			           game.apply_mouse_prologue &&
			       apply[ game.apply_mouse_local_player_call ] == 0xe8 &&
			       apply[ game.apply_mouse_portal_local_call ] == 0xe8 &&
			       Address( apply ).at< std::int32_t >( game.apply_mouse_portal_local_call + 9 ) ==
			           game.portal_local_up &&
			       Address( acos_site ).add( game.xref_apply_mouse_acos ).call_target( ) ==
			           Address( acos_site ).add( 0x106b6680 - 0x103894d9 ) &&
			       matches_recorded( game.client_input, forwarders, sizeof( forwarders ) ) &&
			       Address( forwarders ).at< std::uint32_t >( game.xref_client_input ) == 0x1093e7ecu &&
			       game.apply_mouse_slot == 56;
		}

		// ApplyMouse in client.so.
		bool apply_mouse_on_linux( const game::fixes_signatures_t& game ) {
			// Linux: ApplyMouse, client.so 0xbe6740, through its up vector
			// read, and CHLClient's forwarders, 0x9372a0, reading the
			// IInput* at 0x18af028. no arc cosine to replace.
			static constexpr std::uint8_t linux_apply[]{
			    0x55, 0x57, 0x56, 0x53, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x8b, 0xb4, 0x24, 0xd4, 0x00,
			    0x00, 0x00, 0x8b, 0xac, 0x24, 0xd8, 0x00, 0x00, 0x00, 0x6a, 0xff, 0xe8, 0x41, 0xda, 0xdd,
			    0xff, 0x83, 0xc4, 0x10, 0x85, 0xc0, 0x0f, 0x84, 0x92, 0x03, 0x00, 0x00, 0x83, 0xec, 0x0c,
			    0x89, 0xc3, 0x50, 0xe8, 0x8b, 0xcf, 0xc9, 0xff, 0x8b, 0x90, 0xc4, 0x00, 0x00, 0x00 };
			static constexpr std::uint8_t linux_forwarders[]{
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x68, 0x66, 0x90,
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x6c, 0x66, 0x90,
			    0xa1, 0x28, 0xf0, 0x8a, 0x01, 0x8b, 0x10, 0x89, 0x44, 0x24, 0x04, 0xff, 0x62, 0x70 };

			return matches_recorded( game.apply_mouse, linux_apply, sizeof( linux_apply ) ) &&
			       x86::movable_prologue( linux_apply, Detour::min_prologue, Detour::max_prologue ) ==
			           game.apply_mouse_prologue &&
			       linux_apply[ game.apply_mouse_local_player_call ] == 0xe8 &&
			       linux_apply[ game.apply_mouse_portal_local_call ] == 0xe8 &&
			       Address( linux_apply ).at< std::int32_t >( game.apply_mouse_portal_local_call + 7 ) ==
			           game.portal_local_up &&
			       matches_recorded( game.client_input, linux_forwarders, sizeof( linux_forwarders ) ) &&
			       Address( linux_forwarders ).at< std::uint32_t >( game.xref_client_input ) == 0x018af028u &&
			       game.small_angle_decay_min_pitch == 0.0f && game.apply_mouse_slot == 56;
		}

		// the small fix's rule, the rows, and each OS's signatures against its client's bytes (docs/re/angle_decay.md).
		bool test_angle_decay( ) {
			// the rule itself, the two rows, then the running OS's signatures.
			if( !unmoved_angles_held( ) || !angle_decay_rows_hold( ) )
				return false;

			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// Linux has no arc cosine to replace.
			return game.apply_mouse_acos ? apply_mouse_on_windows( game ) : apply_mouse_on_linux( game );
		}

		bool test_dialogue_mute_row( ) {
			// off by default, allowed in runs, a fix, listed; its groups are srconfigs' six.
			const auto& row = feature_info( feature_t::dialogue_mute );
			return row.m_default == 0 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::dialogue_mute ) ) &&
			       settings::FeatureSettings::listed( feature_t::dialogue_mute ) &&
			       dialogue_mute::mixgroup_count == 6 && std::strcmp( dialogue_mute::mixgroups[ 1 ], "gladosVO" ) == 0;
		}

		// what the two viewmodel rows told the client.
		struct viewmodel_client_t {
			int sway{ -1 };
			int shadow{ -1 };
		};

		// keeps the viewmodel rows' values.
		void apply_viewmodel( void* context, feature_t which, int value, bool ) {
			auto& self = *static_cast< viewmodel_client_t* >( context );

			if( which == feature_t::no_weapon_sway )
				self.sway = value;
			else if( which == feature_t::no_viewmodel_shadow )
				self.shadow = value;
		}

		// what the entry patch refuses, and the one byte it swaps.
		bool entry_patch_edges( ) {
			std::vector< std::uint8_t > original, patched;

			// no signature, no bytes, too long or wildcarded: refused.
			if( signature_patch( nullptr, 0, "C3", original, patched ) ||
			    signature_patch( "55 8B", 0, "", original, patched ) ||
			    signature_patch( "55", 0, "C2 0C 00", original, patched ) ||
			    signature_patch( "55 ? EC", 0, "C2 0C 00", original, patched ) || !original.empty( ) ||
			    !patched.empty( ) || !signature_patch( "55 8B EC", 0, "C3", original, patched ) ||
			    original != std::vector< std::uint8_t >{ 0x55 } || patched != std::vector< std::uint8_t >{ 0xc3 } )
				return false;

			return true;
		}

		// which shadow receivers are skipped, and when the view model is restored.
		bool viewmodel_decisions_hold( ) {
			if( !skips_shadow_receiver( game::shadow_receiver_studio_model, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( 0, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( 1, "models/weapons/v_portalgun.mdl" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, "models/props/metal_box.mdl" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, "?" ) ||
			    skips_shadow_receiver( game::shadow_receiver_studio_model, nullptr ) )
				return false;

			if( !restores_view_model( true, 1, false ) || restores_view_model( false, 1, false ) ||
			    restores_view_model( true, 2, false ) || restores_view_model( true, 1, true ) )
				return false;

			return true;
		}

		// the two options off by default, the fix on and not listed; all allowed and served by Fixes.
		bool viewmodel_option_rows_hold( ) {
			// no_weapon_sway does what SAR's allowed sar_disable_weapon_sway does,
			// so it counts in runs; the verifiers approved the shadow row.
			for( const feature_t which : { feature_t::no_weapon_sway, feature_t::no_viewmodel_shadow } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || !fixes_row( static_cast< std::size_t >( which ) ) ||
				    !settings::FeatureSettings::listed( which ) )
					return false;
			}

			const auto& fix = feature_info( feature_t::fix_viewmodel );
			if( fix.m_default != 1 || fix.m_maximum != 1 || fix.m_run_status != run_status_t::allowed ||
			    fix.m_group != feature_group_t::client ||
			    !fixes_row( static_cast< std::size_t >( feature_t::fix_viewmodel ) ) ||
			    settings::FeatureSettings::listed( feature_t::fix_viewmodel ) )
				return false;

			return true;
		}

		// off at first, each switch reaches the client, and neither says it isn't approved for runs.
		bool viewmodel_switches( Config& config, settings::FeatureSettings& rows, const viewmodel_client_t& client ) {
			// the rows as they appear.
			const setting_id_t    sway   = config.find( "feature_no_weapon_sway" );
			const setting_id_t    shadow = config.find( "feature_no_viewmodel_shadow" );
			const setting_info_t* first  = config.info( sway );
			const setting_info_t* second = config.info( shadow );
			if( !( first && second && std::strcmp( first->m_section, "Portal gun" ) == 0 &&
			       std::strcmp( first->m_label, "No weapon sway" ) == 0 &&
			       std::strcmp( second->m_section, "Portal gun" ) == 0 &&
			       std::strcmp( second->m_label, "No shadows on the portal gun" ) == 0 && !config.toggle( sway ) &&
			       !config.toggle( shadow ) && client.sway == 0 && client.shadow == 0 &&
			       config.find( "feature_fix_viewmodel" ) == invalid_setting ) )
				return false;

			// no note under either row.
			char sway_note[ 128 ]{ };
			char shadow_note[ 128 ]{ };
			if( !( !settings::FeatureSettings::row_state( &rows, sway, sway_note, sizeof( sway_note ) ) &&
			       sway_note[ 0 ] == 0 &&
			       !settings::FeatureSettings::row_state( &rows, shadow, shadow_note, sizeof( shadow_note ) ) &&
			       shadow_note[ 0 ] == 0 ) )
				return false;

			// the switches.
			settings::SettingsModel model( config );
			model.set_row_state( &settings::FeatureSettings::row_state, &rows );

			return model.toggle( sway ) && client.sway == 1 && model.toggle( shadow ) && client.shadow == 1 &&
			       model.toggle( sway ) && client.sway == 0;
		}

		// the settings rows, against a client of their own.
		bool viewmodel_settings_switch( ) {
			viewmodel_client_t client;

			settings::FeatureSettings::sources_t sources = row_sources( &client, &apply_viewmodel );
			sources.m_mode                               = &in_a_run;

			Config                    config;
			settings::FeatureSettings rows;
			const bool held = rows.install( config, sources ) && viewmodel_switches( config, rows, client );

			rows.remove( );
			return held;
		}

		// the entry patch's edges, the shadow and restore decisions, and the rows: the two options off by default in
		// the Portal gun section; the fix on and not listed. all allowed and served by Fixes.
		bool test_viewmodel_options( ) {
			// the patch helper, the two decisions, the table's rows, then the settings.
			return entry_patch_edges( ) && viewmodel_decisions_hold( ) && viewmodel_option_rows_hold( ) &&
			       viewmodel_settings_switch( );
		}

		// the controlled robot's slot gets the whole screen and the other a 1 by 1 viewport past its corner.
		bool fullscreen_rects_hold( ) {
			// the first robot at the origin.
			splitscreen_rect_t rects[ 2 ]{ };
			fullscreen_rects( 0, 0, 0, 2560, 1440, rects );
			if( !( rects[ 0 ].m_x == 0 && rects[ 0 ].m_y == 0 && rects[ 0 ].m_width == 2560 &&
			       rects[ 0 ].m_height == 1440 && rects[ 1 ].m_x == 2560 && rects[ 1 ].m_y == 1440 &&
			       rects[ 1 ].m_width == 1 && rects[ 1 ].m_height == 1 ) )
				return false;

			// the second one, in a window of an offset screen.
			fullscreen_rects( 1, 10, 20, 640, 360, rects );
			if( !( rects[ 1 ].m_x == 10 && rects[ 1 ].m_y == 20 && rects[ 1 ].m_width == 640 &&
			       rects[ 1 ].m_height == 360 && rects[ 0 ].m_x == 650 && rects[ 0 ].m_y == 380 &&
			       rects[ 0 ].m_width == 1 && rects[ 0 ].m_height == 1 ) )
				return false;

			// anything but 1 is the first robot, as in_forceuser's default.
			fullscreen_rects( 5, 0, 0, 100, 100, rects );

			return rects[ 0 ].m_width == 100 && rects[ 1 ].m_width == 1;
		}

		// the controlled robot's slot gets the whole screen and the other a 1 by 1 viewport past its corner; signatures
		// on both OSes with a movable prologue; the row is on, allowed, a fix, and listed.
		bool test_splitscreen_fullscreen( ) {
			if( !fullscreen_rects_hold( ) )
				return false;

			// both OSes have the layout with a movable prologue.
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !( game.splitscreen_layout && game.splitscreen_layout_prologue >= Detour::min_prologue &&
			       game.splitscreen_layout_prologue <= Detour::max_prologue && game.xref_splitscreen_full_rect > 0 &&
			       game.split_view_player ) )
				return false;

			// the row: on, allowed, a fix, and listed.
			const auto& row = feature_info( feature_t::ss_fullscreen_active );
			return row.m_default == 1 && row.m_maximum == 1 && row.m_run_status == run_status_t::allowed &&
			       row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::ss_fullscreen_active ) ) &&
			       settings::FeatureSettings::listed( feature_t::ss_fullscreen_active );
		}

		// ss_pipsplit is held at 2 while wanted and the player's own value comes back afterwards; a player already on 2
		// isn't held, and a change while held is set back.
		bool test_pipsplit_hold( ) {
			pipsplit_hold_t hold{ };

			// not wanted: nothing is touched.
			if( !( pipsplit_step( false, 1, hold ) == -1 && !hold.m_holding ) )
				return false;

			// wanted: set to 2, the player's 1 saved.
			if( !( pipsplit_step( true, 1, hold ) == 2 && hold.m_holding && hold.m_saved == 1 ) )
				return false;

			// held: left while on 2, set back when changed.
			if( !( pipsplit_step( true, 2, hold ) == -1 ) )
				return false;

			if( !( pipsplit_step( true, 0, hold ) == 2 && hold.m_saved == 1 ) )
				return false;

			// no longer wanted: the player's value comes back, once.
			if( !( pipsplit_step( false, 2, hold ) == 1 && !hold.m_holding ) )
				return false;

			if( !( pipsplit_step( false, 1, hold ) == -1 ) )
				return false;

			// a player already on 2 isn't held.
			if( !( pipsplit_step( true, 2, hold ) == -1 && !hold.m_holding ) )
				return false;

			return pipsplit_step( false, 2, hold ) == -1;
		}

		// the field at an xref offset of the recorded bytes.
		std::int32_t field_at( const std::uint8_t* bytes, std::ptrdiff_t offset ) {
			std::int32_t value{ };
			std::memcpy( &value, bytes + offset, sizeof( value ) );

			return value;
		}

		// the crosshair's scale for a wanted size, and the sizes it gives.
		bool crosshair_math_holds( ) {
			// 0 and the stock size: the stock scale; screen pixels as they are.
			if( !( crosshair_scale_for( 0, 21, 0, 1440 ) == 1.0f && crosshair_scale_for( -5, 21, 1080, 1440 ) == 1.0f &&
			       crosshair_scale_for( 21, 21, 0, 1440 ) == 1.0f && crosshair_scale_for( 42, 21, 0, 1440 ) == 2.0f &&
			       crosshair_scale_for( 21, 0, 0, 1440 ) == 1.0f ) )
				return false;

			// 1080p pixels: times the height over 1080; an unknown height counts as 1080.
			if( !( crosshair_scale_for( 21, 21, 1080, 1080 ) == 1.0f &&
			       std::fabs( crosshair_scale_for( 21, 21, 1080, 1440 ) - 4.0f / 3.0f ) < 1e-6f &&
			       crosshair_scale_for( 42, 21, 1080, 540 ) == 1.0f &&
			       crosshair_scale_for( 42, 21, 1080, 0 ) == 2.0f ) )
				return false;

			// the sizes grow with the scale.
			const crosshair_sizes_t stock{ 10, 6, 10, 1.0f };
			const crosshair_sizes_t big = scaled_crosshair( stock, crosshair_scale_for( 21, 21, 1080, 1440 ) );
			if( !( big.m_dot_gap == 13 && big.m_bracket_x == 8 && big.m_bracket_y == 13 &&
			       std::fabs( big.m_bracket_scale - 4.0f / 3.0f ) < 1e-6f ) )
				return false;

			const crosshair_sizes_t same = scaled_crosshair( stock, 1.0f );
			if( !( same.m_dot_gap == 10 && same.m_bracket_x == 6 && same.m_bracket_y == 10 &&
			       same.m_bracket_scale == 1.0f ) )
				return false;

			// an odd size draws the dots exactly that many pixels across.
			const crosshair_sizes_t odd = scaled_crosshair( stock, crosshair_scale_for( 31, 21, 0, 1080 ) );

			return 2 * odd.m_dot_gap + 1 == 31;
		}

		// ApplySchemeSettings' bytes and field offsets in client.dll.
		bool crosshair_on_windows( const game::fixes_signatures_t& game ) {
			// CHUDQuickInfo::ApplySchemeSettings at 0x1028bca0, through the
			// store of the brackets' scale.
			static constexpr std::uint8_t windows[]{
			    0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08, 0x56, 0x50, 0x8b, 0xf1, 0xe8, 0x01, 0x0a, 0x3c,
			    0x00, 0x8b, 0x16, 0xf3, 0x0f, 0x10, 0x05, 0xa0, 0x0c, 0x74, 0x10, 0xb8, 0x0a, 0x00,
			    0x00, 0x00, 0x89, 0x86, 0x80, 0x01, 0x00, 0x00, 0x89, 0x86, 0x88, 0x01, 0x00, 0x00,
			    0x8b, 0x82, 0xac, 0x00, 0x00, 0x00, 0x6a, 0x00, 0x8b, 0xce, 0xc7, 0x86, 0x84, 0x01,
			    0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x11, 0x86, 0x8c, 0x01, 0x00, 0x00 };
			return matches_recorded( game.crosshair_apply_scheme, windows, sizeof( windows ) ) &&
			       field_at( windows, game.xref_crosshair_dot_gap ) == 0x180 &&
			       field_at( windows, game.xref_crosshair_bracket_x ) == 0x184 &&
			       field_at( windows, game.xref_crosshair_bracket_y ) == 0x188 &&
			       field_at( windows, game.xref_crosshair_bracket_scale ) == 0x18c;
		}

		// the same in client.so.
		bool crosshair_on_linux( const game::fixes_signatures_t& game ) {
			// client.so: the same at 0xbc5060.
			static constexpr std::uint8_t linux_bytes[]{
			    0x53, 0x83, 0xec, 0x10, 0x8b, 0x5c, 0x24, 0x18, 0xff, 0x74, 0x24, 0x1c, 0x53, 0xe8, 0x6e,
			    0x9f, 0x35, 0x00, 0x8b, 0x03, 0xc7, 0x83, 0x7c, 0x01, 0x00, 0x00, 0x0a, 0x00, 0x00, 0x00,
			    0xc7, 0x83, 0x80, 0x01, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x84, 0x01, 0x00,
			    0x00, 0x0a, 0x00, 0x00, 0x00, 0xc7, 0x83, 0x88, 0x01, 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f };

			return matches_recorded( game.crosshair_apply_scheme, linux_bytes, sizeof( linux_bytes ) ) &&
			       field_at( linux_bytes, game.xref_crosshair_dot_gap ) == 0x17c &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_x ) == 0x180 &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_y ) == 0x184 &&
			       field_at( linux_bytes, game.xref_crosshair_bracket_scale ) == 0x188;
		}

		// the crosshair's size math, both clients' signatures with their size fields' offsets (docs/re/crosshair.md),
		// and the row.
		bool test_crosshair_scale( ) {
			if( !crosshair_math_holds( ) )
				return false;

			// exactly one OS's bytes and field offsets match.
			const game::fixes_signatures_t& game       = game::portal2_fixes_signatures( );
			const bool                      on_windows = crosshair_on_windows( game );
			const bool                      on_linux   = crosshair_on_linux( game );
			if( on_windows == on_linux )
				return false;

			// the row: the stock 21 pixels across by default, up to 256.
			const crosshair_sizes_t stock{ 10, 6, 10, 1.0f };

			const auto& row = feature_info( feature_t::crosshair_pixels );
			return row.m_default == 2 * stock.m_dot_gap + 1 && row.m_maximum == 256 &&
			       row.m_run_status == run_status_t::allowed && row.m_group == feature_group_t::client &&
			       fixes_row( static_cast< std::size_t >( feature_t::crosshair_pixels ) ) &&
			       settings::FeatureSettings::listed( feature_t::crosshair_pixels );
		}

		// the stock crosshair's dots helper (CHUDQuickInfo) against the shipped bytes, with a movable prologue; the
		// rows are off by default, allowed in runs, client rows and listed in the settings.
		bool test_stock_crosshair_dots( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			static constexpr std::uint8_t   windows[]{ 0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b,
			                                           0xd9, 0xe8, 0xc0, 0xdd, 0xe4, 0xff, 0x99, 0x2b, 0xc2, 0x8b,
			                                           0xf0, 0xd1, 0xfe, 0xe8, 0x94, 0xdd, 0xe4, 0xff, 0x8b, 0x0d,
			                                           0xe4, 0xc5, 0xe5, 0x10, 0xf3, 0x0f, 0x10, 0x45, 0x0c };
			static constexpr std::uint8_t   linux_bytes[]{
                0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x1c, 0xf3, 0x0f, 0x10, 0x44, 0x24, 0x38, 0x8b,
                0x6c, 0x24, 0x30, 0x8b, 0x7c, 0x24, 0x34, 0xf3, 0x0f, 0x11, 0x44, 0x24, 0x0c, 0xe8,
                0xd0, 0xe7, 0xd7, 0xff, 0x89, 0xc2, 0xc1, 0xea, 0x1f, 0x8d, 0x34, 0x02, 0xe8 };

			// exactly one OS's bytes match, and the prologue can move.
			const bool on_windows = matches_recorded( game.crosshair_dots, windows, sizeof( windows ) );

			const bool on_linux = matches_recorded( game.crosshair_dots, linux_bytes, sizeof( linux_bytes ) );
			if( on_windows == on_linux || game.crosshair_dots_prologue < Detour::min_prologue ||
			    game.crosshair_dots_prologue > Detour::max_prologue )
				return false;

			// the two rows: off by default, client rows, listed.
			for( const feature_t which : { feature_t::custom_crosshair, feature_t::custom_quickhud } ) {
				const auto& row = feature_info( which );
				if( row.m_default != 0 || row.m_maximum != 1 || row.m_run_status != run_status_t::allowed ||
				    row.m_group != feature_group_t::client || fixes_row( static_cast< std::size_t >( which ) ) ||
				    !settings::FeatureSettings::listed( which ) )
					return false;
			}

			return true;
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
			       std::strcmp( info->m_label, "Don't sleep when unfocused" ) == 0 && !config.toggle( setting ) &&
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

		// CInputSystem::SleepUntilInput (docs/re/fixes.md), the wait it passes on, and the row "Don't sleep when
		// unfocused": off by default, allowed in runs, a fix outside the performance group.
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

		// a marked load with the CM timer landing after level_start.
		bool marked_load_traced( LoadTrace& trace ) {
			// the old level runs on to 402 in the frames before the load
			// begins; the load itself adds none.
			trace.mark( 1000.0, 400 );
			trace.frame( 402, false );
			trace.frame( 402, true );
			trace.level_end( 1010.0, 402 );
			trace.frame( 0, true );

			// the map loads, the level starts, the CM timer lands once.
			trace.map_loaded( 1500.0, "sp_a1_intro3", 3 );
			trace.frame( 3, false );
			trace.level_start( 1800.0, 12 );
			trace.frame( 12, false );
			trace.cm_timer_start( 14 );
			trace.cm_timer_start( 99 );

			// one record: its times, ticks, map and printed line.
			if( trace.count( ) != 1 || trace.finished( ) != 1 )
				return false;

			const load_record_t& first = trace.record( 0 );
			if( !first.m_marked || first.m_level_end_ms != 10.0 || first.m_map_loaded_ms != 500.0 ||
			    first.m_level_start_ms != 800.0 )
				return false;

			if( first.m_frames != 4 || first.m_map_loaded_tick != 3 || first.m_level_start_tick != 12 ||
			    first.m_cm_start_tick != 14 || first.m_load_tick != 402 )
				return false;

			if( std::strcmp( first.m_map, "sp_a1_intro3" ) != 0 )
				return false;

			char line[ 256 ];
			format_load_record( first, 1, line, sizeof( line ) );

			if( std::strcmp( line, "load 1 sp_a1_intro3: total 800.0 ms, level_end 10.0, map_loaded 500.0, frames 4, "
			                       "ticks 3 12, cm_start 14, old level ticks 400 402, load began at 402" ) != 0 )
				return false;

			return true;
		}

		// without a mark the level shutting down starts the clock.
		bool unmarked_load_traced( LoadTrace& trace ) {
			char line[ 256 ];

			// a level_start without a load in progress is not a load.
			trace.level_start( 1900.0, 20 );

			if( trace.finished( ) != 1 )
				return false;

			// unmarked: the level shutting down starts the clock.
			trace.level_end( 2000.0, 77 );
			trace.map_loaded( 2250.0, "sp_a1_intro4", 0 );
			trace.level_start( 2400.0, 5 );

			const load_record_t& second = trace.record( 1 );
			if( second.m_marked || second.m_level_end_ms != 0.0 || second.m_level_start_ms != 400.0 ||
			    second.m_cm_start_tick != -1 || second.m_start_tick != -1 || second.m_level_end_tick != 77 ||
			    second.m_load_tick != -1 )
				return false;

			format_load_record( second, 2, line, sizeof( line ) );

			if( !std::strstr( line, ", unmarked" ) )
				return false;

			return true;
		}

		// a level that shuts down before any frame loads begins the load there.
		bool early_shutdown_traced( LoadTrace& trace ) {
			trace.mark( 2500.0, 90 );
			trace.frame( 92, false );
			trace.level_end( 2510.0, 92 );
			trace.frame( 0, true );
			trace.map_loaded( 2600.0, "sp_a1_intro4", 0 );
			trace.level_start( 2700.0, 94 );

			if( trace.record( 2 ).m_load_tick != 92 )
				return false;

			return true;
		}

		// the ring keeps only the newest records.
		bool load_ring_keeps_newest( LoadTrace& trace ) {
			for( int load = 0; load < 40; ++load ) {
				trace.mark( 3000.0 + load, 0 );
				trace.map_loaded( 3000.5 + load, "x", 0 );
				trace.level_start( 3001.0 + load, load );
			}

			if( trace.count( ) != LoadTrace::max_records || trace.finished( ) != 43 ||
			    trace.record( LoadTrace::max_records - 1 ).m_level_start_tick != 39 )
				return false;

			trace.clear( );
			return trace.count( ) == 0 && trace.finished( ) == 0;
		}

		// what the load trace records, over several loads.
		bool test_load_trace( ) {
			LoadTrace trace;

			// one trace through a marked load, unmarked ones, and more loads than it keeps.
			return marked_load_traced( trace ) && unmarked_load_traced( trace ) && early_shutdown_traced( trace ) &&
			       load_ring_keeps_newest( trace );
		}

		// the loading screen cvars come as complete console lines.
		bool test_load_screen_delays( ) {
			char line[ 48 ];

			if( !format_cvar_command( "ui_loadingscreen_fadein_time", "0", line, sizeof( line ) ) ||
			    std::strcmp( line, "ui_loadingscreen_fadein_time 0" ) != 0 )
				return false;

			return !format_cvar_command( "ui_loadingscreen_mintransition_time", "1.000000", line, 20 ) &&
			       load_screen_delay_count == 3;
		}

		// load_uncap: lifted while a load runs, the player's exact value
		// back when it ends, the row goes off or something else set fps_max.
		bool test_load_uncap( ) {
			using action = load_uncap_action_t;
			if( load_uncap_step( false, true, true, false ) != action::lift ||
			    load_uncap_step( false, true, false, false ) != action::none ||
			    load_uncap_step( false, false, true, false ) != action::none ||
			    load_uncap_step( false, true, true, true ) != action::none )
				return false;

			// lifted: kept through the load, back at its end or with the row off.
			if( load_uncap_step( true, true, true, false ) != action::none ||
			    load_uncap_step( true, true, false, false ) != action::restore ||
			    load_uncap_step( true, false, true, false ) != action::restore ||
			    load_uncap_step( true, true, true, true ) != action::none )
				return false;

			// the exact text comes back, once.
			LoadUncapValue value;

			if( value.restore( 0.0f ) || !value.lift( "300.5", 300.5f ) || !value.lifted( ) || value.lift( "1", 1.0f ) )
				return false;

			const char* back = value.restore( 0.0f );
			if( !back || std::strcmp( back, "300.5" ) != 0 || value.lifted( ) || value.restore( 0.0f ) )
				return false;

			// already uncapped: nothing to lift. set by someone else meanwhile:
			// theirs stays. a value that doesn't fit is never lifted.
			if( value.lift( "0", 0.0f ) || value.lifted( ) || !value.lift( "60", 60.0f ) || value.restore( 144.0f ) ||
			    value.lifted( ) )
				return false;

			return !value.lift( "this text is far too long to be an fps_max value", 1.0f ) && !value.lifted( );
		}

		// server.so: IsInPVS at 0xa84690.
		constexpr std::uint8_t recorded_linux_in_pvs[]{
		    0x55, 0x57, 0x56, 0x53, 0x31, 0xdb, 0x83, 0xec, 0x0c, 0x8b, 0x74, 0x24, 0x20, 0x8b, 0x7c, 0x24,
		    0x24, 0x66, 0x83, 0x7e, 0x1a, 0x00, 0x8b, 0x87, 0x10, 0x20, 0x00, 0x00, 0x89, 0xc2, 0x0f, 0x85 };

		// the same four in server.dll and engine.dll.
		bool server_fixes_on_windows( const game::fixes_signatures_t& game ) {
			// CServerNetworkProperty::IsInPVS, 0x102453f0.
			static constexpr std::uint8_t in_pvs[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x8b, 0x5d, 0x08, 0x56, 0x57,
			                                        0x33, 0xff, 0x89, 0x4d, 0xfc, 0x66, 0x39, 0x79, 0x1a, 0x75,
			                                        0x57, 0x3b, 0xbb, 0x10, 0x20, 0x00, 0x00, 0x0f, 0x8d };

			// CGlobalEntityList::OnRemoveEntity, 0x1013c1b0.
			static constexpr std::uint8_t on_remove[]{
			    0x55, 0x8b, 0xec, 0x56, 0x8b, 0xf1, 0x8b, 0x4d, 0x08, 0x8b, 0x01, 0x8b, 0x50, 0x14, 0xff, 0xd2, 0x83,
			    0x78, 0x1c, 0x00, 0x74, 0x14, 0x83, 0xc8, 0xff, 0x01, 0x86, 0x1c, 0x00, 0x03, 0x00, 0x01, 0x86 };

			// the engine's Steam deny helper, 0x1013c7e0.
			static constexpr std::uint8_t server_deny[]{
			    0x55, 0x8b, 0xec, 0x83, 0xec, 0x08, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8, 0x40, 0xd3, 0x05, 0x00,
			    0x8b, 0x7d, 0x10, 0x83, 0xf8, 0x02, 0x0f, 0x94, 0xc3, 0x84, 0xdb, 0x74, 0x0f, 0x57, 0x68 };

			// the client deny callback's constructor storing its vtable, 0x1009fc22.
			static constexpr std::uint8_t client_deny[]{ 0xc7, 0x00, 0x94, 0x31, 0x36, 0x10, 0x89, 0x58, 0x0c,
			                                             0x89, 0x58, 0x10, 0x3b, 0xf3, 0x74, 0x1b, 0xb9, 0x90,
			                                             0xf7, 0x09, 0x10, 0x85, 0xc9, 0x74, 0x12, 0x6a, 0x71 };

			return matches_recorded( game.network_property_in_pvs, in_pvs, sizeof( in_pvs ) ) &&
			       game.network_property_in_pvs_prologue == 5 &&
			       matches_recorded( game.entity_list_on_remove, on_remove, sizeof( on_remove ) ) &&
			       matches_recorded( game.steam_server_deny, server_deny, sizeof( server_deny ) ) &&
			       game.steam_server_deny_prologue == 6 &&
			       matches_recorded( game.steam_client_deny_callback, client_deny, sizeof( client_deny ) ) &&
			       game.xref_steam_client_deny_vtable == 2 && game.steam_callback_run_slot == 1;
		}

		// server.so: OnRemoveEntity at 0x7ac6f0. engine.so: the deny helper at 0x56f5d0, CSteam3Client's constructor
		// storing the callback's vtable at 0x3c6042.
		bool server_fixes_on_linux( const game::fixes_signatures_t& game ) {
			static constexpr std::uint8_t linux_on_remove[]{
			    0x53, 0x83, 0xec, 0x08, 0x8b, 0x44, 0x24, 0x14, 0x8b, 0x5c, 0x24, 0x10, 0x8b, 0x10, 0x8b, 0x52,
			    0x18, 0x81, 0xfa, 0xf0, 0xc0, 0x43, 0x00, 0x75, 0x1f, 0x8b, 0x40, 0x24, 0x85, 0xc0, 0x74, 0x07,
			    0x83, 0xab, 0x1c, 0x00, 0x03, 0x00, 0x01, 0x83, 0xab, 0x18, 0x00, 0x03, 0x00, 0x01 };
			static constexpr std::uint8_t linux_server_deny[]{
			    0x55, 0x57, 0x56, 0x53, 0x83, 0xec, 0x2c, 0x8b, 0x7c, 0x24, 0x40, 0x8b, 0x74, 0x24, 0x44, 0x8b,
			    0x5c, 0x24, 0x48, 0x8b, 0x6c, 0x24, 0x4c, 0xe8, 0x84, 0x88, 0xf1, 0xff, 0x83, 0xf8, 0x02, 0x74,
			    0x5f, 0x83, 0x3d, 0xa4, 0xe7, 0xc1, 0x00, 0x01, 0x7e, 0x44, 0x83, 0xfb, 0x0e, 0x0f, 0x87 };
			static constexpr std::uint8_t linux_client_deny[]{
			    0xc7, 0x43, 0x5c, 0xc8, 0x7b, 0x77, 0x00, 0xc7, 0x43, 0x68, 0x00, 0x00, 0x00, 0x00,
			    0xc7, 0x43, 0x6c, 0x00, 0x00, 0x00, 0x00, 0xc7, 0x43, 0x70, 0x00, 0x00, 0x00, 0x00,
			    0x85, 0xdb, 0x0f, 0x84, 0x9a, 0x01, 0x00, 0x00, 0x8d, 0x43, 0x5c, 0x83, 0xec, 0x08,
			    0x89, 0x5b, 0x68, 0xc7, 0x43, 0x6c, 0x20, 0x5b, 0x3c, 0x00, 0x6a, 0x71 };

			return game.network_property_in_pvs_prologue == 6 &&
			       matches_recorded( game.entity_list_on_remove, linux_on_remove, sizeof( linux_on_remove ) ) &&
			       matches_recorded( game.steam_server_deny, linux_server_deny, sizeof( linux_server_deny ) ) &&
			       game.steam_server_deny_prologue == 7 &&
			       matches_recorded( game.steam_client_deny_callback, linux_client_deny,
			                         sizeof( linux_client_deny ) ) &&
			       game.xref_steam_client_deny_vtable == 3 &&
			       linux_client_deny[ game.xref_steam_client_deny_vtable - 1 ] == 0x5c &&
			       Address( linux_client_deny ).at< std::uint32_t >( game.xref_steam_client_deny_vtable ) ==
			           0x777bc8u &&
			       game.steam_callback_run_slot == 0;
		}

		// the four signatures against the server and engine modules of both builds (docs/re/server_fixes.md).
		bool test_server_fix_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );

			// Linux's bytes if they match, or else Windows'.
			if( matches_recorded( game.network_property_in_pvs, recorded_linux_in_pvs,
			                      sizeof( recorded_linux_in_pvs ) ) )
				return server_fixes_on_linux( game );

			return server_fixes_on_windows( game );
		}

		// only a fully networked prop_dynamic, bone follower or portal bumper skips the PVS test, and only while this
		// game hosts coop (blue): never in single player or as orange.
		bool test_heavy_entities( ) {
			// only the host of coop, with the row on.
			if( !heavy_entities_active( true, coop_role_t::host ) || heavy_entities_active( true, coop_role_t::none ) ||
			    heavy_entities_active( true, coop_role_t::guest ) || heavy_entities_active( false, coop_role_t::host ) )
				return false;

			// the object follows the frame's role, starting in single player.
			HeavyEntities heavy;
			heavy.set_enabled( true );

			if( heavy.active( ) || heavy.installed( ) )
				return false;

			heavy.set_role( coop_role_t::host );

			if( !heavy.active( ) )
				return false;

			heavy.set_role( coop_role_t::guest );

			if( heavy.active( ) )
				return false;

			// only the listed classes, and only fully networked ones.
			for( const char* name : heavy_entity_classes ) {
				if( !heavy_entity( sdk::edict_full_flag, name ) ||
				    !heavy_entity( sdk::edict_full_flag | 0x20u, name ) || heavy_entity( 0x20u, name ) )
					return false;
			}

			return !heavy_entity( sdk::edict_full_flag, "prop_physics" ) &&
			       !heavy_entity( sdk::edict_full_flag, "prop_dynamic_override" ) &&
			       !heavy_entity( sdk::edict_full_flag, "player" ) && !heavy_entity( sdk::edict_full_flag, "" ) &&
			       !heavy_entity( sdk::edict_full_flag, nullptr );
		}

		// what the slot keeps for each setting.
		bool removal_serials_hold( ) {
			// prevent only skips 16384.
			if( serial_before_removal( 0x3fff, true, false, 0 ) != 0x4000 ||
			    serial_before_removal( 0x3fff, false, false, 0 ) != 0x3fff ||
			    serial_before_removal( 0x3ffe, true, false, 0 ) != 0x3ffe ||
			    serial_before_removal( 0x4000, true, false, 0 ) != 0x4000 ||
			    serial_before_removal( 0x7fff, true, false, 0 ) != 0x7fff ||
			    serial_before_removal( 12, true, false, 0 ) != 12 )
				return false;

			// the game adds one, so the custom serial is stored less one; 0
			// wraps to 32767, and custom wins over prevent.
			if( serial_before_removal( 7, false, true, ehm_serial ) != 0x3fff ||
			    serial_before_removal( 0x3fff, true, true, ehm_serial ) != 0x3fff ||
			    serial_before_removal( 7, false, true, 0 ) != 0x7fff ||
			    serial_before_removal( 7, true, true, 300 ) != 299 )
				return false;

			return true;
		}

		// only whole numbers in range parse; anything else leaves the value alone.
		bool serial_text_parses( ) {
			std::int32_t value{ -1 };
			if( !parse_bounded( "0", 0, 8191, value ) || value != 0 || !parse_bounded( "8191", 0, 8191, value ) ||
			    value != 8191 || !parse_bounded( "16384", 0, 32767, value ) || value != 16384 )
				return false;

			for( const char* bad : { "8192", "-1", "", "12a", " 1", "1.5", "9999999999" } ) {
				if( parse_bounded( bad, 0, 8191, value ) )
					return false;
			}

			if( parse_bounded( nullptr, 0, 8191, value ) || value != 16384 )
				return false;

			return true;
		}

		// the requests for a custom serial.
		bool serial_queue_holds( ) {
			// requests wait only while custom_ehm is on; one per slot, the
			// latest wins, and the queue holds a fixed number.
			EntitySerials serials;

			if( serials.request( 100, ehm_serial ) )
				return false;

			serials.set_custom( true );

			if( !serials.request( 100, ehm_serial ) || !serials.request( 100, 5 ) )
				return false;

			for( std::int32_t slot = 1; slot < static_cast< std::int32_t >( EntitySerials::max_requests ); ++slot ) {
				if( !serials.request( slot, 1 ) )
					return false;
			}

			if( serials.request( 2000, 1 ) || !serials.request( 100, 6 ) )
				return false;

			// switching it off drops them all.
			serials.set_custom( false );
			serials.set_custom( true );

			return serials.request( 2000, 1 ) && !serials.installed( ) && serials.custom_count( ) == 0 &&
			       serials.prevented_count( ) == 0;
		}

		// the serial a slot keeps before the game's removal adds one: prevent skips 16384, a custom serial is what the
		// slot ends with, and every other serial stays.
		bool test_entity_serials( ) {
			// what a slot keeps, what the console text parses to, and which requests wait.
			return removal_serials_hold( ) && serial_text_parses( ) && serial_queue_holds( );
		}

		// only Steam failing to confirm a logon keeps the player: connection lost or failed, or a timeout. a player
		// Steam reports as not logged on (3) drops, as in the game.
		bool test_steam_logon_kept( ) {
			// the three failures to confirm keep the player.
			for( const std::int32_t reason : { 11, 12, 13 } ) {
				if( !steam_logon_kept( reason ) )
					return false;
			}

			// every other reason drops them.
			for( const std::int32_t reason : { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14, 15, -1 } ) {
				if( steam_logon_kept( reason ) )
					return false;
			}

			return true;
		}

		// what one of the server fix rows should be.
		struct fix_row_t {
			feature_t       which;
			int             default_value;
			run_status_t    status;
			feature_group_t group;
			const char*     section;
			const char*     label;
		};

		// one row's table entry and its setting.
		bool fix_row_holds( Config& config, const fix_row_t& expected ) {
			// the table entry.
			const auto  index = static_cast< std::size_t >( expected.which );
			const auto& row   = feature_info( expected.which );
			if( !( row.m_default == expected.default_value && row.m_maximum == 1 &&
			       row.m_run_status == expected.status && row.m_group == expected.group && fixes_row( index ) &&
			       !performance_row( index ) && default_features( )[ index ] == expected.default_value ) )
				return false;

			// its setting.
			char name[ 64 ];
			std::snprintf( name, sizeof( name ), "feature_%s", row.m_name );
			const setting_info_t* info = config.info( config.find( name ) );

			// a row with no section isn't shown.
			if( !expected.section )
				return !settings::FeatureSettings::listed( expected.which ) && !info;

			return settings::FeatureSettings::listed( expected.which ) && info &&
			       info->m_type == setting_type_t::toggle && std::strcmp( info->m_section, expected.section ) == 0 &&
			       std::strcmp( info->m_label, expected.label ) == 0;
		}

		// the five rows: prevent EHM is off; heavy entities and the coop spawn fix (no Settings row) and the Steam
		// logon fix (under Fixes) are on; custom EHM is a practice tool with no row.
		bool test_server_fix_rows( ) {

			static constexpr fix_row_t rows[]{
			    { feature_t::send_heavy_entities, 1, run_status_t::allowed, feature_group_t::client, nullptr, nullptr },
			    { feature_t::keep_steam_logon, 1, run_status_t::allowed, feature_group_t::client, "Fixes",
			      "Keep partners when Steam logon fails" },
			    { feature_t::prevent_ehm, 0, run_status_t::allowed, feature_group_t::client, "Fixes", "Prevent EHM" },
			    { feature_t::custom_ehm, 1, run_status_t::practice_only, feature_group_t::practice, nullptr, nullptr },
			    { feature_t::coop_spawn_fix, 1, run_status_t::allowed, feature_group_t::client, nullptr, nullptr },
			};

			settings::FeatureSettings::sources_t sources{ };
			sources.m_apply     = []( void*, feature_t, int, bool ) {};
			sources.m_available = []( void*, feature_t ) { return true; };

			sources.m_mode = []( void* ) { return run_mode_t::practice; };

			Config                    config;
			settings::FeatureSettings settings;
			bool                      held = settings.install( config, sources );

			// each row as expected.
			for( const fix_row_t& expected : rows )
				held = held && fix_row_holds( config, expected );

			settings.remove( );
			return held;
		}

		// ---- coop_spawn_fix ---------------------------------------------------

		// orange's respawn think runs on the server's tick plus the lead, however far ahead orange's own clock is: on
		// its own tick it would run 0 to 8 ticks off.
		bool test_coop_spawn_respawn( ) {
			// however far ahead orange's clock is, the respawn lands on the same server tick.
			for( std::int32_t ahead = 0; ahead <= 8; ++ahead ) {
				SpawnPacer   pacer;
				std::int32_t think = 1000 + ahead + 120;  // orange's clock: 2 s after its death
				std::int32_t respawned{ };

				for( std::int32_t tick = 1000; tick < 1200 && !respawned; ++tick ) {
					if( !pacer.tick( tick, life_respawnable, think ) ) {
						// held: the game never runs it on orange's clock.
						if( think != -1 )
							return false;

						continue;
					}

					if( pacer.think_tick( ) != tick + spawn_lead_ticks )
						return false;

					respawned = tick;
					pacer.thought( life_alive, think );
				}

				if( respawned != 1000 + ahead + 120 - spawn_lead_ticks )
					return false;

				// the drop's first command runs on the respawn's clock, as if
				// the game hadn't paused.
				std::int32_t tick_base = 99999;
				bool         paused    = true;
				if( !pacer.command( true, tick_base, paused ) || tick_base != respawned + spawn_lead_ticks || paused ||
				    pacer.command( false, tick_base, paused ) )
					return false;
			}

			// a think already due runs at once, on the clock of the tick plus
			// the lead; a think the respawn sets again is held again.
			SpawnPacer   pacer;
			std::int32_t think = 50;
			if( !pacer.tick( 100, life_respawnable, think ) || pacer.think_tick( ) != 106 )
				return false;

			think = 300;
			pacer.thought( life_respawnable, think );

			if( think != -1 || pacer.held_think( ) != 300 )
				return false;

			// alive, the partner's own think is left alone.
			think = 400;
			return !pacer.tick( 101, life_alive, think ) && think == 400 && pacer.held_think( ) == 0;
		}

		// how PhysicsSimulate is told to run the oldest commands only.
		bool test_coop_spawn_simulate( ) {
			const spawn_simulate_t usual = paced_simulate( 1, 1 ), all = paced_simulate( 5, 2 ),
			                       held = paced_simulate( 0, 4 ), late = paced_simulate( -1, 3 ),
			                       one = paced_simulate( 1, 4 ), three = paced_simulate( 3, 5 ),
			                       none = paced_simulate( 0, 0 );

			return !usual.m_hold && usual.m_sim_ticks == 0 && !all.m_hold && all.m_sim_ticks == 0 && held.m_hold &&
			       late.m_hold && !one.m_hold && one.m_sim_ticks == 4 && !three.m_hold && three.m_sim_ticks == 3 &&
			       !none.m_hold && none.m_sim_ticks == 0;
		}

		// what one host drop came to.
		struct spawn_drop_t {
			bool         m_ok{ true };
			std::int32_t m_announced{ };  // the tick the schedule went out
			std::int32_t m_respawned{ };  // the server tick of the respawn
			std::int32_t m_landed{ };     // the server tick of the landing
			std::int32_t m_drop_ticks{ };
			std::int32_t m_first{ };  // the first paced command
		};

		// the server's side of one host drop.
		struct spawn_server_t {
			static constexpr std::int32_t drop_commands{ 72 };

			SpawnPacer   m_pacer;
			spawn_drop_t m_drop;
			std::int32_t m_next_command{ 500 };
			std::int32_t m_tick_base{ 900 };
			std::int32_t m_waiting{ };  // orange's commands not run yet
			std::int32_t m_ran_in_drop{ };

			// alive before: its commands run as they come.
			void run_alive( ) {
				for( std::int32_t tick = 880; tick < 900; ++tick ) {
					std::int32_t think = -1;
					m_pacer.tick( tick, life_alive, think );
					m_pacer.announce( tick, life_alive );
					bool paused{ };
					m_drop.m_ok = m_drop.m_ok && m_pacer.command( true, m_tick_base, paused ) &&
					              !m_pacer.simulate( tick, 1, true ).m_hold;
					m_pacer.ran( tick, m_next_command++, true, ++m_tick_base );
				}
			}

			// how many of the waiting commands this tick runs.
			std::int32_t commands_to_run( std::int32_t tick ) {
				const spawn_simulate_t step = m_pacer.simulate( tick, m_waiting, true );
				if( step.m_hold )
					return 0;

				return step.m_sim_ticks ? m_waiting - ( step.m_sim_ticks - 1 ) : m_waiting;
			}

			// runs them on the respawn's clock, unpaused, until the drop has landed.
			void run_commands( std::int32_t tick, std::int32_t run ) {
				for( ; run > 0; --run, --m_waiting ) {
					bool paused = true;
					if( !m_pacer.command( true, m_tick_base, paused ) || paused ||
					    ( m_ran_in_drop == 0 && m_tick_base != m_drop.m_respawned + spawn_lead_ticks ) )
						m_drop.m_ok = false;

					++m_tick_base;
					const bool landed = ++m_ran_in_drop >= drop_commands;
					if( m_pacer.ran( tick, m_next_command++, landed, m_tick_base ) )
						m_drop.m_landed = tick;
				}
			}
		};

		// one host drop: orange dies, the schedule goes out, its commands come in bursts and the server runs one per
		// tick, earliest first, so the 72 command drop takes 71 server ticks, as measured in game.
		spawn_drop_t run_spawn_drop( const std::int32_t* bursts, std::size_t burst_count ) {
			spawn_server_t server;
			server.run_alive( );

			// dead at tick 900, its respawn set for tick 1010 on its clock.
			std::int32_t think = 1010;
			std::uint8_t life  = life_respawnable;

			for( std::int32_t tick = 900, index = 0; tick < 1200 && !server.m_drop.m_landed; ++tick, ++index ) {
				// the respawn.
				if( server.m_pacer.tick( tick, life, think ) ) {
					life = life_alive;
					server.m_pacer.thought( life, think );
					server.m_drop.m_respawned = tick;
					server.m_tick_base        = 0;
				}

				// the schedule goes out.
				if( server.m_pacer.announce( tick, life ) ) {
					server.m_pacer.sent( true );
					server.m_drop.m_announced = tick;
					server.m_drop.m_first     = server.m_pacer.schedule( ).m_first_command;
				}

				server.m_waiting += bursts[ static_cast< std::size_t >( index ) % burst_count ];
				const std::int32_t run = server.commands_to_run( tick );

				// held until the start, then one a tick: the buffer from the
				// dead time keeps it fed.
				if( server.m_drop.m_respawned && tick >= server.m_drop.m_respawned && run != 1 )
					server.m_drop.m_ok = false;

				if( !server.m_drop.m_respawned && run != 0 )
					server.m_drop.m_ok = false;

				server.run_commands( tick, run );
			}

			server.m_drop.m_drop_ticks = server.m_pacer.drop_ticks( );
			return server.m_drop;
		}

		// a pause stops the pacing; orange's client is told once.
		bool pause_stops_pacing( ) {
			SpawnPacer   pacer;
			std::int32_t think = -1;
			pacer.tick( 10, life_alive, think );
			pacer.ran( 10, 40, true, 50 );
			think = 200;
			pacer.tick( 11, life_respawnable, think );

			if( !pacer.announce( 11, life_respawnable ) )
				return false;

			pacer.sent( true );

			if( !pacer.pacing( ) || !pacer.simulate( 12, 3, true ).m_hold || pacer.simulate( 13, 3, false ).m_hold ||
			    pacer.pacing( ) || !pacer.take_stop( ) || pacer.take_stop( ) )
				return false;

			return true;
		}

		// a schedule that didn't go out paces nothing; one too close to the respawn isn't sent; a reset tells orange.
		bool unsent_schedule_paces_nothing( ) {
			SpawnPacer   late;
			std::int32_t think = -1;
			late.tick( 10, life_alive, think );
			late.ran( 10, 40, true, 50 );
			think = 18;
			late.tick( 11, life_respawnable, think );

			if( late.announce( 11, life_respawnable ) )
				return false;

			think = 200;
			late.tick( 12, life_respawnable, think );

			if( !late.announce( 12, life_respawnable ) )
				return false;

			late.sent( false );

			if( late.pacing( ) || late.simulate( 13, 3, true ).m_hold )
				return false;

			late.announce( 13, life_respawnable );
			late.sent( true );
			late.reset( );

			return !late.pacing( ) && late.held_think( ) == 0 && late.take_stop( );
		}

		bool test_coop_spawn_drop( ) {
			// steady, bursty, and long gaps: orange's connection doesn't matter.
			static constexpr std::int32_t steady[]{ 1 };
			static constexpr std::int32_t bursty[]{ 0, 2, 0, 3, 1, 0, 0, 2 };
			static constexpr std::int32_t gaps[]{ 0, 0, 0, 0, 5, 0, 0, 3 };

			for( const auto& [ bursts, count ] :
			     { std::pair{ steady, std::size( steady ) }, std::pair{ bursty, std::size( bursty ) },
			       std::pair{ gaps, std::size( gaps ) } } ) {
				const spawn_drop_t drop = run_spawn_drop( bursts, count );
				if( !drop.m_ok || drop.m_announced != 900 || drop.m_first != 520 ||
				    drop.m_respawned != 1010 - spawn_lead_ticks || drop.m_drop_ticks != 71 ||
				    drop.m_landed != drop.m_respawned + 71 )
					return false;
			}

			// what stops the pacing, and what never starts it.
			return pause_stops_pacing( ) && unsent_schedule_paces_nothing( );
		}

		// the full update hold: notice, hold, and its ways out.
		bool test_coop_spawn_hold( ) {
			using step_t     = spawn_hold_step_t;
			const bool start = spawn_hold_step( true, 0.25f, false, false, -1, 0.0f ) == step_t::notice &&
			                   spawn_hold_step( true, 0.1f, false, false, -1, 0.0f ) == step_t::none &&
			                   spawn_hold_step( false, 0.5f, false, false, -1, 0.0f ) == step_t::none &&
			                   spawn_hold_step( true, 0.5f, true, false, -1, 0.0f ) == step_t::none;
			const bool notice =
			    spawn_hold_step( true, 0.25f, false, false, 0, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_frames - 1, 0.0f ) == step_t::none &&
			    spawn_hold_step( true, 0.25f, false, false, spawn_hold_notice_frames, 0.0f ) == step_t::hold &&
			    spawn_hold_step( false, 0.25f, false, false, 2, 0.0f ) == step_t::release &&
			    spawn_hold_step( true, 0.25f, true, false, 2, 0.0f ) == step_t::release;
			const bool hold = spawn_hold_step( true, 0.25f, true, true, 4, 1.0f ) == step_t::none &&
			                  spawn_hold_step( false, 0.25f, true, true, 4, 1.0f ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, true, true, 4, spawn_hold_seconds ) == step_t::resume &&
			                  spawn_hold_step( true, 0.25f, false, true, 4, 1.0f ) == step_t::release;

			return start && notice && hold;
		}

		// orange's client: the acknowledged command follows the schedule.
		bool test_coop_spawn_prediction( ) {
			const spawn_schedule_t schedule{ 501, 2000 };
			if( scheduled_command( schedule, 1990 ) != 500 || scheduled_command( schedule, 2000 ) != 501 ||
			    scheduled_command( schedule, 2010 ) != 511 || schedule_over( schedule, 2000 + spawn_pace_ticks - 1 ) ||
			    !schedule_over( schedule, 2000 + spawn_pace_ticks ) )
				return false;

			// held commands aren't acknowledged; never below the last snapshot's.
			std::int32_t ack = 510;
			if( !correct_acknowledged( schedule, 1999, 495, ack ) || ack != 500 )
				return false;

			ack = 510;
			if( !correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 1999, 505, ack ) || ack != 505 )
				return false;

			// on schedule, or late commands that ran at once: nothing changes.
			ack = 511;
			if( correct_acknowledged( schedule, 2010, 509, ack ) || ack != 511 )
				return false;

			ack = 505;
			if( correct_acknowledged( schedule, 2010, 504, ack ) || ack != 505 )
				return false;

			// the schedule is over.
			ack = 900;
			if( correct_acknowledged( schedule, 2000 + spawn_pace_ticks, 495, ack ) || ack != 900 )
				return false;

			char line[ 32 ];
			return format_spawn_schedule( schedule, line, sizeof( line ) ) &&
			       std::strcmp( line, "schedule 501 2000" ) == 0 && !format_spawn_schedule( schedule, line, 8 );
		}

		// outside the game nothing is installed, taken or counted.
		bool coop_spawn_stays_out( ) {
			CoopSpawn              fix;
			ConsoleCommandRegistry commands;
			fix.set_enabled( true );
			const char* const words[]{ "schedule", "501", "2000" };

			// no modules: install fails and no line is taken.
			if( fix.install( portal2_modules_t{ }, Portal2Interfaces{ }, commands ) || fix.installed( ) ||
			    fix.receive( 3, words ) )
				return false;

			// a frame counts nothing.
			game_state_t state{ };
			state.m_coop_role = coop_role_t::host;
			fix.frame( state, 0.016f );
			char text[ 160 ];
			fix.describe( text, sizeof( text ) );

			if( std::strstr( text, "0 respawns" ) == nullptr )
				return false;

			return true;
		}

		// server.dll and engine.dll.
		bool coop_spawn_on_windows( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// server.dll deb9fc30: CPortal_Player's constructor up to its
			// vtable (0x10670b2c) and next field store.
			static constexpr std::uint8_t constructor[]{ 0x55, 0x8b, 0xec, 0x51, 0x53, 0x56, 0x57, 0x8b, 0xf1, 0xe8,
			                                             0x72, 0xf9, 0xff, 0xff, 0xc7, 0x86, 0x58, 0x13, 0x00, 0x00,
			                                             0xa8, 0xe8, 0x66, 0x10, 0xc7, 0x06, 0x2c, 0x0b, 0x67, 0x10,
			                                             0xc7, 0x86, 0x20, 0x12, 0x00, 0x00, 0x1c, 0x0b, 0x67, 0x10 };

			// engine.dll 49ac3268: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t acks[]{
			    0xe8, 0x04, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xf9, 0xc1, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xec, 0xc1, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0xe1, 0xc1, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x0d, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x19, 0x57, 0xe8, 0xcd, 0xc1, 0x00, 0x00 };

			// the same in engine.dll a9c3aa41, build 27196539: the
			// prediction comes through edx, not ecx.
			static constexpr std::uint8_t new_acks[]{
			    0xe8, 0xb9, 0xc2, 0x00, 0x00, 0x8d, 0xb0, 0x0c, 0x4a, 0x00, 0x00, 0xe8, 0xae, 0xc2, 0x00,
			    0x00, 0x8b, 0x36, 0x2b, 0xb0, 0x04, 0x4a, 0x00, 0x00, 0xe8, 0xa1, 0xc2, 0x00, 0x00, 0x8b,
			    0xb8, 0xc4, 0x00, 0x00, 0x00, 0xe8, 0x96, 0xc2, 0x00, 0x00, 0x2b, 0xb8, 0x08, 0x4a, 0x00,
			    0x00, 0x8b, 0x15, 0xdc, 0x01, 0x50, 0x10, 0x8b, 0x1a, 0x57, 0xe8, 0x82, 0xc2, 0x00, 0x00 };
			return matches_recorded( game.portal_player_constructor, constructor, sizeof( constructor ) ) &&
			       Address( constructor ).at< std::uint32_t >( game.xref_portal_player_vtable ) == 0x10670b2cu &&
			       matches_recorded( game.client_state_acks, acks, sizeof( acks ) ) &&
			       matches_recorded( game.client_state_acks, new_acks, sizeof( new_acks ) ) &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_command_ack ) == 0x4a0c &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_last_command_ack ) == 0x4a04 &&
			       Address( acks ).at< std::int32_t >( game.xref_client_state_server_tick ) == 0xc4 &&
			       game.player_physics_simulate_slot == 108 && game.player_run_command_slot == 453 &&
			       engine.base_entity_think_slot == 51 && game.prediction_packet_slot == 4;
		}

		// server.so and engine.so.
		bool coop_spawn_on_linux( const game::fixes_signatures_t& game, const game::engine_signatures_t& engine ) {
			// server.so cf5326a7: CPortal_Player's constructor storing its
			// vtable (0xde3b10) and three base vtables.
			static constexpr std::uint8_t linux_constructor[]{
			    0x8b, 0x45, 0x08, 0x83, 0xec, 0x0c, 0xc7, 0x00, 0x10, 0x3b, 0xde, 0x00, 0x05, 0xdc, 0x13, 0x00, 0x00,
			    0xc7, 0x80, 0x5c, 0xfe, 0xff, 0xff, 0x84, 0x43, 0xde, 0x00, 0xc7, 0x80, 0x84, 0xfe, 0xff, 0xff, 0x98,
			    0x43, 0xde, 0x00, 0xc7, 0x80, 0x8c, 0xfe, 0xff, 0xff, 0xb8, 0x43, 0xde, 0x00, 0xc7, 0x40, 0x94 };

			// engine.so 3bdd4bf7: CL_PreprocessEntities' acknowledgement sums.
			static constexpr std::uint8_t linux_acks[]{
			    0xe8, 0x71, 0x09, 0x01, 0x00, 0x8b, 0x98, 0xf0, 0x49, 0x00, 0x00, 0xe8, 0x66, 0x09,
			    0x01, 0x00, 0x2b, 0x98, 0xe8, 0x49, 0x00, 0x00, 0xe8, 0x5b, 0x09, 0x01, 0x00, 0x8b,
			    0xb0, 0xb8, 0x00, 0x00, 0x00, 0xe8, 0x50, 0x09, 0x01, 0x00, 0x8b, 0x3d, 0xf4, 0xa8,
			    0xa8, 0x00, 0x2b, 0xb0, 0xec, 0x49, 0x00, 0x00, 0x8b, 0x07, 0x8b, 0x68, 0x14 };
			return matches_recorded( game.portal_player_constructor, linux_constructor, sizeof( linux_constructor ) ) &&
			       Address( linux_constructor ).at< std::uint32_t >( game.xref_portal_player_vtable ) == 0xde3b10u &&
			       matches_recorded( game.client_state_acks, linux_acks, sizeof( linux_acks ) ) &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_command_ack ) == 0x49f0 &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_last_command_ack ) == 0x49e8 &&
			       Address( linux_acks ).at< std::int32_t >( game.xref_client_state_server_tick ) == 0xb8 &&
			       game.player_physics_simulate_slot == 109 && game.player_run_command_slot == 454 &&
			       engine.base_entity_think_slot == 52 && game.prediction_packet_slot == 5;
		}

		// outside the game it installs nothing and takes no line; the
		// signatures match the recorded bytes of the OS's binaries.
		bool test_coop_spawn_install( ) {
			const game::engine_signatures_t& engine = game::portal2_engine_signatures( );
			const game::fixes_signatures_t&  game   = game::portal2_fixes_signatures( );
			if( !coop_spawn_stays_out( ) )
				return false;

			// one OS's bytes, offsets and slots all hold.
			return coop_spawn_on_windows( game, engine ) || coop_spawn_on_linux( game, engine );
		}

		struct load_call_t {
			const std::uint8_t* m_call;
			std::size_t         m_call_size;
			const std::uint8_t* m_load;
			std::size_t         m_load_size;
			std::uintptr_t      m_site_at;
			std::uintptr_t      m_load_at;
		};

		// the signatures match one OS's bytes, and the call there, placed at site_at, goes to LoadPlugin at load_at.
		bool load_call_holds( const game::fixes_signatures_t& game, const load_call_t& bytes ) {
			if( !matches_recorded( game.server_plugin_load_call, bytes.m_call, bytes.m_call_size ) ||
			    !matches_recorded( game.server_plugin_load, bytes.m_load, bytes.m_load_size ) )
				return false;

			const Address        site   = Address( bytes.m_call ).add( game.xref_server_plugin_load_call );
			const std::uintptr_t target = site.rel32( 1 ).as< std::uintptr_t >( ) -
			                              reinterpret_cast< std::uintptr_t >( bytes.m_call ) + bytes.m_site_at;

			return *site.as< const std::uint8_t* >( ) == 0xe8 && target == bytes.m_load_at;
		}

		// the server plugin block's signatures against their recorded bytes (docs/re/server_plugins.md): LoadPlugins'
		// call into LoadPlugin in both engines.
		bool test_server_plugin_signatures( ) {
			const game::fixes_signatures_t& game = game::portal2_fixes_signatures( );
			if( !game.server_plugin_load_call || !game.server_plugin_load )
				return false;

			static constexpr std::uint8_t windows_call[]{
			    0x6a, 0x00, 0x68, 0xe0, 0x5b, 0x37, 0x10, 0x8b, 0xce, 0xe8, 0xb3, 0x63, 0x14, 0x00, 0x85,
			    0xc0, 0x74, 0x1a, 0x68, 0x90, 0x66, 0x34, 0x10, 0x68, 0xe0, 0x5b, 0x37, 0x10, 0x8b, 0xce,
			    0xe8, 0x9e, 0x63, 0x14, 0x00, 0x8b, 0x4d, 0xfc, 0x50, 0xe8, 0x55, 0xfe, 0xff, 0xff };
			static constexpr std::uint8_t windows_load[]{
			    0x55, 0x8b, 0xec, 0x53, 0x56, 0x57, 0x68, 0x90, 0x00, 0x00, 0x00, 0x8b, 0xf1, 0xe8, 0x7e, 0xbf,
			    0x07, 0x00, 0x33, 0xff, 0x83, 0xc4, 0x04, 0x3b, 0xc7, 0x74, 0x1a, 0x89, 0xb8, 0x84, 0x00, 0x00,
			    0x00, 0x89, 0xb8, 0x8c, 0x00, 0x00, 0x00, 0xc6, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0xc6, 0x00 };
			static constexpr std::uint8_t linux_call[]{
			    0x6a, 0x00, 0x68, 0x35, 0x3c, 0x82, 0x00, 0x56, 0xe8, 0x7f, 0x44, 0x05, 0x00, 0x83, 0xc4, 0x10,
			    0x85, 0xc0, 0x74, 0x1f, 0x83, 0xec, 0x04, 0x68, 0x82, 0xba, 0x7b, 0x00, 0x68, 0x35, 0x3c, 0x82,
			    0x00, 0x56, 0xe8, 0x65, 0x44, 0x05, 0x00, 0x5a, 0x59, 0x50, 0x57, 0xe8, 0xec, 0xfd, 0xff, 0xff };
			static constexpr std::uint8_t linux_load[]{
			    0x57, 0x56, 0x53, 0x83, 0xec, 0x1c, 0x8b, 0x74, 0x24, 0x2c, 0x68, 0x90, 0x00,
			    0x00, 0x00, 0xe8, 0xbc, 0xe0, 0xd4, 0xff, 0xc7, 0x80, 0x84, 0x00, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0x00, 0x89, 0xc3, 0xc7, 0x80, 0x8c, 0x00, 0x00, 0x00, 0x00,
			    0x00, 0x00, 0x00, 0xc6, 0x80, 0x80, 0x00, 0x00, 0x00, 0x00, 0xc6, 0x00, 0x00 };

			return load_call_holds( game, { windows_call, sizeof( windows_call ), windows_load, sizeof( windows_load ),
			                                0x1013828fu, 0x10138110u } ) ||
			       load_call_holds( game, { linux_call, sizeof( linux_call ), linux_load, sizeof( linux_load ),
			                                0x568c54u, 0x568a70u } );
		}

		// what the block lists, how it names a plugin, and its p2sr_status text.
		bool test_plugin_block( ) {
			char name[ 32 ];

			// a plugin is named after its file, without folders or extension.
			plugin_name( "addons/sar", name, sizeof( name ) );

			if( std::strcmp( name, "sar" ) != 0 )
				return false;

			plugin_name( "C:\\plugins\\my.plugin.dll", name, sizeof( name ) );

			if( std::strcmp( name, "my.plugin" ) != 0 )
				return false;

			plugin_name( "addons/.hidden", name, sizeof( name ) );

			if( std::strcmp( name, ".hidden" ) != 0 )
				return false;

			// the status with the block off, and on with nothing tried.
			blocked_plugins_t blocked{ };
			char              text[ 400 ];
			plugin_block_status( blocked, false, "its signatures aren't known on this OS yet", text, sizeof( text ) );

			if( std::strcmp( text, "not blocked, its signatures aren't known on this OS yet; a plugin that loads makes "
			                       "the run unverified" ) != 0 )
				return false;

			plugin_block_status( blocked, true, nullptr, text, sizeof( text ) );

			if( std::strcmp( text, "blocked, none tried to load" ) != 0 )
				return false;

			// an empty file isn't listed, the same file counts once, and past
			// the list's room plugins are only counted.
			if( add_blocked_plugin( blocked, "" ) || add_blocked_plugin( blocked, nullptr ) ||
			    !add_blocked_plugin( blocked, "addons/sar" ) || !add_blocked_plugin( blocked, "addons/sar" ) ||
			    !add_blocked_plugin( blocked, "addons/other.dll" ) || blocked.m_count.load( ) != 2 )
				return false;

			plugin_block_status( blocked, true, nullptr, text, sizeof( text ) );

			if( std::strcmp( text, "blocked 2: sar (addons/sar), other (addons/other.dll)" ) != 0 )
				return false;

			for( std::size_t index = 0; index < blocked_plugins_t::max_plugins; ++index )
				add_blocked_plugin( blocked, ( "addons/p" + std::to_string( index ) ).c_str( ) );

			return blocked.m_count.load( ) == blocked_plugins_t::max_plugins && blocked.m_dropped == 2;
		}

		constexpr test_t tests[]{
		    { "fixes_load_trace", test_load_trace },
		    { "fixes_load_uncap", test_load_uncap },
		    { "fixes_load_screen_delays", test_load_screen_delays },
		    { "fixes_frame_target", test_frame_target },
		    { "fixes_phase", test_frame_phase_carry },
		    { "fixes_frame_limiter_game_time", test_frame_limiter_game_time },
		    { "fixes_frame_wait_game_time", test_frame_wait_game_time },
		    { "fixes_frame_due", test_frame_due },
		    { "fixes_frame_carry_minimum", test_frame_carry_minimum },
		    { "fixes_call_gap", test_call_gap },
		    { "fixes_latency_pacer", test_latency_pacer },
		    { "fixes_latency_path_choice", test_latency_path_choice },
		    { "fixes_latency_present_ids", test_latency_present_ids },
		    { "fixes_latency_frames", test_latency_frames },
		    { "fixes_present_handoff", test_present_handoff },
		    { "fixes_vulkan_layer_manifest", test_vulkan_layer_manifest },
		    { "fixes_spin_margin", test_spin_margin },
		    { "fixes_vgui_shadow_skip_maps", test_vgui_shadow_skip_maps },
		    { "fixes_qpc", test_qpc },
		    { "fixes_frustum", test_projected_frustum_views },
		    { "fixes_flashlight_flush", test_flashlight_bucket_flush },
		    { "fixes_xinput_throttle", test_xinput_throttle },
		    { "fixes_occlusion_skip", test_occlusion_skip },
		    { "fixes_vgui_shadow_skip_signatures", test_vgui_shadow_skip_signatures },
		    { "fixes_signatures", test_fix_signatures },
		    { "fixes_unavailable_before_install", test_fixes_unavailable_before_install },
		    { "fixes_display_handover", test_display_handover },
		    { "fixes_shadow_depth_reuse_reset", test_shadow_depth_reuse_reset },
		    { "fixes_performance_rows", test_performance_rows },
		    { "fixes_hold_fov", test_hold_fov },
		    { "fixes_hold_viewmodel_fov", test_hold_viewmodel_fov },
		    { "fixes_sar_chat_filter", test_sar_chat_filter },
		    { "fixes_say_text2_text", test_say_text2_text },
		    { "fixes_coop_hud", test_coop_hud },
		    { "fixes_stock_cm_timer", test_stock_cm_timer },
		    { "fixes_ugc_download_signatures", test_ugc_download_signatures },
		    { "fixes_ugc_download_guard", test_ugc_download_guard },
		    { "fixes_help_text", test_help_text },
		    { "fixes_viewmodel_signatures", test_viewmodel_signatures },
		    { "fixes_viewmodel_options", test_viewmodel_options },
		    { "fixes_dialogue_mute_row", test_dialogue_mute_row },
		    { "fixes_angle_decay", test_angle_decay },
		    { "fixes_raw_mouse_equality", test_raw_mouse_equality },
		    { "fixes_raw_mouse_capture", test_raw_mouse_capture },
		    { "fixes_dropped_mouse_read", test_dropped_mouse_read },
		    { "fixes_count_divider", test_count_divider },
		    { "fixes_raw_mouse_row", test_raw_mouse_row },
		    { "fixes_server_fix_signatures", test_server_fix_signatures },
		    { "fixes_heavy_entities", test_heavy_entities },
		    { "fixes_entity_serials", test_entity_serials },
		    { "fixes_steam_logon_kept", test_steam_logon_kept },
		    { "fixes_server_fix_rows", test_server_fix_rows },
		    { "fixes_no_focus_sleep", test_no_focus_sleep },
		    { "fixes_splitscreen_fullscreen", test_splitscreen_fullscreen },
		    { "fixes_pipsplit_hold", test_pipsplit_hold },
		    { "fixes_crosshair_scale", test_crosshair_scale },
		    { "fixes_stock_crosshair_dots", test_stock_crosshair_dots },
		    { "fixes_frametime_uncap", test_frametime_uncap },
		    { "fixes_coop_spawn_respawn", test_coop_spawn_respawn },
		    { "fixes_coop_spawn_simulate", test_coop_spawn_simulate },
		    { "fixes_coop_spawn_drop", test_coop_spawn_drop },
		    { "fixes_coop_spawn_hold", test_coop_spawn_hold },
		    { "fixes_coop_spawn_prediction", test_coop_spawn_prediction },
		    { "fixes_coop_spawn_install", test_coop_spawn_install },
		    { "fixes_server_plugin_signatures", test_server_plugin_signatures },
		    { "fixes_plugin_block", test_plugin_block },
		};
	}

	test_table_t fixes_tests( ) noexcept {
		return make_table( tests );
	}
}
