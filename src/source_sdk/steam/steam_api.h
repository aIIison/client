#pragma once

#include "exported.h"
#include "game_modules.h"

#include <cstdint>

// the C functions of the game's own Steam library that the coop lobby uses (docs/re/coop_lobby.md), and what
// waits for its answers (docs/re/steam_ugc.md). a call takes the interface first.
namespace p2sr::sdk {

	// Portal 2's app.
	inline constexpr std::uint32_t portal2_app{ 620 };

	// -- IDs (steamclientpublic.h) --

	// a Steam ID (CSteamID) has the account in its low 32 bits, then 20 bits of instance, 4 of an EAccountType and 8 of
	// an EUniverse.
	inline constexpr std::uint64_t k_EUniversePublic{ 1 };
	inline constexpr std::uint64_t k_EAccountTypeIndividual{ 1 };
	inline constexpr std::uint64_t k_EAccountTypeChat{ 8 };

	constexpr std::uint64_t account_type( std::uint64_t id ) noexcept {
		return ( id >> 52 ) & 0xf;
	}

	constexpr std::uint64_t universe( std::uint64_t id ) noexcept {
		return id >> 56;
	}

	// a player's ID. they all are of instance 1.
	constexpr std::uint64_t player_steam_id( std::uint32_t account ) noexcept {
		return k_EUniversePublic << 56 | k_EAccountTypeIndividual << 52 | std::uint64_t{ 1 } << 32 | account;
	}

	// a game's ID (CGameID) starts with its app.
	constexpr std::uint32_t app_of_game( std::uint64_t game ) noexcept {
		return static_cast< std::uint32_t >( game & 0xffffff );
	}

	// -- answers --

	// EResult.
	inline constexpr std::int32_t k_EResultNone{ 0 };
	inline constexpr std::int32_t k_EResultOK{ 1 };
	inline constexpr std::int32_t k_EResultFail{ 2 };
	inline constexpr std::int32_t k_EResultNoConnection{ 3 };
	inline constexpr std::int32_t k_EResultAccessDenied{ 15 };
	inline constexpr std::int32_t k_EResultTimeout{ 16 };
	inline constexpr std::int32_t k_EResultServiceUnavailable{ 20 };
	inline constexpr std::int32_t k_EResultNotLoggedOn{ 21 };
	inline constexpr std::int32_t k_EResultConnectFailed{ 35 };
	inline constexpr std::int32_t k_EResultRateLimitExceeded{ 84 };

	// -- friends (isteamfriends.h, isteammatchmaking.h) --

	// an EFriendRelationship, an EFriendFlags and an EPersonaState: a real friend, only those, and offline.
	inline constexpr int k_EFriendRelationshipFriend{ 3 };
	inline constexpr int k_EFriendFlagImmediate{ 0x04 };
	inline constexpr int k_EPersonaStateOffline{ 0 };

	// someone invites the player to a lobby.
	struct LobbyInvite_t {
		static constexpr int k_iCallback{ 503 };

		std::uint64_t m_ulSteamIDUser;
		std::uint64_t m_ulSteamIDLobby;
		std::uint64_t m_ulGameID;
	};
	static_assert( sizeof( LobbyInvite_t ) == 24, "LobbyInvite_t ABI changed" );

	// what a friend plays.
	struct FriendGameInfo_t {
		std::uint64_t m_gameID;
		std::uint32_t m_unGameIP;
		std::uint16_t m_usGamePort;
		std::uint16_t m_usQueryPort;
		std::uint64_t m_steamIDLobby;
	};
	static_assert( sizeof( FriendGameInfo_t ) == 24, "FriendGameInfo_t ABI changed" );

	// the player's friends, their pictures, and the Steam overlay.
	class ISteamFriends {
	public:
		static constexpr Exported< Free< int( ISteamFriends* friends, int flags ) > > GetFriendCount{ steam_api, "SteamAPI_ISteamFriends_GetFriendCount" };

		static constexpr Exported< Free< std::uint64_t( ISteamFriends* friends, int index, int flags ) > > GetFriendByIndex{ steam_api, "SteamAPI_ISteamFriends_GetFriendByIndex" };

		// an EFriendRelationship.
		static constexpr Exported< Free< int( ISteamFriends* friends, std::uint64_t id ) > > GetFriendRelationship{ steam_api, "SteamAPI_ISteamFriends_GetFriendRelationship" };

		static constexpr Exported< Free< const char*( ISteamFriends* friends, std::uint64_t id ) > > GetFriendPersonaName{ steam_api, "SteamAPI_ISteamFriends_GetFriendPersonaName" };

		// an EPersonaState.
		static constexpr Exported< Free< int( ISteamFriends* friends, std::uint64_t id ) > > GetFriendPersonaState{ steam_api, "SteamAPI_ISteamFriends_GetFriendPersonaState" };

