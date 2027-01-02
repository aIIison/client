#pragma once

#include "client.h"
#include "menus/player_card.h"
#include "http.h"

#include <string>

// ui_sandbox: a made-up player for the main menu's player card and the other screens' profile box.
namespace p2sr::sandbox {
	// their account on the boards.
	inline constexpr const char* sample_profile{ "76561198000000042" };

	class SamplePlayer {
	public:
		explicit SamplePlayer( Client& client );
		~SamplePlayer( );
		SamplePlayer( const SamplePlayer& )            = delete;
		SamplePlayer& operator=( const SamplePlayer& ) = delete;

		// before the screen that shows it. state: --player's, what is known of the player.
		bool start( const std::string& state );

		// the game's frame, seconds after the last one.
		void frame( float seconds );

	private:
		void                set_standing( );
		os::http_response_t personal_bests( const os::http_request_t& request );

		Client&           m_client;
		menu::PlayerCard& m_card{ m_client.get< menu::PlayerCard >( ) };
		std::string       m_state;
		std::string       m_folder;  // speedrun.com's answers, in a temp folder of its own
	};
}
