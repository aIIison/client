#include "frame_trace.h"

#include "bridge/engine_bridge.h"
#include "callback.h"
#include "client.h"
#include "console.h"
#include "game_display.h"
#include "vulkan_layer.h"

#include <cstddef>
#include <filesystem>
#include <new>
#include <string>
#include <system_error>

namespace p2sr {
	FrameTrace::FrameTrace( ) : SelfAdding{ "frame_trace", stage_t::start } {
		needs< GameDisplay >( );
	}

	// every frame the bridge sees is recorded, with or without the performance fixes.
	void FrameTrace::install( ) {
		m_metrics.reset( new( std::nothrow ) FrameMetrics{ } );

		if( !m_metrics ) {
			fail( "no memory for the frames, so there is no p2sr_trace" );
			return;
		}

		game( ).set_frame_trace( m_metrics.get( ), member_callback< &FrameTrace::trace >, this );
		get< GameDisplay >( ).render( ).set_frame_trace( m_metrics.get( ) );
		vulkan_layer( ).frame_ends( ).set_metrics( m_metrics.get( ) );
	}

	void FrameTrace::remove( ) {
		get< GameDisplay >( ).render( ).set_frame_trace( nullptr );
		vulkan_layer( ).frame_ends( ).set_metrics( nullptr );
		m_mouse_messages.stop( );
	}

	void FrameTrace::trace( bool enabled ) {
		if( enabled )
			start_trace( );
		else
			stop_trace( );
	}

	// the game thread's mouse messages are counted only while tracing.
	void FrameTrace::start_trace( ) {
		const bool counts =
		    m_mouse_messages.start( member_callback< &FrameMetrics::record_mouse_message >, m_metrics.get( ) );

		m_metrics->set_counting_mouse( counts );
		m_metrics->set_tracing( true );

		console_print( "[p2sr] tracing frames; p2sr_trace 0 writes logs/frame_metrics.csv\n" );
	}

	// the buffer keeps earlier traces, and all of it goes to the user data folder, never next to the game.
	void FrameTrace::stop_trace( ) {
		m_mouse_messages.stop( );
		m_metrics->set_tracing( false );

		// write every frame kept.
		std::error_code             error;
		const std::filesystem::path folder = std::filesystem::u8path( client( ).user_data( ) ) / "logs";
		std::filesystem::create_directories( folder, error );

		const std::string path    = ( folder / "frame_metrics.csv" ).u8string( );
		const bool        written = m_metrics->dump( path );

		console_print( "[p2sr] metrics %s: %s\n", written ? "written" : "write failed", path.c_str( ) );
		print_summary( );
	}

	// the trace that ended, in one line scripts/latency_bench.ps1 reads.
	void FrameTrace::print_summary( ) const {
		const frame_summary_t summary = m_metrics->summary( );

		// input to display is the driver's own word that a frame was shown, through the client's Vulkan layer.
		// without any, the line ends with why.
		const char* no_display = summary.m_display_frames ? nullptr : vulkan_layer( ).display_problem( );

		const char* before_why = no_display ? "; none: " : "";

		console_print(
		    "[p2sr] trace summary: frames %u, average %.1f fps, 1%% low %.1f fps, 0.1%% low %.1f fps, frame "
		    "time sd %.3f ms; "
		    "input to present (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms; mouse messages per frame "
		    "(%u frames) average %.2f max %u; "
		    "input to display (%u frames) p50 %.3f p90 %.3f p99 %.3f max %.3f ms%s%s\n",
		    static_cast< unsigned >( summary.m_frames ), summary.m_average_fps, summary.m_low_1_fps,
		    summary.m_low_01_fps, summary.m_frame_sd_ms, static_cast< unsigned >( summary.m_latency_frames ),
		    summary.m_latency_p50_ms, summary.m_latency_p90_ms, summary.m_latency_p99_ms, summary.m_latency_max_ms,
		    static_cast< unsigned >( summary.m_mouse_frames ), summary.m_mouse_average, summary.m_mouse_max,
		    static_cast< unsigned >( summary.m_display_frames ), summary.m_display_p50_ms, summary.m_display_p90_ms,
		    summary.m_display_p99_ms, summary.m_display_max_ms, before_why, no_display ? no_display : "" );
	}
}
