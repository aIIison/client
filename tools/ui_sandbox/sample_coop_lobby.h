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

		// host (the default): the lobby on Doors, a friend joins and gets ready. campaign: the same for a coop fullgame
		// run, whose Reset progress runs a pretend pass. dropped: such a run after its partner left in a later level. guest:
		// a friend's lobby, joined. stars: also gives the friends list the keys. workshop, workshop-guest: see open_at.
		bool start( const std::string& screen );

		// once per frame: the partner joins and gets ready on a timer, and a
		// closed lobby opens again after about a second.
		void frame( );

	private:
		// the steps of start.
		coop_lobby::coop_lobby_actions_t make_actions( );

		// workshop: a workshop map before its lobby is made. workshop-guest: a friend's lobby on one that isn't here yet,
		// and its download.
		bool open_at( const std::string& screen );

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

		// a made-up workshop map.
		coop_lobby::workshop_actions_t workshop_actions( );
		workshop::map_t                workshop_map( const char* ) const;
		std::string                    workshop_file( std::uint64_t ) const;
		bool                           play_solo( const char* );
		bool                           download( const workshop::map_t& map );
		void                           cancel_download( );
		void                           read_download( workshop::download_t& download ) const;
		os::http_response_t            paint_picture( const os::http_request_t& request );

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
		workshop::item_t            m_item;
		workshop::download_t        m_download{ };
		std::array< int, 20 >       m_avatar_asks{ };  // per sample friend (friend_count), to answer late
	};
}
