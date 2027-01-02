#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "client.h"
#include "events.h"
#include "menus/menu_screen.h"
#include "menus/runner_checklist.h"

#include <string>

// ui_sandbox --menu: the main menu over a throwaway store filled with sample attempts (in a temp folder, deleted
// on exit) and the sample settings. it says what the game would do.
namespace p2sr::sandbox {
	// the runner checklist with made-up lines.
	class SampleChecklist : public menu::RunnerChecklist {
	public:
		std::string m_state;  // "done" with every line ticked, "nosar" without a SAR setup

	private:
		void                    add_settings_row( ) override;
		bool                    opens_by_itself( ) const override;
		void                    look_for_setup( ) override;
		menu::checklist_state_t state_of( menu::checklist_step_t step ) override;
		void                    act( menu::checklist_step_t step ) override;
		std::string             restart_keys( ) const override;
	};

	class SampleMenu {
	public:
		SampleMenu( Client& client, tests::FakeGame& game );
		~SampleMenu( );
		SampleMenu( const SampleMenu& )            = delete;
		SampleMenu& operator=( const SampleMenu& ) = delete;

		// badge: the --badge state the tag shows; the mode switch keeps it.
		bool start( const std::string& badge, bool invite );

		// the runner checklist over it. state: "done" with every line ticked, "nosar" without a SAR setup.
		bool open_checklist( const std::string& state );

		// the game's frame while the menu shows, seconds after the last one:
		// the pictures behind it move on.
		void frame( float seconds );

	private:
		std::uint32_t grind( const char* map, std::int32_t pb, std::int32_t resets, std::int32_t slower,
		                     std::int64_t from, std::int64_t until );

		// start's steps.
		bool open_store( );
		void fill_store( );
		void record_finish( const char* map, std::int32_t ticks, std::int64_t at );
		void set_board( );
		bool install_menu( );

		void show_badge( const mode_changed_event_t& event );

		Client&           m_client;
		tests::FakeGame&  m_game;
		Store&            m_store{ m_client.store( ) };
		menu::MenuScreen& m_menu{ m_client.get< menu::MenuScreen >( ) };
		SampleChecklist   m_checklist;
		std::string       m_folder;
		std::string       m_badge;
		std::uint64_t     m_frame{ 1 };
	};
}
