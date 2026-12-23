#pragma once

#include "abi.h"

#include <cstdint>

// the signed-in Steam account, read at startup through the Steam API's flat exports, so it is known in the main menu
// instead of only once a map loads (docs/re/steam_user.md).
namespace p2sr {

	// an id from GetSteamID as the boards know it: the account id over the individual account base, the same value as the
	// local player's info gives (steam_id_from_player_info). 0 for anything but an individual account in the public
	// universe with an account id.
	std::uint64_t individual_steam_id( std::uint64_t raw ) noexcept;

	class SteamUser {
	public:
		// SteamAPI_SteamUser_v021: the ISteamUser021 interface, null until the game has initialised Steam.
		using user_fn_t = void*(P2SR_CDECL*)( );

		// SteamAPI_ISteamUser_GetSteamID: the CSteamID as a plain 64-bit value in edx:eax. GetSteamID itself returns it
		// through a hidden pointer that MSVC and GCC place differently. the export makes that call inside steam_api,
		// built for its own OS, so it is cdecl on Windows and Linux alike.
		using steam_id_fn_t = std::uint64_t( P2SR_CDECL* )( void* user );

		using fallback_fn_t = std::uint64_t ( * )( const void* context );

		// takes the exports of the loaded module with this file name. false when it isn't loaded or lacks either export,
		// and steam_id( ) stays 0.
		bool connect( const char* module ) noexcept;

		// the two functions directly; tests pass their own.
		void connect( user_fn_t user, steam_id_fn_t steam_id ) noexcept;

		// forgets the exports and the id.
		void disconnect( ) noexcept;

		bool connected( ) const noexcept {
			return m_user && m_steam_id;
		}

		// the signed-in account's id. 0 without the exports, before the game initialised Steam, or for an id that isn't
		// an individual account. it is remembered once known, as the account doesn't change while the game runs; until
		// then every call asks Steam. game thread only.
		std::uint64_t steam_id( ) const noexcept;

		// steam_id( ), or what the fallback gives when that is 0 (the local player's info, once a map loads).
		std::uint64_t steam_id_or( fallback_fn_t fallback, const void* context ) const noexcept;

	private:
		user_fn_t             m_user{ };
		steam_id_fn_t         m_steam_id{ };
		mutable std::uint64_t m_known{ };
	};

}
