#pragma once

#include "config.h"
#include "coop/coop_lobby_screen.h"
#include "events.h"
#include "game_state.h"
#include "match_lobby_state.h"
#include "ui.h"

#include <array>
#include <string>

// ui_sandbox --coop-lobby: the coop lobby over a made-up Steam session. a friend's invite waits in the card;
// Leave starts over. two friends are starred.
namespace p2sr::sandbox {
	void draw_avatar( std::uint64_t id, avatar_t& out );

	class SampleCoopLobby {
	public:
		explicit SampleCoopLobby( Ui& ui );
		~SampleCoopLobby( );
		SampleCoopLobby( const SampleCoopLobby& )            = delete;
		SampleCoopLobby& operator=( const SampleCoopLobby& ) = delete;

		// host (the default): the lobby on Doors, a friend joins and gets ready, then Start says what the game would
		// do. campaign: the same for a coop fullgame run, whose Reset progress runs a pretend pass. guest: a friend's
		// lobby joined from the Steam overlay. stars: also gives the friends list the keys.
		bool start( const std::string& screen );

		// once per frame: the partner joins and gets ready on a timer, and a
		// closed lobby opens again after about a second.
		void frame( );

	private:
		// the steps of start.
		coop_lobby::coop_lobby_actions_t make_actions( );
		bool                             open_at( const std::string& screen );

		// the screen's actions.
		const lobby_state_t* lobby_state( ) const;
		bool                 press_host( const char* map, lobby_mode_t mode );
		bool                 press_start( );
		bool                 press_leave( );
		bool                 press_join( std::uint64_t lobby );
		bool                 press_invite_overlay( );
		avatar_status_t      friend_avatar( std::uint64_t id, avatar_t& out );
		std::size_t          list_invites( lobby_invite_t* out, std::size_t capacity ) const;
		void                 set_mode( run_mode_t mode );
		bool                 run_command( const char* line );
		bool                 leave_map( );
		coop_partner_t       partner( ) const;

		void say( const char* text );
		void host( const char* map, lobby_mode_t mode );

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
