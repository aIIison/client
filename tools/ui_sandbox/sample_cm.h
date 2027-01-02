#pragma once

#include "../../tests/fake_game/fake_game.h"
#include "boards/boards.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"
#include "run/timer.h"
#include "ui.h"

#include <string>

// the sample chambers the chamber panel shows in --cm and --pause: a throwaway store (in a temp folder, deleted on
// exit) filled with the mockup's chapter 1, and fake boards with the mockup's WRs and ranks. they are in the sandbox's
// client, over a game that isn't there.
namespace p2sr::sandbox {
	struct sample_chamber_t;

	class SampleChambers {
	public:
		SampleChambers( Client& client, tests::FakeGame& game );
		~SampleChambers( );
		SampleChambers( const SampleChambers& )            = delete;
		SampleChambers& operator=( const SampleChambers& ) = delete;

		// fills the store and the boards. imported: a player new to the client, whose store holds only what the first
		// start's import brought from the boards: the chambers' board PBs and Portal Carousel's PB history, no attempts.
		// long_times: every time is an hour or more longer.
		bool start( bool imported = false, bool long_times = false );

		// the board's runners get made-up pictures, once the panel's screen is in.
		void draw_pictures( cm::ChamberPanel& panel );

		// the boards answer only after this many frames (--cm loading).
		void answer_after( std::int32_t frames );

		// once per frame, after the screens'.
		void frame( );

		Client& client( ) noexcept {
			return m_client;
		}

		// what the client knows of the game, for the sample to fill.
		game_state_t& state( ) noexcept {
			return m_game.m_state;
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

		// one of the client's classes that a sample put in by hand: its row is on, also after a mode switch.
		void keep_on( FeatureBase& feature, feature_t which );

		// the pre-run check, which a start goes through from then on (--cm play).
		bool install_check( );

		// what the check judges: the badge of a made-up setup. true when it changed.
		bool set_badge( const run_mode::badge_t& badge );

		// says what the game was told since the last frame. true when sv_cheats went off.
		bool say_commands( );

	private:
		// start's steps.
		bool          open_store( );
		std::uint32_t record_attempts( );
		void          wait_for_store( bool imported );
		bool          install_parts( bool own_times );

		// the fake boards of the chambers above; own_times also gives the
		// boards the player's times and Portal Carousel's changelog.
		void fill_boards( bool own_times );
		void fill_board( const sample_chamber_t& chamber );
		void fill_entry( const sample_chamber_t& chamber, std::int32_t place, std::int32_t places,
		                 leaderboard::board_entry_t& entry ) const;
		void name_runner( const sample_chamber_t& chamber, std::int32_t place, leaderboard::runner_t& runner ) const;
		void add_partner( std::int32_t place, leaderboard::board_entry_t& entry ) const;
		void set_own_times( );

		// the player's board times and changelog through the import's own
		// conversions into the store, as the import writes them.
		void import_times( );

		Client&          m_client;
		tests::FakeGame& m_game;
		Ui&              m_ui{ m_client.ui( ) };
		Config&          m_config{ m_client.config( ) };
		Store&           m_store{ m_client.store( ) };
		boards::Boards&  m_boards{ m_client.get< boards::Boards >( ) };
		timer::Timer&    m_timer{ m_client.get< timer::Timer >( ) };  // has the setting of the panel's dropdown
		std::string      m_folder;
		double           m_longer{ };  // seconds on top of every time
		std::int32_t     m_frames_left{ };
	};

	// ui_sandbox --cm: the challenge mode browser over the sample chambers.
	// Play says what the game would do, and Practice opens the Practice screen.
	class SampleCm {
	public:
		SampleCm( Client& client, tests::FakeGame& game );
		~SampleCm( );
		SampleCm( const SampleCm& )            = delete;
		SampleCm& operator=( const SampleCm& ) = delete;

		// clang-format off
		// badge:      the --badge state the tag shows.
		// imported:   the store holds only what the first start imported from the boards (--cm imported).
		// stats:      a map whose runs show (--cm stats [map]), its Board tab with board (--cm board [map]), or empty.
		// long_times: hour-long times (--cm long).
		// loading:    the boards answer half a second later (--cm loading).
		// press_play: Play is pressed at the start with cheats and a modpack, so the pre-run check comes up (--cm play).
		// clang-format on
		bool start( const std::string& badge, bool imported, const std::string& stats, bool long_times, bool loading,
		            bool board, bool press_play = false );

		// the browser's frame, as the game sends it.
		void frame( );

		// --chapter n: the browser shows chapter n (1 the first).
		void show_chapter( std::size_t chapter ) {
			m_screen.select_chapter( chapter );
		}

	private:
		bool install_screen( const std::string& stats );

		// the pre-run check judges a game with a modpack, and with sv_cheats 1 until a fix (--cm play).
		void show_setup( bool cheats );

		SampleChambers              m_chambers;
		Client&                     m_client{ m_chambers.client( ) };
		cm::CmScreen&               m_screen{ m_client.get< cm::CmScreen >( ) };
		preflight::PreflightScreen& m_preflight{ m_client.get< preflight::PreflightScreen >( ) };
	};
}
