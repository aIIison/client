#include "tests.h"
#include "latency/display_handover.h"
#include "json.h"
#include "latency/latency_pacer.h"
#include "latency_vendor.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"
#include "pattern.h"
#include "fixes_test_support.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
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
			const bool old_nvidia  = client_because( choose_path( vendor_nvidia, false, true, true, false ),
			                                         "VK_NV_low_latency2" );
			const bool no_ids      = client_because( choose_path( vendor_nvidia, true, false, true, false ), "present_id" );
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

		constexpr test_t tests[]{
		    { "fixes_latency_pacer", test_latency_pacer },
		    { "fixes_latency_path_choice", test_latency_path_choice },
		    { "fixes_latency_present_ids", test_latency_present_ids },
		    { "fixes_latency_frames", test_latency_frames },
		    { "fixes_present_handoff", test_present_handoff },
		    { "fixes_vulkan_layer_manifest", test_vulkan_layer_manifest },
		    { "fixes_display_handover", test_display_handover },
		};
	}

	test_table_t latency_tests( ) noexcept {
		return make_table( tests );
	}
}
