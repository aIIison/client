#pragma once

#include "events.h"
#include "loading/loading_screen.h"
#include "ui.h"

#include <chrono>
#include <cstdint>
#include <string>

// ui_sandbox --loading: the client's loading screen over a load of Laser
// Over Goo that moves through the engine's progress stages, two a second,
// and starts again at the end.
namespace p2sr::sandbox {
	class SampleLoading {
	public:
		explicit SampleLoading( Ui& ui );
		SampleLoading( const SampleLoading& )            = delete;
		SampleLoading& operator=( const SampleLoading& ) = delete;

		// badge: the --badge state the tag shows.
		bool start( const std::string& badge );

		// moves the load on; called once a frame.
		void tick( );

	private:
		Ui&                    m_ui;
		Events                 m_events;
		loading::LoadingScreen m_screen;
		std::int32_t           m_stage{ };

		std::chrono::steady_clock::time_point m_last_stage;
	};
}
