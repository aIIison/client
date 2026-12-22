#pragma once

#include "config.h"
#include "events.h"
#include "game_state.h"
#include "screen_lines.h"
#include "settings/settings_screen.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "world/world_draw.h"

#include <cstdint>
#include <memory>
#include <string>

// ui_sandbox --triggers [page|revert|make|editor|...]: the Triggers page in
// Settings over a made-up user data folder (base sets at a commit, two of the
// player's own; revert: one asking before it goes; make: a chamber without a
// set loaded), or the trigger editor's panel in practice mode on sp_a1_intro3
// with a few entity inputs that just fired (removed: a rule taken out, with
// Undo; stop: Stop editing's prompt; left, collapsed: the panel moved or
// folded; inputs: the inputs' panel). The editor draws its zones through the
// world overlay with a fixed camera, so dragging a handle with the mouse
// works here as in game. ghosts draws a PB, a WR and a board run's ghost
// instead, each in its tint with its label (#875). The folder is a temporary
// one, removed at the end.
namespace p2sr::sandbox {
	class SampleTriggers {
	public:
		SampleTriggers( Ui& ui, settings::SettingsScreen& settings );
		~SampleTriggers( );
		SampleTriggers( const SampleTriggers& )            = delete;
		SampleTriggers& operator=( const SampleTriggers& ) = delete;

		// the settings screen is installed already; editor opens the panel,
		// anything else the page.
		bool start( const std::string& screen );

		// once a frame: the overlay's shapes into the UI's lines, its fades
		// moved on to seconds (the sandbox's clock).
		void tick( std::int32_t width, std::int32_t height, double seconds );

	private:
		Ui&                            m_ui;
		settings::SettingsScreen&      m_settings;
		Events                         m_events;
		game_state_t                   m_state{ };
		std::string                    m_folder;
		std::unique_ptr< WorldDraw >   m_draw;
		std::unique_ptr< ScreenLines > m_lines;
		float                          m_width{ 1600.0f };
		float                          m_height{ 900.0f };
		triggers::TriggersPage         m_page;
		triggers::TriggerTools         m_tools;
	};
}
