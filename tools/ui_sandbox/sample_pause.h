#pragma once

#include "events.h"
#include "game_state.h"
#include "pause/pause_screen.h"
#include "preflight/preflight_screen.h"
#include "sample_cm.h"
#include "ui.h"

#include <string>

// ui_sandbox --pause: the pause menu over a challenge mode chamber (Portal
// Carousel). Every entry says what the game would do; Resume and Exit to
// menu open the menu again after a moment, so it stays on screen. Select
// chamber lists the single player chambers, with the sample chambers'
// panel (sample_cm.h) beside them, and says which would load. The run badge
// opens the pre-run check (#611) over a made-up setup with something on
// every line (--badge all, what --preflight starts with; another --badge
// state turns on what that badge names), and its fixes clear them;
// --preflight opens it at the start.
namespace p2sr::sandbox {
	class SamplePause {
	public:
		explicit SamplePause( Ui& ui );
		~SamplePause( );
		SamplePause( const SamplePause& )            = delete;
		SamplePause& operator=( const SamplePause& ) = delete;

		// badge: the --badge state the tag shows; preflight: the pre-run
		// check opens over the menu.
		bool start( const std::string& badge, bool preflight, bool invite = false );

		// once per frame: a closed menu opens again after about a second.
		void frame( );

		// --pause chambers [--chapter n]: Select chamber, on chapter n (the
		// first when 0; #1113).
		void show_chambers( std::int32_t chapter ) {
			m_screen.activate( pause::entry_t::select_chamber );
			m_screen.show_chapter( chapter );
		}

	private:
		static void say( void* context, const char* text );
		bool        start_preflight( );
		void        show_badge( );

		Ui&                    m_ui;
		Events                 m_events;
		game_state_t           m_state{ };
		SampleChambers         m_chambers;  // the chamber list's PBs and the panel's boards
		coop_lobby::InviteCard m_invite;
		pause::PauseScreen     m_screen;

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
