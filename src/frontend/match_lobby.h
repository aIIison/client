#pragma once

#include "callback.h"
#include "component.h"
#include "events.h"
#include "game_state.h"
#include "key_values.h"
#include "match_lobby_state.h"
#include "matchmaking/match_framework.h"
#include "render/avatar_cache.h"
#include "steam/steam_api.h"
#include "vstdlib/key_values_system.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	// the coop lobby's way into the game (docs/re/coop_lobby.md): the match session the stock lobby runs on, driven
	// with the calls the game itself makes, so a partner needs no client. while this game hosts, ui_lobby_noautostart
	// keeps it from starting by itself. with anything missing, the stock lobby stays. game thread only.
	class MatchLobby : public SelfAdding< MatchLobby, Component > {
	public:
		// the lobby's state or its invites changed.
		using changed_fn_t = void ( * )( void* context );

		// why it couldn't connect to the game, as one sentence.
		using failed_fn_t = void ( * )( void* context, const char* why );

		// the engine dropped this game from a map. before is the session as it was in the map.
		using disconnected_fn_t = void ( * )( void* context, disconnect_reason_t reason, const lobby_state_t& before );

		// a coop session on the game's own maps came or went, on this machine alone too. it counts from its lobby on.
		using coop_fn_t = void ( * )( void* context, bool coop );

		struct sources_t {
			// all but the events may be null. without m_command the game's auto start stays.
			Events*           m_events;
			changed_fn_t      m_changed;
			failed_fn_t       m_failed;
			run_command_fn_t  m_command;
			void*             m_context;
			disconnected_fn_t m_disconnected;
			coop_fn_t         m_coop;  // may be null
		};

		// why an invite isn't listed, or null for one that is: for Portal 2, to a Steam lobby, from a
		// friend. relationship is Steam's EFriendRelationship of the sender.
		static const char* invite_refusal( const sdk::LobbyInvite_t& invite, int relationship ) noexcept;

		MatchLobby( );
		~MatchLobby( ) override;

		void install( ) override;
		void remove( ) override;

		// clear_cheat_mark: what the level's start found of the session's cheat mark, and did about it.
		void report( Report& report ) const override;

		// it works while the coop lobby's row is on.
		void follow( ) override;

		// follows the frames, and connects once the matchmaking module is loaded.
		bool install( const sources_t& sources );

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

		// -- a workshop map's session (match_lobby_workshop.cpp) --

		// the host tells the guest which map to have. false without one who can be told.
		bool offer_map( const workshop_ids_t& map );

		// how much of the map this player has. a stock partner goes on once both have all of it.
		bool send_progress( std::int32_t percent );

		// the guest has the map: the host may start.
		bool send_ready( );

		// the guest: nothing is told of the maps it played, and the host may name one.
		void send_history_end( );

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

		// the same in twice the size, for a picture larger than a list's.
		avatar_status_t medium_avatar( std::uint64_t id, avatar_t& out ) const;

		// the invites that came since install, the newest last.
		std::size_t invites( lobby_invite_t* out, std::size_t capacity ) const;
		void        forget_invite( std::uint64_t lobby ) noexcept;

		// the KeyValues text host( ) hands the game: a new session's settings, or with update the change to
		// the hosted one. false when map isn't one plain word.
		static bool session_text( const char* map, lobby_mode_t mode, bool update, char* out, std::size_t size );

		// the game's own word for the mode in a session's settings.
		static const char* mode_text( lobby_mode_t mode ) noexcept;

		// a coop map that isn't a course's: no reset clears what the game saved of it.
		static bool outside_courses( const char* map ) noexcept;

		// what offer_map( ) and send_progress( ) hand the game.
		static bool offer_text( const workshop_ids_t& map, char* out, std::size_t size );
		static bool progress_text( std::uint64_t player, std::int32_t percent, char* out, std::size_t size );

		// a player's SteamID in a session's settings.
		static std::uint64_t player_id( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings,
		                                bool host ) noexcept;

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

		// a level started that this game runs the server for, coop or single player challenge mode, in run mode with
		// sv_cheats off: the mark goes.
		void on_level_start( const level_start_event_t& event );

		// what a level's start found, for report( ).
		struct mark_check_t {
			coop_role_t m_role{ };
			bool        m_session{ };  // there is one to look at
			bool        m_marked{ };
			bool        m_clean_run{ };  // the level is one that clears the mark
			bool        m_cleared{ };
		};

		void note_cheat_mark( const mark_check_t& check ) noexcept;

		// the next level has nothing of the last one's.
		void on_map_loaded( const map_loaded_event_t& event );

		// the change clear_cheat_mark( ) makes to the session.
		static constexpr const char* cheat_mark_delete{ "delete { game { sv_cheats delete } }" };

		// whether these settings carry the cheat mark.
		static bool cheat_marked( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings );

		// the workshop map of the session that this player joined; null without one.
		const char* joined_workshop_map( ) const;

		// how many coop maps this player has completed, by the game's MP.complete values (docs/re/coop.md,
		// "Reading the progress"). -1 when they can't be read.
		std::int32_t maps_complete( ) const;

		// the same, from what describes the values and the player who has them.
		static std::int32_t maps_complete( const sdk::TitleDataFieldsDescription_t* fields, sdk::IPlayerLocal* player );

		// one line "saved <name> <0|1>" for each coop map and taunt this player's saved values have. it only reads them.
		void print_saved( print_fn_t print, void* context ) const;

		// the same, from what describes the values and the player who has them. false when they can't be read.
		static bool print_saved( const sdk::TitleDataFieldsDescription_t* fields, sdk::IPlayerLocal* player,
		                         print_fn_t print, void* context );

		// which reason the text of an OnEngineDisconnectReason event means (docs/re/coop_lobby.md).
		static disconnect_reason_t disconnect_reason( const char* text ) noexcept;

		// the log's line for that text. only words the game itself has go into it: some of its texts name a player, and a
		// disconnect command can hold any.
		static std::string disconnect_line( const char* text, coop_role_t role, const char* map );

		// whether the match framework has a session of any kind, an offline one too, asked right now: "1" or "0", or
		// "unknown" until the framework is there. state( ) shows online coop sessions alone.
		const char* any_session( ) const noexcept;

		// the client's p2sr_status lines.
		void print_status( print_fn_t print, void* context ) const;

	private:
		sources_t client_sources( ) const;

		avatar_status_t find_avatar( std::uint64_t id, bool medium, avatar_t& out ) const;

		// what the game calls with every match event.
		class EventSink final : public sdk::IMatchEventsSink {
		public:
			explicit EventSink( MatchLobby& lobby ) noexcept : m_lobby{ lobby } {
			}

			void OnEvent( sdk::KeyValues* event ) override;

		private:
			MatchLobby& m_lobby;
		};

		// what Steam calls with every invite.
		class InviteCallback final : public sdk::CCallbackBase {
		public:
			explicit InviteCallback( MatchLobby& lobby ) noexcept : m_lobby{ lobby } {
			}

			void Run( void* data ) override;
			void Run( void* data, bool io_failure, std::uint64_t call ) override;
			int  GetCallbackSizeBytes( ) override;

		private:
			MatchLobby& m_lobby;
		};

		void log_disconnect( const char* reason ) const;
		void on_frame( const frame_event_t& event );
		void on_event( const sdk::KeyValues* event );

		// a workshop map's session (match_lobby_workshop.cpp). true for an event of one.
		bool          on_workshop_event( const char* name, const sdk::KeyValues* event );
		void          note_progress( std::int32_t percent ) noexcept;
		bool          send( const char* command, const char* text );
		std::uint64_t player_id( bool partner ) const;

		// finds the game's match framework. false while matchmaking isn't loaded, or for good (m_gave_up).
		bool connect( );
		void give_up( const char* why );

		// reads the session again, and tells the client when it changed.
		void refresh( );
		void follow_coop( sdk::IMatchSession* found );
		void forget_partner( ) noexcept;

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
		void on_invite( const sdk::LobbyInvite_t& invite );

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
		EventSink                      m_sink{ *this };
		bool                           m_holding{ };  // ui_lobby_noautostart is 1 because of us

		// Steam's interfaces, and the callback registered with it.
		sdk::ISteamFriends*     m_friends{ };
		sdk::ISteamMatchmaking* m_matchmaking{ };
		sdk::ISteamUtils*       m_utils{ };
		InviteCallback          m_invite_callback{ *this };

		// the session.
		lobby_state_t m_state{ };
		bool          m_coop_session{ };
		bool          m_joining{ };        // join( ) asked, and no session is there yet
		bool          m_partner_ready{ };  // the guest's game said it is ready

		// a workshop map's, as in lobby_state_t.
		bool           m_partner_listens{ };
		std::int32_t   m_partner_percent{ -1 };
		std::uint32_t  m_offers{ };
		workshop_ids_t m_offer{ };

		// what the last level's start found of the cheat mark, and on which side.
		const char* m_mark_word{ "none" };
		const char* m_mark_side{ "none" };

		bool m_failed{ };  // the session reported an error, and closes in the next frame
		char m_error[ 96 ]{ };

		lobby_invite_t m_invites[ max_invites ]{ };
		std::size_t    m_invite_count{ };
	};

}
