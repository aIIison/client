#pragma once

#include "abi.h"
#include "callback.h"
#include "events.h"
#include "interfaces/key_values_system.h"
#include "interfaces/match.h"
#include "key_values.h"
#include "match_lobby_state.h"
#include "render/avatar_cache.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {

	// the coop lobby's way into the game: the match session the stock coop
	// lobby runs on, driven without the stock lobby window
	// (docs/re/coop_lobby.md). Hosting creates the session the game's own
	// "play online" does (a private Steam lobby), for a challenge mode
	// chamber (coop_challenge) or the campaign (coop); joining is
	// the call the game's own invite accept makes; Start is the session's
	// own Start command, which loads the map for both players. The session
	// talks to a stock partner exactly as the stock lobby would, so a
	// partner needs no client. Invites go through the Steam overlay or
	// Steam's friends list and lobby invite.
	//
	// While this game hosts, the game's own auto start (when the guest says
	// it is ready) is held with ui_lobby_noautostart, so the host picks the
	// map and starts. Everything on the game thread; with any interface
	// missing it stays off and the stock flow is untouched.
	class MatchLobby {
	public:
		// the lobby's state, an invite or the connection changed.
		using changed_fn_t = void ( * )( void* context );

		// it couldn't connect to the game; why, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the engine dropped this game from a map, and why. before is
		// the session as it was then: the next frame reads it again.
		using disconnected_fn_t = void ( * )( void* context, disconnect_reason_t reason, const lobby_state_t& before );

		struct sources_t {
			Events*          m_events;
			changed_fn_t     m_changed;  // may be null
			failed_fn_t      m_failed;   // may be null
			run_command_fn_t m_command;  // may be null: the game's auto start stays
			void*            m_context;

			// appended: may be null; nobody hears of a disconnect.
			disconnected_fn_t m_disconnected;
		};

		static constexpr std::size_t   max_invites{ 8 };
		static constexpr std::uint32_t find_interval_frames{ 60 };

		// the Steam app ID friends play Portal 2 under.
		static constexpr std::uint32_t portal2_app_id{ 620 };

		// Steam's EFriendRelationship k_EFriendRelationshipFriend.
		static constexpr int friend_relationship{ 3 };

		// Steam's LobbyInvite_t: who invited, to which lobby, for which
		// game (a CGameID).
		struct steam_invite_t {
			std::uint64_t m_from;
			std::uint64_t m_lobby;
			std::uint64_t m_game;
		};

		// a CGameID of Portal 2.
		static bool portal2_game( std::uint64_t game ) noexcept;

		// why an invite isn't listed, or null for one that is: a Portal 2
		// invite to a Steam lobby from a friend (relationship is Steam's
		// EFriendRelationship of the sender). tests call it with their own.
		static const char* invite_refusal( const steam_invite_t& invite, int relationship ) noexcept;

		// true when the running OS has the values it needs.
		static bool supported( ) noexcept;

		MatchLobby( ) = default;
		~MatchLobby( );
		MatchLobby( const MatchLobby& )            = delete;
		MatchLobby& operator=( const MatchLobby& ) = delete;

		// listens to frames until the matchmaking module is loaded, then
		// connects once. false on an unsupported OS.
		bool install( const sources_t& sources );
		void remove( );

		// off: it acts on nothing and leaves the game's auto start alone.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// the match framework is reached and its events come in.
		bool connected( ) const noexcept {
			return m_subscription != nullptr;
		}

		// Steam's friends and invites are reachable.
		bool steam( ) const noexcept {
			return m_friends != nullptr;
		}

		const lobby_state_t& state( ) const noexcept {
			return m_state;
		}

		// host a private coop session on map in mode, or change the map and
		// mode of the one this game hosts. false when it isn't connected, or
		// this game is a guest.
		bool host( const char* map, lobby_mode_t mode );

		// the host starts the map for both: the session's Start command.
		// false unless this game hosts and the partner is ready.
		bool start( );

		// leave or close the session, whichever this game has.
		bool leave( );

		// join a friend's session by its Steam lobby, as the game's own
		// invite accept does.
		bool join( std::uint64_t lobby );

		// the Steam overlay's invite dialog for the hosted lobby.
		bool invite_overlay( );

		// invite one friend to the hosted lobby through Steam.
		bool invite( std::uint64_t friend_id );

		// All direct friends, including offline players, for local board comparisons.
		bool friend_ids( std::vector< std::uint64_t >& ids ) const;

		// the online friends, those playing Portal 2 first, then by name.
		std::size_t friends( lobby_friend_t* out, std::size_t capacity ) const;

		// a user's small Steam avatar (a friend's, or anyone's: Steam is asked for
		// a stranger's information first): ready with the pixels in out,
		// pending while Steam still fetches it (it says 0 until then), none
		// without Steam or for a picture larger than out holds.
		avatar_status_t avatar( std::uint64_t id, avatar_t& out ) const;

		// the Portal 2 invites from friends Steam announced since install, newest last.
		std::size_t invites( lobby_invite_t* out, std::size_t capacity ) const;
		void        forget_invite( std::uint64_t lobby ) noexcept;

		// the KeyValues text host( ) hands the game: a new session's
		// settings, or with update the change of the hosted one. false for a
		// map that isn't one plain word. tests read it back with read_session.
		static bool session_text( const char* map, lobby_mode_t mode, bool update, char* out, std::size_t size );

		// reading a session's settings into state, without the game; tests
		// call it with their own trees. system is the session's system
		// data, settings its settings; either may be null.
		static void read_session( const sdk::key_symbols_t& symbols, const sdk::key_values_t* system,
		                          const sdk::key_values_t* settings, lobby_state_t& state );

		// the session's cheat mark (docs/re/coop.md): the game's match
		// title puts game/sv_cheats in the session's settings once sv_cheats
		// was on, and from then on the server's level end sends
		// ChallengeModeCheatSession instead of the result.
		bool cheat_marked( ) const;

		// a level started with sv_cheats really off: the mark comes out of
		// the session's settings through its own settings update, so that
		// level's end sends the result again. only where this game runs the
		// server (a guest's session has nothing the server reads), and only
		// after the engine's sv_cheats_flagged is 0, or the title marks it
		// again. true when the mark is gone afterwards.
		bool clear_cheat_mark( );

		// the update clear_cheat_mark( ) hands the session.
		static constexpr const char* cheat_mark_delete{ "delete { game { sv_cheats delete } }" };

		// whether a session's settings carry the cheat mark; tests call it
		// with their own trees.
		static bool cheat_marked( const sdk::key_symbols_t& symbols, const sdk::key_values_t* settings );

		// how many coop maps this player's game has as complete: its
		// MP.complete values (docs/re/coop.md, "Reading the progress"). -1
		// when they can't be read.
		std::int32_t maps_complete( ) const;

		// the same from the values' description and the player that has
		// them; tests call it with their own.
		static std::int32_t maps_complete( const sdk::title_data_field_t* fields, sdk::IPlayerLocal* player );

		// the reason text of the engine's OnEngineDisconnectReason, sorted
		// (docs/re/coop_lobby.md); tests call it with the game's texts.
		static disconnect_reason_t disconnect_reason( const char* text ) noexcept;

		// the client's p2sr_status lines.
		void print_status( print_fn_t print, void* context ) const;

	private:
		// an object the game or Steam calls through its vtable: the events
		// sink (IMatchEventsSink, one slot: OnEvent( event )) and the invite
		// callback (Steam's CCallbackBase: flags at 4, the callback's ID at 8).
		struct sink_t {
			void* const* m_vmt;
			MatchLobby*  m_lobby;
		};

		struct steam_callback_t {
			void* const* m_vmt;
			std::uint8_t m_flags;
			std::int32_t m_id;
			MatchLobby*  m_lobby;
		};

		static void P2SR_THISCALL_HOOK         OnEvent( void* self P2SR_EDX, sdk::key_values_t* event );
		static void P2SR_THISCALL_HOOK         RunInvite( void* self P2SR_EDX, void* data );
		static void P2SR_THISCALL_HOOK         RunInviteResult( void* self P2SR_EDX, void* data, bool io_failure,
		                                                        std::uint64_t call );
		static std::int32_t P2SR_THISCALL_HOOK InviteSize( void* self P2SR_EDX );
		static void                            run_invite( void* self, const void* data );
		static void                            on_frame( void* context, const frame_event_t& event );

		bool                connect( );
		void                connect_steam( );
		void                fail( const char* why );
		void                on_event( const sdk::key_values_t* event );
		void                on_invite( const steam_invite_t& invite );
		void                refresh( );
		void                hold_auto_start( bool hold );
		sdk::IMatchSession* session( ) const noexcept;
		bool                usable( ) const noexcept {
            return m_enabled.load( std::memory_order_relaxed ) && m_subscription;
		}

		sources_t        m_sources{ };
		std::atomic_bool m_enabled{ true };
		std::uint32_t    m_frames{ };
		bool             m_gave_up{ };
		bool             m_dirty{ };

		// the game's side.
		sdk::IMatchFramework*          m_framework{ };
		sdk::IMatchEventsSubscription* m_subscription{ };
		sdk::IKeyValuesSystem*         m_key_values_system{ };
		sdk::key_symbols_t             m_symbols{ };
		void*                          m_sink_vmt[ 1 ]{ };
		sink_t                         m_sink{ };
		bool                           m_holding{ };  // ui_lobby_noautostart is 1 because of us

		// Steam's flat API, and the invite callback registered with it.
		void*            m_friends{ };
		void*            m_matchmaking{ };
		void*            m_utils{ };
		void*            m_callback_vmt[ 3 ]{ };
		steam_callback_t m_callback{ };

		lobby_state_t  m_state{ };
		bool           m_joining{ };        // join( ) asked; no session seen yet
		bool           m_partner_ready{ };  // the guest's ClientReadyToStart came
		bool           m_failed{ };         // the session reported an error; it is closed next frame
		char           m_error[ 96 ]{ };
		lobby_invite_t m_invites[ max_invites ]{ };
		std::size_t    m_invite_count{ };
	};

}
