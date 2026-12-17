#pragma once

#include "config.h"
#include "coop_lobby/coop_lobby_screen.h"
#include "events.h"
#include "game_state.h"
#include "match_lobby_state.h"
#include "ui.h"

#include <array>
#include <string>

// ui_sandbox --coop-lobby [host|guest|campaign|stars]: the coop lobby over a
// made-up Steam session. host (the default) creates the lobby on Doors: a
// friend joins after a moment and gets ready, then Start says what the game
// would do. campaign does the same for a coop fullgame run, as the Fullgame
// screen's New game opens it; its Reset progress runs a pretend pass. guest shows a friend's lobby joined from the
// Steam overlay. A friend's
// invite waits in the card either way; Leave starts over. Two friends are
// starred (#1278); stars also gives the friends list the keys.
namespace p2sr::sandbox {
	void draw_avatar( std::uint64_t id, avatar_t& out );

	class SampleCoopLobby {
	public:
		explicit SampleCoopLobby( Ui& ui );
		~SampleCoopLobby( );
		SampleCoopLobby( const SampleCoopLobby& )            = delete;
		SampleCoopLobby& operator=( const SampleCoopLobby& ) = delete;

		bool start( const std::string& screen );

		// once per frame: the partner joins and gets ready on a timer, and a
		// closed lobby opens again after about a second.
		void frame( );

	private:
		static void say( void* context, const char* text );
		void        host( const char* map, lobby_mode_t mode );

		Ui&                         m_ui;
		Events                      m_events;
		Config                      m_config;  // the stars, for this run only
		game_state_t                m_state{ };
		lobby_state_t               m_lobby{ };
		coop_lobby::CoopLobbyScreen m_screen;
		run_mode_t                  m_mode{ run_mode_t::run };
		bool                        m_invited{ true };
		int                         m_frames{ };  // since the lobby was created
		int                         m_closed_frames{ };
		int                         m_pass_frames{ };  // since a reset pass's map started loading
		std::array< int, 20 >       m_avatar_asks{ };  // per sample friend (friend_count), to answer late
	};
}
