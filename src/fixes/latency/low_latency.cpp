#include "low_latency.h"

#include "client.h"
#include "console.h"
#include "fixes.h"
#include "latency/frame_limiter.h"
#include "report.h"
#include "run/run_mode.h"
#include "vulkan_layer.h"

#include <cstdio>
#include <cstdlib>

namespace p2sr {
	namespace {
		const char* priority_word( bool wanted, bool raised ) noexcept {
			if( !wanted )
				return "own";

			return raised ? "raised" : "not_raised";
		}
	}

	LowLatency::LowLatency( )
	    : Feature{ "low_latency",
	               "start each frame just in time when frames would queue behind the GPU or the display, so less time "
	               "passes between reading your input and showing the frame, and raise the game's and the renderer's "
	               "thread priority; only when frames start changes, never game time; steps aside while NVIDIA Reflex "
	               "or AMD Anti-Lag 2 (Video) runs" } {
		row( "Frame rate & latency", "Low latency", "Starts each frame just in time when it would have to wait." );
		performance( );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
		after< FrameLimiter >( );
	}

	void LowLatency::install( ) {
		ConsoleCommandRegistry& commands = get< Fixes >( ).commands( );
		commands.add( "p2sr_pacing_test",
		              "Development: Low latency paces every frame start this many milliseconds apart, whatever the "
		              "Presents say; 0 gives the pacing back: p2sr_pacing_test <ms>.",
		              &pacing_test_command );
		commands.add( "p2sr_latency_timings",
		              "Development: collect NVIDIA's own times of each frame (1), stop (0) or print their medians: "
		              "p2sr_latency_timings [0|1].",
		              &latency_timings_command );

		if( !get< FrameLimiter >( ).wait_available( ) )
			fail( "needs the frame limiter's wait, which isn't available on this build" );
	}

	void LowLatency::set_enabled( bool on ) {
		get< FrameLimiter >( ).set_low_latency( on );
	}

	std::string LowLatency::status( ) const {
		const std::string holds = works( ) ? detail( ) : "";
		return "low latency: " + ( holds.empty( ) ? "off" : holds );
	}

	std::string LowLatency::detail( ) const {
		const FrameLimiter&  limiter = get< FrameLimiter >( );
		const latency_path_t path    = limiter.latency_path( );
		if( !on( ) && path == latency_path_t::client )
			return { };

		const VulkanLayer& layer    = vulkan_layer( );
		const char*        priority = limiter.priority_raised( ) ? "raised" : "unchanged";
		char               text[ 256 ]{ };

		// the driver waits.
		if( path != latency_path_t::client ) {
			std::snprintf( text, sizeof( text ), "%s%s, %llu driver waits, %llu timed out; priority %s",
			               latency_path_name( path ), layer.boosting( ) ? " + boost" : "",
			               static_cast< unsigned long long >( layer.sleeps( ) ),
			               static_cast< unsigned long long >( layer.timeouts( ) ), priority );

			return text;
		}

		// the client waits: the layer has a way of its own only while the pacing test forces ours.
		const char*         why   = layer.path( ) != latency_path_t::client ? "p2sr_pacing_test" : layer.problem( );
		const std::uint32_t timed = limiter.present_timing( ).m_presents.load( std::memory_order_relaxed );

		std::snprintf( text, sizeof( text ),
		               "client pacing, interval %.3f ms, %llu frames paced, %u Presents timed; priority %s; no Reflex or "
		               "Anti-Lag 2: %s",
		               limiter.pace_interval_ms( ), static_cast< unsigned long long >( limiter.paced( ) ), timed,
		               priority, why );

		return text;
	}

	const char* LowLatency::pacing_word( const FrameLimiter& limiter ) const noexcept {
		if( !works( ) )
			return "unavailable";

		switch( limiter.latency_path( ) ) {
		case latency_path_t::reflex:
			return vulkan_layer( ).boosting( ) ? "reflex_boost" : "reflex";

		case latency_path_t::anti_lag:
			return "anti_lag_2";

		default:
			return on( ) ? "client" : state_word( );
		}
	}

	void LowLatency::report( Report& report ) const {
		const FrameLimiter& limiter = get< FrameLimiter >( );
		const double        forced  = limiter.forced_pace_interval( ) * 1000.0;

		report.state( "frame_pacing", pacing_word( limiter ) );
		report.value( "low_latency", on( ) );
		report.value( "forced_ms", forced );
		report.value( "game_priority", priority_word( on( ), limiter.priority_raised( ) ) );
		report.value( "present_priority", priority_word( on( ), limiter.present_timing( ).m_priority_raised ) );
	}

	// -- the commands --

	void LowLatency::pacing_test_command( const sdk::CCommand& command ) {
		const double milliseconds = command.ArgC( ) == 2 ? std::atof( command.Arg( 1 ) ) : -1.0;
		const bool   valid        = milliseconds >= 0.0 && milliseconds <= 100.0;

		// forcing the pacing is refused in run mode. giving it back works in every mode.
		FrameLimiter& limiter = g_client.get< FrameLimiter >( );
		if( valid && ( milliseconds == 0.0 || g_client.get< run_mode::RunMode >( ).may_develop( "p2sr_pacing_test" ) ) )
			limiter.force_pace_interval( milliseconds / 1000.0 );

		console_print( "[p2sr] low_latency pacing forced to %.3f ms; 0 is off (p2sr_pacing_test <0..100 ms>)\n",
		               limiter.forced_pace_interval( ) * 1000.0 );
	}

	void LowLatency::latency_timings_command( const sdk::CCommand& command ) {
		VulkanLayer& layer = vulkan_layer( );

		// start or stop collecting.
		bool collect{ };
		if( parse_toggle( command, collect ) ) {
			layer.collect_timings( collect );
			console_print( "[p2sr] latency timings %s\n", collect ? "collecting" : "stopped" );

			return;
		}

		// print what there is.
		char summary[ 384 ];

		if( layer.timings_summary( summary, sizeof( summary ) ) )
			console_print( "[p2sr] latency timings: %s\n", summary );
		else
			console_print( "[p2sr] latency timings: none (an NVIDIA GPU with the client's Vulkan layer, after "
			               "p2sr_latency_timings 1)\n" );
	}

}
