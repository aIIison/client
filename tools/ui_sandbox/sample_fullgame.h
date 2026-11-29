#pragma once

#include "config.h"
#include "events.h"
#include "fullgame/fullgame.h"
#include "fullgame/fullgame_hud.h"
#include "hud/hud.h"
#include "store.h"
#include "ui.h"

#include <cstdint>
#include <string>

// ui_sandbox --fullgame: the fullgame HUD element over a single player run
// in its third map, with a throwaway store holding a PB, so the time and the
// last split's delta both show. tick( ) advances it one frame.
namespace p2sr::sandbox {
	class SampleFullgame {
	public:
		SampleFullgame( Ui& ui, Config& config );
		~SampleFullgame( );
		SampleFullgame( const SampleFullgame& )            = delete;
		SampleFullgame& operator=( const SampleFullgame& ) = delete;

		bool start( );
		void tick( );

	private:
		// one map of the sample run: loaded, started and left at these ticks.
		void play( const char* map, std::int32_t from, std::int32_t to );

		Ui&                   m_ui;
		Config&               m_config;
		Events                m_events;
		Store                 m_store;
		fullgame::Timer       m_timer;
		hud::HudRegistry      m_registry;
		fullgame::FullgameHud m_hud;
		game_state_t          m_state{ };
		std::string           m_folder;
		std::uint64_t         m_frame{ };
	};
}
