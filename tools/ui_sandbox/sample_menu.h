#pragma once

#include "config.h"
#include "events.h"
#include "menus/menu_screen.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "ui.h"

#include <string>

// ui_sandbox --menu: the main menu over a throwaway store filled with sample attempts (in a temp folder, deleted
// on exit) and the sample settings, with actions that stand in for the client.
namespace p2sr::sandbox {
	class SampleMenu {
	public:
		SampleMenu( Ui& ui, Config& config, settings::SettingsScreen& settings );
		~SampleMenu( );
		SampleMenu( const SampleMenu& )            = delete;
		SampleMenu& operator=( const SampleMenu& ) = delete;

		// badge: the --badge state the tag shows; the mode switch keeps it.
		// import_offer: the first start's import offer, 1 with a SAR
		// setup found, 2 without; 0 none.
		bool start( const std::string& badge, bool invite = false, int import_offer = 0 );

		// what the player card knows, before start: --player's states.
		void set_player( const std::string& state ) {
			m_player = state;
		}

		// the game's frame while the menu shows, seconds after the last one:
		// the chamber pictures behind it move on.
		void frame( float seconds );

	private:
		std::uint32_t grind( const char* map, std::int32_t pb, std::int32_t resets, std::int32_t slower,
		                     std::int64_t from, std::int64_t until );

		// start's steps.
		bool open_store( );
		void fill_store( );
		void record_finish( const char* map, std::int32_t ticks, std::int64_t at );
		bool install_menu( );
		void show_status( );

		// the player card's answers.
		menu::player_card_sources_t    player_card( );
		const leaderboard::standing_t* standing( );
		bool                           standing_pending( ) const;
		os::http_response_t            personal_bests( const os::http_request_t& request );
		void                           offer_imports( bool sar );

		// the menu's actions: Settings opens the settings screen, the mode switch fires mode_changed, the rest say
		// what they would do.
		bool        say( const char* format, const char* name );
		bool        resume( const char* map );
		bool        open( const char* screen );
		bool        open_chamber( const char* map );
		bool        open_setting( const char* label );
		bool        open_category( const char* category );
		void        set_mode( run_mode_t mode );
		void        import_sar( );
		void        import_livesplit( );
		void        quit( );
		static bool world_record( void* context, const char* map, std::int32_t& ticks );

		Ui&                       m_ui;
		Config&                   m_config;
		settings::SettingsScreen& m_settings;
		Store                     m_store;
		Events                    m_events;
		coop_lobby::InviteCard    m_invite;
		menu::MenuScreen          m_menu;
		std::string               m_folder;
		std::string               m_badge;
		std::string               m_player;
		run_mode_t                m_mode{ run_mode_t::run };
		std::uint64_t             m_frame{ 1 };
	};
}
