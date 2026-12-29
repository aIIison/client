#pragma once

#include "config.h"
#include "events.h"
#include "menus/player_card.h"
#include "ui.h"

#include <string>

// ui_sandbox: a made-up player for the main menu's player card and the other screens' profile box, whose clicks say
// what they would do.
namespace p2sr::sandbox {
	class SamplePlayer {
	public:
		SamplePlayer( Ui& ui, Config& config );
		~SamplePlayer( );
		SamplePlayer( const SamplePlayer& )            = delete;
		SamplePlayer& operator=( const SamplePlayer& ) = delete;

		// before the screen that shows it. state: --player's, what is known of the player.
		bool start( const std::string& state );

		// the game's frame, seconds after the last one.
		void frame( float seconds );

		menu::PlayerCard& card( ) noexcept {
			return m_card;
		}

	private:
		const leaderboard::standing_t* standing( );
		bool                           standing_pending( ) const;
		os::http_response_t            personal_bests( const os::http_request_t& request );

		bool open_profile( );
		bool open_browser( );
		bool open_category( const char* category );
		bool open_setting( const char* label );

		Ui&              m_ui;
		Config&          m_config;
		Events           m_events;
		menu::PlayerCard m_card;
		std::string      m_state;
		std::string      m_folder;  // speedrun.com's answers, in a temp folder of its own
		std::uint64_t    m_frame{ 1 };
	};
}
