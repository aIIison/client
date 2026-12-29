#pragma once

#include "component.h"
#include "events.h"
#include "match_lobby_state.h"

#include <cstdint>

// a new lobby or an accepted invite waits here until this game has left a level that a match session must not see: with
// one, the game would save the levels finished with the recorded partner. game thread only.
namespace p2sr::coop_lobby {
	class LobbyGate : public SelfAdding< LobbyGate, Component > {
	public:
		// what the gate asks of the client. all are needed.
		struct sources_t {
			Events* m_events{ };
			void*   m_context{ };

			// a level is held that no match session may see, and the way out of it: false when the game took no command.
			bool ( *m_holds )( void* context ){ };
			bool ( *m_leave )( void* context ){ };

			// the match session's own (MatchLobby).
			bool ( *m_host )( void* context, const char* map, lobby_mode_t mode ){ };
			bool ( *m_join )( void* context, std::uint64_t lobby ){ };

			// opens the lobby's screen, which the level closed; false until there is a session to show.
			bool ( *m_show )( void* context ){ };

			void ( *m_notice )( void* context, const char* text ){ };
		};

		// a map that isn't left by then keeps the lobby shut.
		static constexpr float longest_wait{ 20.0f };

		LobbyGate( );
		~LobbyGate( ) override;

		void install( ) override;
		void remove( ) override;
		void first_frame( ) override;

		bool install( const sources_t& sources );

		// at once when no such level is held. otherwise true once it is on its way: the player hears of the rest.
		bool host( const char* map, lobby_mode_t mode );
		bool join( std::uint64_t lobby );

		// forgets what waits.
		void drop( ) noexcept;

		// something waits for the map to be left.
		bool waits( ) const noexcept {
			return m_phase == phase_t::leaves;
		}

		// test mode: what stands in for a real lobby or match session (p2sr_test_lobby).
		enum class test_lobby_t : std::uint8_t {
			off,
			lobby,    // a new lobby is only printed
			session,  // a match session is there
		};

		void pretend( test_lobby_t lobby ) noexcept {
			m_test_lobby = lobby;
		}

		bool pretends_session( ) const noexcept {
			return m_test_lobby == test_lobby_t::session;
		}

	private:
		enum class phase_t : std::uint8_t {
			idle,
			leaves,  // the map, first
			shows,   // the session is asked for: its screen comes with it
		};

		// a map to host, or a lobby to join.
		struct request_t {
			char          m_map[ 128 ]{ };
			lobby_mode_t  m_mode{ };
			std::uint64_t m_lobby{ };
		};

		// lobby_gate_client.cpp: what it asks of the client.
		sources_t client_sources( ) const;
		bool      open_lobby( const char* map, lobby_mode_t mode );
		bool      accept_invite( std::uint64_t lobby );
		bool      show_lobby( );

		bool at_once( ) const;
		bool ask( const request_t& request );
		void on_frame( const frame_event_t& event );
		void go_on( );

		sources_t    m_sources{ };
		request_t    m_request;
		phase_t      m_phase{ phase_t::idle };
		float        m_waited{ };
		std::int32_t m_menu_frames{ };
		test_lobby_t m_test_lobby{ };
	};
}
