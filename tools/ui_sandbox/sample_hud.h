#pragma once

#include "attempts/attempts.h"
#include "config.h"
#include "events.h"
#include "hud/hud.h"
#include "store.h"
#include "timer/timer.h"
#include "ui.h"

#include <cstdint>
#include <string>

// ui_sandbox --hud: the in-run HUD over a throwaway store holding a PB with
// three splits, a session of a few finished and reset attempts, a running
// timer and a game state that moves, so every element shows something; the
// jump key flashes for a one-command (scroll-wheel) jump every 1.5 s.
// tick( ) advances it one frame.
namespace p2sr::sandbox {
	class SampleHud {
	public:
		SampleHud( Ui& ui, Config& config );
		~SampleHud( );
		SampleHud( const SampleHud& )            = delete;
		SampleHud& operator=( const SampleHud& ) = delete;

		// badge: the --badge state the status chip shows.
		bool start( const std::string& badge );
		void tick( );

	private:
		Ui&                    m_ui;
		Config&                m_config;
		Events                 m_events;
		Store                  m_store;
		attempts::SessionStats m_attempts;
		timer::Timer           m_timer;
		hud::Hud               m_hud;
		game_state_t           m_state{ };
		std::string            m_folder;
		std::uint64_t          m_frame{ };
	};
}