		// false when the friend plays nothing.
		static constexpr Exported< Free< bool( ISteamFriends* friends, std::uint64_t id, FriendGameInfo_t* info ) > > GetFriendGamePlayed{ steam_api, "SteamAPI_ISteamFriends_GetFriendGamePlayed" };

		static constexpr Exported< Free< void( ISteamFriends* friends, std::uint64_t lobby ) > > ActivateGameOverlayInviteDialog{ steam_api, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog" };

		static constexpr Exported< Free< bool( ISteamFriends* friends, std::uint64_t id, bool name_only ) > > RequestUserInformation{ steam_api, "SteamAPI_ISteamFriends_RequestUserInformation" };

		// an image of ISteamUtils, 32 or 64 pixels wide. 0 until Steam has the picture, which it fetches on this call.
		static constexpr Exported< Free< int( ISteamFriends* friends, std::uint64_t id ) > > GetSmallFriendAvatar{ steam_api, "SteamAPI_ISteamFriends_GetSmallFriendAvatar" };

		static constexpr Exported< Free< int( ISteamFriends* friends, std::uint64_t id ) > > GetMediumFriendAvatar{ steam_api, "SteamAPI_ISteamFriends_GetMediumFriendAvatar" };
	};

	// the signed-in player.
	class ISteamUser {
	public:
		// false without a connection to Steam's servers.
		static constexpr Exported< Free< bool( ISteamUser* user ) > > BLoggedOn{ steam_api, "SteamAPI_ISteamUser_BLoggedOn" };

		static constexpr Exported< Free< std::uint64_t( ISteamUser* user ) > > GetSteamID{ steam_api, "SteamAPI_ISteamUser_GetSteamID" };
	};

	// Steam's own lobbies.
	class ISteamMatchmaking {
	public:
		static constexpr Exported< Free< bool( ISteamMatchmaking* matchmaking, std::uint64_t lobby, std::uint64_t invitee ) > > InviteUserToLobby{ steam_api, "SteamAPI_ISteamMatchmaking_InviteUserToLobby" };
	};

	class ISteamUtils {
	public:
		static constexpr Exported< Free< bool( ISteamUtils* utils ) > > IsOverlayEnabled{ steam_api, "SteamAPI_ISteamUtils_IsOverlayEnabled" };

		static constexpr Exported< Free< bool( ISteamUtils* utils, int image, std::uint32_t* width, std::uint32_t* height ) > > GetImageSize{ steam_api, "SteamAPI_ISteamUtils_GetImageSize" };

		// size is in bytes, four for each pixel.
		static constexpr Exported< Free< bool( ISteamUtils* utils, int image, std::uint8_t* buffer, int size ) > > GetImageRGBA{ steam_api, "SteamAPI_ISteamUtils_GetImageRGBA" };
	};

	// the interfaces themselves; each is null without Steam.
	inline constexpr Exported< Free< ISteamUser*( ) > >        SteamUser{ steam_api, "SteamAPI_SteamUser_v021" };
	inline constexpr Exported< Free< ISteamFriends*( ) > >     SteamFriends{ steam_api, "SteamAPI_SteamFriends_v017" };
	inline constexpr Exported< Free< ISteamMatchmaking*( ) > > SteamMatchmaking{ steam_api, "SteamAPI_SteamMatchmaking_v009" };
	inline constexpr Exported< Free< ISteamUtils*( ) > >       SteamUtils{ steam_api, "SteamAPI_SteamUtils_v010" };

	// what Steam calls for one kind of event. a compiler puts the two Runs in an order of its own (MSVC the last one
	// first), which is the order that Steam's library for the same OS expects.
	class CCallbackBase {
	public:
		// the flag that SteamAPI_RegisterCallback sets.
		static constexpr std::uint8_t k_ECallbackFlagsRegistered{ 0x01 };

		virtual void Run( void* data ) = 0;

		// for the result of a call.
		virtual void Run( void* data, bool io_failure, std::uint64_t call ) = 0;

		virtual int GetCallbackSizeBytes( ) = 0;

		std::uint8_t m_nCallbackFlags{ };
		std::int32_t m_iCallback{ };  // the kind of event

	protected:
		// nothing deletes one through this: a virtual destructor would add a slot.
		~CCallbackBase( ) = default;
	};

	inline constexpr Exported< Free< void( CCallbackBase* callback, std::int32_t event ) > > SteamAPI_RegisterCallback{ steam_api, "SteamAPI_RegisterCallback" };
	inline constexpr Exported< Free< void( CCallbackBase* callback ) > >                     SteamAPI_UnregisterCallback{ steam_api, "SteamAPI_UnregisterCallback" };

	// the same for the answer to one call.
	inline constexpr Exported< Free< void( CCallbackBase* callback, std::uint64_t call ) > > SteamAPI_RegisterCallResult{ steam_api, "SteamAPI_RegisterCallResult" };
	inline constexpr Exported< Free< void( CCallbackBase* callback, std::uint64_t call ) > > SteamAPI_UnregisterCallResult{ steam_api, "SteamAPI_UnregisterCallResult" };

}
