#pragma once

#include "config.h"
#include "events.h"
#include "menus/menu_screen.h"
#include "menus/runner_checklist.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --menu: the main menu over a throwaway store filled with sample attempts (in a temp folder, deleted
// on exit) and the sample settings, with actions that stand in for the client.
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
		SampleMenu( Ui& ui, Config& config, settings::SettingsScreen& settings );
		~SampleMenu( );
		SampleMenu( const SampleMenu& )            = delete;
		SampleMenu& operator=( const SampleMenu& ) = delete;

		// badge: the --badge state the tag shows; the mode switch keeps it.
		bool start( const std::string& badge, menu::PlayerCard& player_card, GamePictures& pictures,
		            bool invite = false );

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
		bool install_menu( );

		// the menu's actions: Settings opens the settings screen, the mode switch fires mode_changed, the rest say
		// what they would do.
		bool resume( const char* map );
		bool open( const char* screen );
		void set_mode( run_mode_t mode );
		void quit( );

		static bool board_entry( void* context, const char* map, cm::board_entry_t& entry );

		Ui&                       m_ui;
		Config&                   m_config;
		settings::SettingsScreen& m_settings;
		Store                     m_store;
		Events                    m_events;
		coop_lobby::InviteCard    m_invite;
		GamePictures*             m_pictures{ };
		menu::MenuScreen          m_menu;
		SampleChecklist           m_checklist;
		std::string               m_folder;
		std::string               m_badge;
		menu::PlayerCard*         m_player_card{ };
		run_mode_t                m_mode{ run_mode_t::run };
		std::uint64_t             m_frame{ 1 };
	};
}
