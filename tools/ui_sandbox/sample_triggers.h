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

// ui_sandbox --triggers: the Triggers page in Settings, or the trigger editor's panel, over a made-up user data
// folder in a temporary folder, removed at the end.
namespace p2sr::sandbox {
	class SampleTriggers {
	public:
		SampleTriggers( Ui& ui, settings::SettingsScreen& settings );
		~SampleTriggers( );
		SampleTriggers( const SampleTriggers& )            = delete;
		SampleTriggers& operator=( const SampleTriggers& ) = delete;

		// clang-format off
		// the settings screen is installed already; editor opens the panel,
		// anything else the page.
		//   revert: the player's own set asking before it goes; make: a chamber without a set loaded.
		//   editor: practice mode on sp_a1_intro3 with a few entity inputs that just fired; removed: a rule taken
		//   out, with Undo; stop: Stop editing's prompt; left, collapsed: the panel moved or folded; inputs: the
		//   inputs' panel. the editor draws its zones through the world overlay with a fixed camera, so dragging a
		//   handle with the mouse works here as in game.
		//   ghosts: a PB, a WR and a board run's ghost instead, each in its tint with its label.
		// clang-format on
		bool start( const std::string& screen );

		// once a frame: the overlay's shapes into the UI's lines, its fades
		// moved on to seconds (the sandbox's clock).
		void tick( std::int32_t width, std::int32_t height, double seconds );

	private:
		// start's steps.
		void write_sample_sets( );
		bool ask_sample_revert( );
		void draw_ghosts( );
		bool start_editor( );
		void feed_inputs( );
		void show_editor_state( const std::string& screen );
		void show_share_panel( const std::string& screen );

		// the editor's camera.
		bool view( view_matrix_t& matrix, float& width, float& height ) const;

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
