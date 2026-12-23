#pragma once

#include "client.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/resume.h"
#include "loading/startup_files.h"
#include "startup_picture.h"
#include "startup_stages.h"

#include <cstdint>
#include <string>

namespace p2sr {

	// the loading and boot screens, instant savestates and the restarts that change them.
	struct LoadingPart {
		explicit LoadingPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_loading_screen( );
		void install_boot_screen( );
		void install_load_hooks( );
		void install_instant_savestates( );

		// the one-click restarts (loading_restart.cpp). instant savestates are no
		// setting: the badge offers a restart that changes them for one game,
		// which writes the resume file, starts p2sr.exe again and quits. the next
		// start goes back where the player was (resume_frame).
		bool               can_restart( ) const;
		void               offer_restart( );
		bool               restart_game( bool instant );
		static const char* switching_caption( bool instant ) noexcept;
		bool               launch_restart( bool instant, const std::string& picture );
		static void        switch_frame( void* client, const frame_event_t& event );
		static void        resume_frame( void* client, const frame_event_t& event );
		static void        resume_place( void* client, const level_start_event_t& event );
		static void        resume_place_frame( void* client, const frame_event_t& event );
		void               resume( );
		bool               open_resumed_screen( );

		// savestates exist only in a start with instant ones: what one without
		// them needs, for the savestate row and keys (null in a start with them).
		const char* savestates_need( ) const;
		// p2sr_status: which of their hooks this start has.
		void print_instant_status( print_fn_t print, void* context ) const;

		static void startup_stage( void* client, const char* stage );

		// the loading screen closed after a load: one line on how it presented
		// during it, for the game tests.
		void log_load( );
		void log_frames( const char* what );
		void log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us );

		Client* m_client{ };

		// the engine's load start, progress and finish, and the client's
		// loading screen that covers every load with them.
		LoadHooks                m_load_hooks;
		loading::LoadingScreen   m_loading;
		loading::BootScreen      m_boot;
		loading::SwitchingScreen m_switching;  // a restart's last frames
		StartupStages            m_startup_stages;
		StartupPicture           m_startup_picture;

		std::string            m_instant_problem;  // why instant savestates are off in this run; empty while they're on
		bool                   m_instant_start{ };    // this start was asked for them: a restart's or the boot step's
		bool                   m_instant_session{ };  // this start installed their hooks: never legal
		game_restart::resume_t m_resume;              // the restart this start came from
		bool                   m_resumed{ };          // m_resume holds one, not yet gone back to
		std::uint32_t          m_resume_frames{ };    // frames the main menu has been up, before going back

		// a restart on its way out: the switching screen fades in, its frame is
		// saved for the cover, the boot step starts, and this game quits once the
		// cover shows.
		enum class switch_step_t : std::uint8_t {
			none,
			fading,
			saving,
			covering
		};
		switch_step_t m_switch_step{ switch_step_t::none };
		bool          m_switch_instant{ };
		std::uint32_t m_switch_process{ };  // the boot step started again
		float         m_switch_seconds{ };  // in this step
		std::string   m_switch_picture;     // the switching screen's frame, for the cover
		bool          m_cover_gone{ };      // this start's first frame closed any cover the boot screen didn't take
		std::string   m_restart_script;     // p2sr_test_restart's script for the next start (test mode)
	};

}
