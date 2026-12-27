#pragma once

#include "run_demo.h"

#include <atomic>
#include <thread>

// a run's demos being read on a thread of their own, until the game thread takes them (Replay::load, take).
namespace p2sr::recorded_partner {
	struct demo_load_t {
		std::thread         m_thread;
		std::atomic< bool > m_done{ };
		bool                m_worked{ };
		replay_demo_t       m_demo;
	};
}
