#pragma once

#include "config.h"
#include "events.h"
#include "ui.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <string>

// ui_sandbox --viewsnaps [builtin | edit | reset | share | record | run |
// menu | left | collapsed | empty] (docs/viewsnaps-plan.md, V7): the viewsnap
// route editor's panel over the base routes as the tests have them, in Crazy
// Box in challenge mode: the map's base set; its first route open; the set
// made the player's own by a recorded snap; Reset to base asking to confirm;
// the Share panel's export side; a snap's start kept by Record snap; Run
// mode, where Record snap works too; at the menu, with no map loaded; and
// the panel on the left, and folded; and a map with no route. Nothing arms here.
namespace p2sr::sandbox {
	class SampleViewsnaps {
	public:
		SampleViewsnaps( Ui& ui, Config& config );
		SampleViewsnaps( const SampleViewsnaps& )            = delete;
		SampleViewsnaps& operator=( const SampleViewsnaps& ) = delete;

		// adds the panel and shows the state.
		bool start( const std::string& state );

	private:
		bool open_named( const char* name );

		Ui&                       m_ui;
		Config&                   m_config;
		Events                    m_events;
		std::string               m_base_folder;
		std::string               m_map{ "sp_a3_crazy_box" };
		run_mode_t                m_mode{ run_mode_t::practice };
		float                     m_pitch{ -89.0f };
		float                     m_yaw{ 90.0f };
		viewsnaps::Viewsnaps      m_viewsnaps;
		viewsnaps::ViewsnapsPanel m_page;
	};
}
