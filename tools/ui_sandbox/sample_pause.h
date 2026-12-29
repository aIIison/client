#pragma once

#include "coop/host_swap.h"
#include "events.h"
#include "game_state.h"
#include "menus/pause_screen.h"
#include "run/preflight_screen.h"
#include "sample_cm.h"
#include "settings/session_panel.h"
#include "ui.h"

#include <string>

// ui_sandbox --pause: the pause menu over a challenge mode chamber. every entry says what the game would do;
// Resume and Exit to menu open it again after a moment, so it stays on screen. its states:
// clang-format off
// --pause swap:     an online coop chamber as the host of a partner on the client, with Swap host offered.
// --pause swap-off: the same before the partner is in the map, greyed.
// --pause hub:      a coop session out of challenge mode, with Go to hub and Swap host.
// --pause demo:     over a demo, where Restart chamber and Select chamber are greyed.
// --preflight:      the pre-run check opens at the start.
// --badge <state>:  what the check lists; all, --preflight's default, has something on every line.
// clang-format on
namespace p2sr::sandbox {
	class SamplePause {
	public:
		explicit SamplePause( Ui& ui );
		~SamplePause( );
		SamplePause( const SamplePause& )            = delete;
		SamplePause& operator=( const SamplePause& ) = delete;

		// badge: the --badge state the tag shows; preflight: the pre-run
		// check opens over the menu.
		// state: "swap", "swap-off", "hub", "demo" or "" (see above).
		bool start( const std::string& badge, bool preflight, bool invite = false, const std::string& state = { } );

		// --session: the menu's entry opens this panel, and a click beside it closes it. before start( ).
		void use_panel( settings::SessionPanel& panel ) noexcept {
			m_panel = &panel;
		}

		// the menu's events, which the panel listens to as well.
		Events& events( ) noexcept {
			return m_events;
		}

		// once per frame: a closed menu opens again after about a second.
		void frame( );

		// --pause chambers [--chapter n]: Select chamber, on chapter n (the
		// first when 0).
		void show_chambers( std::int32_t chapter ) {
			m_screen.activate( pause::entry_t::select_chamber );
			m_screen.show_chapter( chapter );
		}

	private:
		// start's steps.
		void read_badge_setup( const std::string& badge, bool preflight );
		void start_swap( bool partner_in_map );
		bool install_screen( bool swap );
		bool start_preflight( );
		void show_badge( );

		// the menu's actions say what the game would do.
		void say( const char* text );
		bool resume( );
		bool restart( );
		bool open_settings( );
		bool exit_map( );
		void quit( );
		void set_mode( run_mode_t mode );
		bool run_going( ) const;
		bool session_settings( );
		bool panel_showing( ) const;
		void clicked( );
		bool load_chamber( const char* map );
		void swap_view( coop::swap_view_t& view );
		bool swap_host( );

		// the pre-run check's actions.
		void read_setup( preflight::setup_t& setup ) const;
		bool fix_setup( preflight::fix_t fix, feature_t feature );
		bool paused( ) const;
		bool open_preflight( );

		Ui&                     m_ui;
		Events                  m_events;
		game_state_t            m_state{ };
		SampleChambers          m_chambers;  // the chamber list's PBs and the panel's boards
		coop_lobby::InviteCard  m_invite;
		pause::PauseScreen      m_screen;
		settings::SessionPanel* m_panel{ };
		coop::HostSwap          m_swap;
		lobby_state_t           m_lobby{ };

		// the pre-run check's made-up setup: what its fixes change.
		preflight::PreflightScreen m_preflight;
		feature_values_t           m_values{ };
		bool                       m_cheats{ true };
		bool                       m_plugins{ true };
		bool                       m_development_build{ };
		bool                       m_mods{ true };
		bool                       m_mods_off{ };
		bool                       m_modpacks{ true };
		run_mode_t                 m_mode{ run_mode_t::run };
		std::string                m_badge;
		int                        m_closed_frames{ };
	};
}
