#pragma once

#include "callback.h"
#include "client.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "loading/resume.h"
#include "loading/startup_files.h"
#include "startup_picture.h"
#include "startup_stages.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace p2sr {

	// the loading and boot screens, instant savestates and the restarts that change them.
	struct LoadingPart {
		explicit LoadingPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_loading_screen( );
		void install_boot_screen( );
		void install_load_hooks( );
		void install_instant_savestates( );

		// -- the loading screen --

		bool start_loading_screen( );

		// draws and presents the UI now, if a frame is due; for the boot screen too.
		bool present_screen( );
		bool run_time( char* text, std::size_t size ) const;

		// the engine's load hooks. level may be null.
		void load_started( const char* level, bool local_server );
		void tell_coop_map( const char* level );
		void load_progress( std::int32_t stage );
		void load_finished( );

		// the Leave button of a load that hangs.
		void leave_load( );

		// a level's own soundfade command.
		bool fade_sound( const char* command );

		// the screen closed, and its bar then settled.
		void load_closed( );
		void bar_settled( );

		// -- the boot screen --

		bool  start_boot_screen( );
		float cover_percent( ) const;
		bool  boot_ready( ) const;
		void  boot_closed( std::int64_t shown_us );
		void  install_startup_picture( );
		void  startup_stage( const char* stage );

		// -- the startup film (loading_splash.cpp) --

		void install_splash( );
		bool start_splash( );
		void splash_frame( const frame_event_t& event );
		bool splash_ready( const game_state_t& state );
		void end_splash( const game_state_t& state );
		void prepare_splash_end( );
		void show_under_splash( );
		void forget_splash( );

		// -- the one-click restarts (loading_restart.cpp) --

		// instant savestates are no setting: the badge offers a restart that changes them for one game, which writes
		// the resume file, starts p2sr again and quits. the next start goes back where the player was
		// (resume_frame).
		bool can_restart( ) const;
		void offer_restart( );
		bool restart_game( bool instant );

		// what the switching screen and the next boot screen say.
		static const char* switching_caption( bool instant ) noexcept;

		// the restart's way out, a frame at a time.
		void switch_frame( const frame_event_t& event );
		void wait_for_splash( );
		bool open_switching( );
		void save_switch_picture( );
		void start_cover( );
		void quit_under_cover( );
		void stop_switching( );
		bool launch_restart( bool instant, const std::string& picture );

		// the way back in the next start.
		void resume_frame( const frame_event_t& event );
		void resume( );
		bool start_resumed_map( bool place );
		bool open_resumed_screen( );
		void tell_resumed( const game_restart::plan_t& plan, bool went );

		// Practice's players go back to their spots once the map runs.
		void resume_place( const level_start_event_t& event );
		void resume_place_frame( const frame_event_t& event );
		bool place_players( );

		// -- what the savestates and p2sr_status ask --

		// savestates exist only in a start with instant ones: what one without them needs, for the savestate row and
		// keys (null in a start with them).
		const char* savestates_need( ) const;

		// which of their hooks this start has.
		void print_instant_status( print_fn_t print, void* context ) const;

		// -- the log: how the loading screen presented during a load, for the game tests --

		const char* load_name( ) const;
		bool        logs_frames( ) const;
		void        log_load( );
		void        log_frames( const char* what );
		void        log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us );

		Client* m_client{ };

		// the engine's load start, progress and finish, and the client's loading screen that covers every load with
		// them.
		LoadHooks              m_load_hooks;
		loading::LoadingScreen m_loading;

		// the start, and a restart's last frames.
		loading::BootScreen      m_boot;
		loading::SwitchingScreen m_switching;
		StartupStages            m_startup_stages;
		StartupPicture           m_startup_picture;

		bool m_told_coop{ };  // the game was told that its workshop map is for two

		// instant savestates.
		std::string m_instant_problem;     // why they are off in this run; empty while they're on
		bool        m_instant_start{ };    // this start was asked for them: a restart's or the boot step's
		bool        m_instant_session{ };  // this start installed their hooks: never legal

		// the restart this start came from.
		game_restart::resume_t m_resume;
		bool                   m_resumed{ };        // m_resume holds one, not yet gone back to
		std::uint32_t          m_resume_frames{ };  // frames the main menu has been up, or the resumed map has run
		bool                   m_cover_gone{ };     // the first frame closed any cover the boot screen didn't take
		bool                   m_placing{ };        // the resumed map's players aren't at their spots yet

		// the startup film over this start: when it ends (steady_seconds), 0 until what it covers is ready.
		setting_id_t  m_film_volume{ invalid_setting };
		double        m_splash_ends{ };
		std::uint32_t m_splash_frames{ };   // since the start
		std::uint32_t m_settled_frames{ };  // since what it covers last changed
		bool          m_splash_waits{ };    // it doesn't know yet that what it covers is nearly ready
		bool          m_splash_paused{ };   // the level under it waits
		bool          m_splash_seen{ };     // it is over, and the menu's parts come

		// a restart on its way out: the switching screen fades in, its frame is saved for the cover, the boot step
		// starts, and this game quits once the cover shows. with the startup film none of that is seen: the boot step
		// starts and this game quits once the film covers it.
		enum class switch_step_t : std::uint8_t {
			none,
			filming,
			fading,
			saving,
			covering
		};

		switch_step_t m_switch_step{ switch_step_t::none };
		bool          m_switch_instant{ };
		std::uint32_t m_switch_process{ };  // the boot step started again
		float         m_switch_seconds{ };  // in this step
		std::string   m_switch_picture;     // the switching screen's frame, for the cover
		std::string   m_restart_script;     // p2sr_test_restart's script for the next start (test mode)
	};

	// a callback that calls the loading part: loading_callback< &LoadingPart::load_started >.
	template < auto... path >
	inline constexpr auto loading_callback = member_callback< &Client::loading, path... >;

}
