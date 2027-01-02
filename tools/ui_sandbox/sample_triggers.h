#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"
#include "screen_lines.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"

#include <cstdint>
#include <memory>
#include <string>

// ui_sandbox --triggers: the Triggers page in Settings, or the trigger editor's panel, over a made-up user data
// folder in a temporary folder, removed at the end.
namespace p2sr::sandbox {
	class SampleTriggers {
	public:
		SampleTriggers( Client& client, tests::FakeGame& game );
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

		Client&                        m_client;
		tests::FakeGame&               m_game;
		triggers::TriggersPage&        m_page;
		triggers::TriggerTools&        m_tools;
		WorldDraw&                     m_draw;
		std::string                    m_folder;
		std::unique_ptr< ScreenLines > m_lines;
	};
}
