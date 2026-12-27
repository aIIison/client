#pragma once

#include "callback.h"
#include "chat_takeover.h"
#include "client.h"
#include "community_coop_hold.h"
#include "coop/chat.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "coop/lobby_gate.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "match_lobby.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "coop/workshop_partner.h"
#include "workshop/item_query.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	namespace sdk {
		struct ConVar;
	}

	// coop: the lobby and match session, the link to a partner's client, the
	// recorded partner, Solo Co-op and the chat.
	struct CoopPart {
		explicit CoopPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_robot_switch( );
		void install_remote_view( );
		void install_recorded_partner( );
		void install_partner_session( );
		void install_test_drive( const recorded_partner::sources_t& partner_sources );
		void install_link( );
		void connect_link( );
		void install_coop_lobby( );

		// the host swap: the pause menu's entry, over the coop link and the match lobby.
		void install_host_swap( );
		void install_chat( );
		void add_commands( );

		// Solo Co-op: a coop map in a splitscreen game of its own, out of any
		// challenge mode session first. the Fullgame screen's Solo Co-op, and the
		// Practice screen's coop maps without a partner.
		bool start_solo_coop( const char* map, bool challenge = false );

		// a level of this game's own server is about to load.
		void prepare_level( const char* map );

		// starts a coop map in Practice with a recorded partner.
		bool start_partner( const char* map );

		// a level started that this game runs the server for, coop or single
		// player challenge mode, in run mode with sv_cheats off: the match
		// session's cheat mark goes.
		void clear_session_cheats( const char* map );

		// the workshop map of the coop session that this player joins; null without one.
		const char* session_workshop_map( ) const;

		// this player's coop progress in the game's own keeping, for the reset's wait.
		coop_lobby::coop_progress_t coop_progress( ) const;

		// coop_part.cpp: what Switch robot and the partner view ask of the client.
		bool               in_splitscreen_level( ) const;
		bool               level_loads( ) const;
		bool               solo_category_chosen( ) const;
		const sdk::ConVar* server_cheats( ) const;
		bool               cheats_on( ) const;
		void               release_held_buttons( );
		bool               demo_plays( ) const;

		// coop_part.cpp: what the link asks of the client, and what comes over it.
		coop::link_sources_t   link_sources( ) const;
		coop_role_t            coop_role( ) const;
		void                   connect_spawn_fix( );
		coop::restart_answer_t restart_for_guest( );
		coop_teleport_answer_t load_guest_bookmark( const coop::teleport_request_t& request );
		coop_savestate_reply_t use_guest_savestate( const coop::savestate_request_t& request );
		void                   follow_host_savestate( coop_savestate_news_t news, std::size_t slot, const char* why );

		// coop_lobby.cpp: the lobby screen and the match session behind it.
		bool                             start_lobby( );
		coop_lobby::coop_lobby_actions_t lobby_actions( ) const;
		bool                             start_session( );
		bool                             begins_run( const lobby_state_t& session ) const;
		const lobby_state_t*             lobby_state( ) const;
		MatchLobby::sources_t            match_sources( ) const;
		void                             session_changed( );
		coop_lobby::LobbyGate::sources_t gate_sources( ) const;
		bool                             host_lobby( const char* map, lobby_mode_t mode );
		bool                             join_lobby( std::uint64_t lobby );
		bool                             show_new_lobby( );
		void                             partner_gone( disconnect_reason_t reason, const lobby_state_t& before );

		// coop_workshop.cpp: a workshop map in the lobby.
		void                           connect_workshop( );
		coop_lobby::workshop_actions_t workshop_actions( ) const;
		const workshop::item_t*        workshop_answer( float seconds );
		bool                           play_workshop_solo( const char* map );
		void                           connect_workshop_partner( );
		bool                           workshop_number_here( std::uint64_t number ) const;

		// coop_lobby.cpp: the host swap. client_shutdown.cpp removes its frame listener.
		void                 host_swap_frame( const frame_event_t& event );
		coop::swap_actions_t swap_actions( ) const;
		std::uint64_t        own_steam_id( ) const;
		void                 open_new_lobby( );
		bool                 cover_swap( const char* map, std::int32_t step );
		void                 uncover_swap( );

		// coop_lobby.cpp: the chat.
		bool         start_chat( );
		std::int32_t chat_filter_flags( ) const;
		bool         hud_on( ) const;

		// coop_partner.cpp: what the recorded partner asks of the client.
		recorded_partner::sources_t partner_sources( ) const;
		void                        add_engine_sources( recorded_partner::sources_t& sources ) const;

		recorded_partner::demo_state_t partner_demo( const char* map, robot_t robot, char* path, std::size_t size,
		                                             std::int32_t* ticks );

		void note_wait( const partner_sync::event_t& event );
		void show_partner_chat( std::int32_t player, const char* text );
		bool name_partner( const char* name );
		void partner_problem( const char* why );

		// coop_partner.cpp: what a full run with a partner asks of the client.
		partner_session::sources_t session_sources( );
		const char*                leave_lobby( );
		bool                       match_session( ) const;
		bool                       partner_on( ) const;
		bool                       practise( );
		bool                       start_run_level( const char* map );
		void                       full_run_changed( bool active );

		Client* m_client{ };

		// the coop lobby, and the game's match session it drives.
		coop_lobby::CoopLobbyScreen m_coop_lobby;
		coop_lobby::LobbyGate       m_lobby_gate;  // a full run's level is left before either
		MatchLobby                  m_match_lobby;

		coop::Link            m_coop_link;         // a P2SR partner shares the host's timer
		coop::WorkshopPartner m_workshop_partner;  // and hears of a workshop map's end
		coop::HostSwap        m_host_swap;         // two P2SR players swap who hosts
		coop::RobotSwitch     m_robot_switch;      // Solo Co-op's Switch robot key
		coop::RemoteView      m_remote_view;       // co-op's partner view kept open

		// practising a coop map with a recorded partner, and its waits in the
		// level, for the run-finished panel.
		recorded_partner::RecordedPartner m_recorded_partner;
		partner_sets::PartnerSets         m_partner_sets;
		partner_session::PartnerSession   m_partner_session;
		partner_sync::log_t               m_partner_waits;

		// a workshop map in the lobby: the game's own way through one stands still, and Steam says what it is.
		CommunityCoopHold   m_community_hold;
		workshop::ItemQuery m_workshop_item;

		bool m_community_coop{ };  // the game was told that its workshop map is for two

		// a player driven from a demo's inputs, test mode only.
		recorded_partner::TestDrive m_test_drive;

		// what stands in for a real lobby or match session, test mode only (p2sr_test_lobby).
		enum class test_lobby_t : std::uint8_t {
			off,
			lobby,    // a new lobby is only printed
			session,  // a match session is there
		};
		test_lobby_t m_test_lobby{ };

		// the client's chat feed and chat box, and the takeover of the game's.
		chat::Chat   m_chat;
		ChatTakeover m_chat_takeover;
	};

	// a callback that calls coop: coop_callback< &CoopPart::start_partner >.
	template < auto... path >
	inline constexpr auto coop_callback = member_callback< &Client::coop, path... >;

	// one that calls the coop link: link_callback< &coop::Link::send_swap >.
	template < auto function >
	inline constexpr auto link_callback = coop_callback< &CoopPart::m_coop_link, function >;

}
