#pragma once

namespace p2sr {
	class FrameMetrics;

	// counts the mouse messages the game thread takes from its queue, for
	// the frame trace (#1161): WM_INPUT and the WM_MOUSE* messages its
	// input system pumps every frame (docs/re/latency.md). on Windows a
	// message hook on that thread does it, only between start( ) and
	// stop( ), so nothing runs while the trace is off. Linux delivers the
	// mouse through SDL with no message per report, and counts nothing.
	class MouseMessageCount {
	public:
		MouseMessageCount( ) = default;
		~MouseMessageCount( );
		MouseMessageCount( const MouseMessageCount& )            = delete;
		MouseMessageCount& operator=( const MouseMessageCount& ) = delete;

		// on the game thread: counts its messages into metrics, which
		// outlives the count. false when this OS can't count them.
		bool start( FrameMetrics* metrics );
		void stop( );

	private:
		void* m_hook{ };
	};
}
