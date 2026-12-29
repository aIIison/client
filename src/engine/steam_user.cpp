#include "steam_user.h"

#include "module.h"

namespace p2sr {

	std::uint64_t individual_steam_id( std::uint64_t raw ) noexcept {
		const auto account         = static_cast< std::uint32_t >( raw );
		const bool individual      = sdk::account_type( raw ) == sdk::k_EAccountTypeIndividual;
		const bool public_universe = sdk::universe( raw ) == sdk::k_EUniversePublic;

		return account && individual && public_universe ? sdk::player_steam_id( account ) : 0;
	}

	bool SteamUser::connect( const char* module ) noexcept {
		const Module steam_api{ module };
		connect( sdk::SteamUser.in( steam_api ), sdk::ISteamUser::GetSteamID.in( steam_api ) );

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

		// null until the game initialised Steam (SteamAPI_Init); asking again later is how the id shows up once it has.
		sdk::ISteamUser* const user = m_user( );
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
