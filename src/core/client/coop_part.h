#pragma once

#include "chat_takeover.h"
#include "client.h"
#include "coop/chat.h"
#include "coop/coop_link.h"
#include "coop/coop_lobby_screen.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "match_lobby.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"

namespace p2sr {

	// coop: the lobby and match session, the link to a partner's client, the
	// recorded partner, Solo Co-op and the chat.
	struct CoopPart {
		explicit CoopPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_robot_switch( );
		void install_remote_view( );
		void install_recorded_partner( );
		void install_test_drive( const recorded_partner::sources_t& partner_sources );
		void install_link( );
		void connect_link( );
		void install_coop_lobby( );
		// the host swap: the pause menu's entry, over the coop link and the match lobby.
		void install_host_swap( );
		void install_chat( );
		void add_commands( );

		static void host_swap_frame( void* client, const frame_event_t& event );

		// Solo Co-op: a coop map in a splitscreen game of its own, out of any
		// challenge mode session first. the Fullgame screen's Solo Co-op, and the
		// Practice screen's coop maps without a partner.
		bool start_solo_coop( const char* map, bool challenge = false );
		// starts a coop map in Practice with a recorded partner.
		bool start_partner( const char* map );

		// a level started that this game runs the server for, coop or single
		// player challenge mode, in run mode with sv_cheats off: the match
		// session's cheat mark goes.
		void clear_session_cheats( const char* map );
		// this player's coop progress in the game's own keeping, for the reset's wait.
		static coop_lobby::coop_progress_t coop_progress( void* context );

		Client* m_client{ };

		// the coop lobby, and the game's match session it drives.
		coop_lobby::CoopLobbyScreen m_coop_lobby;
		MatchLobby                  m_match_lobby;

		coop::Link        m_coop_link;     // a P2SR partner shares the host's timer
		coop::HostSwap    m_host_swap;     // two P2SR players swap who hosts
		coop::RobotSwitch m_robot_switch;  // Solo Co-op's Switch robot key
		coop::RemoteView  m_remote_view;   // co-op's partner view kept open

		// practising a coop map with a recorded partner, and its waits in the
		// level, for the run-finished panel.
		recorded_partner::RecordedPartner m_recorded_partner;
		partner_sync::log_t               m_partner_waits;
		// a player driven from a demo's inputs, test mode only.
		recorded_partner::TestDrive m_test_drive;

		// the client's chat feed and chat box, and the takeover of the game's.
		chat::Chat   m_chat;
		ChatTakeover m_chat_takeover;
	};

}
