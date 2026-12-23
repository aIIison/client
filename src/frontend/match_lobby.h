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

	// the coop lobby's way into the game (docs/re/coop_lobby.md): the match session the stock coop lobby
	// runs on, driven without its window. hosting, joining and starting are the calls the game itself
	// makes, so a partner needs no client. invites go through Steam's overlay or its friends list. while
	// this game hosts, ui_lobby_noautostart keeps the game from starting by itself once the guest is ready.
	// with anything of the game's missing, the stock lobby stays. game thread only.
	class MatchLobby {
	public:
		// the lobby's state or its invites changed.
		using changed_fn_t = void ( * )( void* context );

		// why it couldn't connect to the game, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the engine dropped this game from a map. before is the session as it was in the map.
		using disconnected_fn_t = void ( * )( void* context, disconnect_reason_t reason, const lobby_state_t& before );

		struct sources_t {
			// all but the events may be null. without m_command the game's auto start stays.
			Events*           m_events;
			changed_fn_t      m_changed;
			failed_fn_t       m_failed;
			run_command_fn_t  m_command;
			void*             m_context;
			disconnected_fn_t m_disconnected;
		};

		static constexpr std::size_t max_invites{ 8 };

		// Portal 2's Steam app ID.
		static constexpr std::uint32_t portal2_app_id{ 620 };

		// Steam's number for a friend (k_EFriendRelationshipFriend).
		static constexpr int friend_relationship{ 3 };

		// Steam's LobbyInvite_t: who invites, to which lobby, and for which game (a CGameID).
		struct steam_invite_t {
			std::uint64_t m_from;
			std::uint64_t m_lobby;
			std::uint64_t m_game;
		};

		// whether this CGameID is Portal 2's.
		static bool portal2_game( std::uint64_t game ) noexcept;

		// why an invite isn't listed, or null for one that is: for Portal 2, to a Steam lobby, from a
		// friend. relationship is Steam's EFriendRelationship of the sender.
		static const char* invite_refusal( const steam_invite_t& invite, int relationship ) noexcept;

		// whether this OS has the values it needs.
		static bool supported( ) noexcept;

		MatchLobby( ) = default;
		~MatchLobby( );
		MatchLobby( const MatchLobby& )            = delete;
		MatchLobby& operator=( const MatchLobby& ) = delete;

		// follows the frames, and connects once the matchmaking module is loaded. false on an unsupported
		// OS.
		bool install( const sources_t& sources );
		void remove( );

		// off, it does nothing, and leaves the game's auto start alone.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		// whether the game's match framework was found and its events come in.
		bool connected( ) const noexcept {
			return m_subscription != nullptr;
		}

		// whether Steam's friends and invites can be reached.
		bool steam( ) const noexcept {
			return m_friends != nullptr;
		}

		const lobby_state_t& state( ) const noexcept {
			return m_state;
		}

		// hosts a private coop session on map, or changes the map and mode of the one this game hosts.
		// false when it isn't connected, or this game is a guest.
		bool host( const char* map, lobby_mode_t mode );

		// starts the map for both players. false unless this game hosts and the partner is ready.
		bool start( );

		// leaves the session, or closes the hosted one.
		bool leave( );

		// joins a friend's session by its Steam lobby, as the game's own invite does.
		bool join( std::uint64_t lobby );

		// opens the Steam overlay's invite dialog for the hosted lobby.
		bool invite_overlay( );

		// invites one friend to the hosted lobby.
		bool invite( std::uint64_t friend_id );

		// every friend, offline ones too, for comparing times.
		bool friend_ids( std::vector< std::uint64_t >& ids ) const;

		// the online friends, those playing Portal 2 first, then by name.
		std::size_t friends( lobby_friend_t* out, std::size_t capacity ) const;

		// a user's small Steam picture, a friend's or anyone's. ready with the pixels in out, pending while
		// Steam fetches it, and none without Steam or when the picture is larger than out.
		avatar_status_t avatar( std::uint64_t id, avatar_t& out ) const;

		// the invites that came since install, the newest last.
		std::size_t invites( lobby_invite_t* out, std::size_t capacity ) const;
		void        forget_invite( std::uint64_t lobby ) noexcept;

		// the KeyValues text host( ) hands the game: a new session's settings, or with update the change to
		// the hosted one. false when map isn't one plain word.
		static bool session_text( const char* map, lobby_mode_t mode, bool update, char* out, std::size_t size );

		// reads a session into state. system is its system data and settings its settings, and either may
		// be null.
		static void read_session( const sdk::key_symbols_t& symbols, const sdk::KeyValues* system,
		                          const sdk::KeyValues* settings, lobby_state_t& state );

		// whether the session carries the cheat mark, game/sv_cheats (docs/re/coop.md). the game sets it
		// once sv_cheats was on, and from then on every level's end sends ChallengeModeCheatSession instead
		// of the result.
		bool cheat_marked( ) const;

		// takes the cheat mark out, for a level that started with sv_cheats really off, so its end sends
		// the result again. only where this game runs the server, and only once the engine's
		// sv_cheats_flagged is 0, or the game sets the mark again. true when it is gone.
		bool clear_cheat_mark( );

		// the change clear_cheat_mark( ) makes to the session.
		static constexpr const char* cheat_mark_delete{ "delete { game { sv_cheats delete } }" };

		// whether these settings carry the cheat mark.
		static bool cheat_marked( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings );

		// how many coop maps this player has completed, by the game's MP.complete values (docs/re/coop.md,
		// "Reading the progress"). -1 when they can't be read.
		std::int32_t maps_complete( ) const;

		// the same, from what describes the values and the player who has them.
		static std::int32_t maps_complete( const sdk::TitleDataFieldsDescription_t* fields, sdk::IPlayerLocal* player );

		// which reason the text of an OnEngineDisconnectReason event means (docs/re/coop_lobby.md).
		static disconnect_reason_t disconnect_reason( const char* text ) noexcept;

		// the client's p2sr_status lines.
		void print_status( print_fn_t print, void* context ) const;

	private:
		// objects the game or Steam calls through a vtable we make. sink_t is an IMatchEventsSink, whose
		// one slot is OnEvent( event ). steam_callback_t is a CCallbackBase, with its flags at 4 and the
		// callback's ID at 8.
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

		static void P2SR_THISCALL_HOOK         OnEvent( void* self P2SR_EDX, sdk::KeyValues* event );
		static void P2SR_THISCALL_HOOK         RunInvite( void* self P2SR_EDX, void* data );
		static void P2SR_THISCALL_HOOK         RunInviteResult( void* self P2SR_EDX, void* data, bool io_failure,
		                                                        std::uint64_t call );
		static std::int32_t P2SR_THISCALL_HOOK InviteSize( void* self P2SR_EDX );
		static void                            run_invite( void* self, const void* data );

		void on_frame( const frame_event_t& event );
		void on_event( const sdk::KeyValues* event );

		// finds the game's match framework. false while matchmaking isn't loaded, or for good (m_gave_up).
		bool connect( );
		void fail( const char* why );

		// reads the session again, and tells the client when it changed.
		void refresh( );

		// sets ui_lobby_noautostart, or puts it back.
		void hold_auto_start( bool hold );

		// the game's session, or null.
		sdk::IMatchSession* session( ) const noexcept;

		bool usable( ) const noexcept {
			return m_enabled.load( std::memory_order_relaxed ) && m_subscription;
		}

		// whether this game hosts a lobby that friends can be invited to.
		bool can_invite( ) const noexcept {
			return usable( ) && m_state.m_role == lobby_role_t::host && m_state.m_lobby;
		}

		// Steam's side (match_lobby_steam.cpp).
		void connect_steam( );
		void disconnect_steam( );
		void on_invite( const steam_invite_t& invite );

		sources_t        m_sources{ };
		std::atomic_bool m_enabled{ true };
		std::uint32_t    m_frames{ };
		bool             m_gave_up{ };
		bool             m_dirty{ };  // the session has to be read again

		// the game's side.
		sdk::IMatchFramework*          m_framework{ };
		sdk::IMatchEventsSubscription* m_subscription{ };
		sdk::IKeyValuesSystem*         m_key_values_system{ };
		sdk::key_symbols_t             m_symbols{ };
		void*                          m_sink_vmt[ 1 ]{ };
		sink_t                         m_sink{ };
		bool                           m_holding{ };  // ui_lobby_noautostart is 1 because of us

		// Steam's interfaces, and the invite callback registered with it.
		void*            m_friends{ };
		void*            m_matchmaking{ };
		void*            m_utils{ };
		void*            m_callback_vmt[ 3 ]{ };
		steam_callback_t m_callback{ };

		// the session.
		lobby_state_t m_state{ };
		bool          m_joining{ };        // join( ) asked, and no session is there yet
		bool          m_partner_ready{ };  // the guest's game said it is ready
		bool          m_failed{ };         // the session reported an error, and closes in the next frame
		char          m_error[ 96 ]{ };

		lobby_invite_t m_invites[ max_invites ]{ };
		std::size_t    m_invite_count{ };
	};

}
