#include "steam_user.h"

#include "bridge/bridge_logic.h"
#include "module.h"

namespace p2sr {

	namespace {
		// CSteamID's 64 bits, as the public Steamworks headers lay them out:
		// the account id in the low 32, then 20 bits of instance, 4 of
		// account type and 8 of universe.
		constexpr unsigned      account_type_shift{ 52 };
		constexpr unsigned      universe_shift{ 56 };
		constexpr std::uint64_t account_type_individual{ 1 };
		constexpr std::uint64_t universe_public{ 1 };
	}

	std::uint64_t individual_steam_id( std::uint64_t raw ) noexcept {
		const auto account         = static_cast< std::uint32_t >( raw );
		const bool individual      = ( ( raw >> account_type_shift ) & 0xf ) == account_type_individual;
		const bool public_universe = ( raw >> universe_shift ) == universe_public;

		return account && individual && public_universe ? steam_id_base + account : 0;
	}

	bool SteamUser::connect( const char* module ) noexcept {
		const Module steam_api{ module };
		connect( steam_api.export_function< user_fn_t >( "SteamAPI_SteamUser_v021" ),
		         steam_api.export_function< steam_id_fn_t >( "SteamAPI_ISteamUser_GetSteamID" ) );

		return connected( );
	}

	void SteamUser::connect( user_fn_t user, steam_id_fn_t steam_id ) noexcept {
		m_user     = user;
		m_steam_id = steam_id;
		m_known    = 0;
	}

	void SteamUser::disconnect( ) noexcept {
		connect( nullptr, nullptr );
	}

	std::uint64_t SteamUser::steam_id( ) const noexcept {
		if( m_known || !connected( ) )
			return m_known;

		// null until the game initialised Steam (SteamAPI_Init); asking
		// again later is how the id shows up once it has.
		void* const user = m_user( );
		if( user )
			m_known = individual_steam_id( m_steam_id( user ) );

		return m_known;
	}

	std::uint64_t SteamUser::steam_id_or( fallback_fn_t fallback, const void* context ) const noexcept {
		if( const std::uint64_t id = steam_id( ) )
			return id;

		return fallback ? fallback( context ) : 0;
	}

}
