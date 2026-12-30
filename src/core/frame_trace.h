#pragma once

#include "component.h"
#include "frame_metrics.h"
#include "mouse_message_count.h"

#include <memory>

// p2sr_trace: records every frame's times and input, and writes them down.
namespace p2sr {
	class FrameTrace : public SelfAdding< FrameTrace, Component > {
	public:
		FrameTrace( );

		void install( ) override;
		void remove( ) override;

		// what the frames are timed into, also for the HUD's readouts; null without the memory for it.
		FrameMetrics* metrics( ) const noexcept {
			return m_metrics.get( );
		}

	private:
		// p2sr_trace 0|1, served by the engine bridge: 1 records frame times, 0 writes them to
		// <user data>/logs/frame_metrics.csv.
		void trace( bool enabled );
		void start_trace( );
		void stop_trace( );
		void print_summary( ) const;

		std::unique_ptr< FrameMetrics > m_metrics;
		os::MouseMessageCount           m_mouse_messages;  // only while a trace runs
	};
}
