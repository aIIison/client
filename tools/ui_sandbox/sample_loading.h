#pragma once

#include "events.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "ui.h"

#include <cstdint>
#include <string>

// ui_sandbox --loading: the client's loading screen over a load of Laser
// Over Goo that moves through the engine's progress stages, two a second,
// and starts again at the end; --loading fullgame with a fullgame run's
// time on it. --boot: the boot screen (#1226) with its bar
// at one start-up stage. --switching [instant]: a restart's switching
// screen, the boot screen's look with what the restart switches to.
namespace p2sr::sandbox {
	class SampleLoading {
	public:
		explicit SampleLoading( Ui& ui );
		SampleLoading( const SampleLoading& )            = delete;
		SampleLoading& operator=( const SampleLoading& ) = delete;

		// badge: the --badge state the tag shows; fullgame: a run's time shows.
		bool start( const std::string& badge, bool fullgame );

		// the boot screen, its bar easing to the stage's percentage.
		bool start_boot( const std::string& stage );

		// a restart's switching screen, for runs or instant savestates.
		bool start_switching( bool instant );

		// moves the load on; called once a frame with the sandbox's clock.
		void tick( double seconds );

	private:
		Ui&                      m_ui;
		Events                   m_events;
		loading::LoadingScreen   m_screen;
		loading::BootScreen      m_boot;
		loading::SwitchingScreen m_switching;
		std::int32_t             m_stage{ };
		double                   m_last_stage{ -1.0 };  // seconds, -1 before the first tick
	};
}
