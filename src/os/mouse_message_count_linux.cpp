#include "mouse_message_count.h"

namespace p2sr::os {

	MouseMessageCount::~MouseMessageCount( ) {
		stop( );
	}

	// SDL hands the game the mouse's motion in events of its own, not one
	// window message per report; there is nothing to count.
	bool MouseMessageCount::start( counted_fn_t, void* ) {
		return false;
	}

	void MouseMessageCount::stop( ) {
		m_hook = nullptr;
	}

}
