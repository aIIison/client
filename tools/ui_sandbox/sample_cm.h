#pragma once

#include "boards/boards.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "events.h"
#include "run/preflight_screen.h"
#include "store.h"
#include "run/timer.h"
#include "ui.h"

#include <string>

// the sample chambers the chamber panel shows in --cm and --pause (#491):
// a throwaway store (in a temp folder, deleted on exit) filled with the
// mockup's chapter 1, and fake boards with the mockup's WRs and ranks:
// made-up runners above and below the player's place, which the Board tab
// (B) shows, and the player's own board times and PB history. Watch and
// Video say what the game would do; the toggles switch made-up feature rows.
namespace p2sr::sandbox {
	class SampleChambers {
	public:
		explicit SampleChambers( Ui& ui );
		~SampleChambers( );
		SampleChambers( const SampleChambers& )            = delete;
		SampleChambers& operator=( const SampleChambers& ) = delete;

		// fills the store and the boards; the timer listens on events.
		// imported: a player new to the client (#523), whose store holds
		// only what the first start's import brought from the boards: the
		// chambers' board PBs and Portal Carousel's PB history, no attempts.
		// long_times: every time is an hour or more longer (#652).
		bool start( Events& events, bool imported = false, bool long_times = false );

		// the panel's actions; the browser adds Play, Practice and Watch.
		cm::cm_actions_t actions( );

		// the boards answer only after this many of the browser's frames
		// (--cm loading, #643).
		void answer_after( std::int32_t frames ) noexcept {
			m_frames_left = frames;
		}

		Store& store( ) noexcept {
			return m_store;
		}

		boards::Boards& boards( ) noexcept {
			return m_boards;
		}

		Config& config( ) noexcept {
			return m_config;
		}

		Ui& ui( ) noexcept {
			return m_ui;
		}

		// the pre-run check Play goes through (--cm play, #934); null: none.
		void set_check( preflight::PreflightScreen* check ) noexcept {
			m_check = check;
		}

		preflight::PreflightScreen* check( ) noexcept {
			return m_check;
		}

	private:
		static bool          board( void* context, const char* map, cm::board_entry_t& entry );
		static int           feature( void* context, feature_t which, bool& available );
		static bool          set_feature( void* context, feature_t which, int value );
		static void          panel( void* context, const char* map, boards::board_panel_t& panel );
		static bool          watch_run( void* context, const char* map, std::int32_t row, std::int32_t runner );
		static bool          watch_video( void* context, const char* map, std::int32_t row, std::int32_t runner );
		static bool          compare_run( void* context, const char* map, std::int32_t row );
		static bool          practice_partner( void* context, const char* map, std::int64_t demo );
		static std::uint32_t revision( void* context );
		static bool          pending( void* context, const char* map, bool changes );
		static std::size_t   history( void* context, const char* map, cm::pb_record_t* records, std::size_t capacity );

		// the fake boards of the chambers above; own_times also gives the
		// boards the player's times and Portal Carousel's changelog.
		void fill_boards( bool own_times );

		// the player's board times and changelog through the import's own
		// conversions into the store, as the import writes them.
		void import_times( );

		Ui&              m_ui;
		Config           m_config;
		Store            m_store;
		boards::Boards   m_boards;
		timer::Timer     m_timer;  // adds the Compare against setting the panel's dropdown shows
		feature_values_t m_values{ };
		std::string      m_folder;
		double           m_longer{ };  // seconds on top of every time
		std::int32_t     m_frames_left{ };

		preflight::PreflightScreen* m_check{ };
	};

	// ui_sandbox --cm: the challenge mode browser over the sample chambers.
	// Play, Practice and Watch PB demo say what the game would do.
	class SampleCm {
	public:
		explicit SampleCm( Ui& ui );
		~SampleCm( );
		SampleCm( const SampleCm& )            = delete;
		SampleCm& operator=( const SampleCm& ) = delete;

		// badge: the --badge state the tag shows; imported: the store holds
		// only what the first start imported from the boards (--cm imported);
		// stats: a map whose runs show (--cm stats [map]), its Board tab
		// with board (--cm board [map]), or empty;
		// long_times: hour-long times (--cm long); loading: the boards answer
		// half a second later (--cm loading); press_play: Play is pressed at the
		// start in Run mode, with cheats on and a modpack mounted, so the
		// pre-run check comes up holding it (--cm play, #934).
		bool start( const std::string& badge, bool imported, const std::string& stats, bool long_times, bool loading,
		            bool board, bool press_play = false );

		// the browser's frame, as the game sends it.
		void frame( );

		// --chapter n: the browser shows chapter n (1 the first; #1113).
		void show_chapter( std::size_t chapter ) {
			m_screen.select_chapter( chapter );
		}

	private:
		static bool play( void* context, const char* map );
		static bool start_chamber( void* context, const char* map, const char* );
		bool        start_preflight( );
		static bool practice( void* context, const char* map );
		static bool watch( void* context, const char* map );

		Ui&            m_ui;
		Events         m_events;
		SampleChambers m_chambers;
		cm::CmScreen   m_screen;
		game_state_t   m_state{ };

		// the made-up setup the pre-run check reads and fixes (--cm play).
		preflight::PreflightScreen m_preflight;
		bool                       m_cheats{ };
		bool                       m_modpacks{ };
	};
}
