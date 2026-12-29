#pragma once

namespace p2sr::os {

	// counts the mouse messages the game thread takes from its queue (WM_INPUT and WM_MOUSE*), for the frame trace
	// (docs/re/latency.md): a message hook on that thread, only between start( ) and stop( ). on Linux SDL delivers the
	// mouse without them, so none are counted.
	class MouseMessageCount {
	public:
		using counted_fn_t = void ( * )( void* context );

		MouseMessageCount( ) = default;
		~MouseMessageCount( );
		MouseMessageCount( const MouseMessageCount& )            = delete;
		MouseMessageCount& operator=( const MouseMessageCount& ) = delete;

		// on the game thread: calls counted there for each of its messages, with a context that outlives the count.
		// false when this OS can't count them.
		bool start( counted_fn_t counted, void* context );
		void stop( );

	private:
		void* m_hook{ };
	};

}
