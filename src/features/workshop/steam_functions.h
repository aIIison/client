#pragma once

#include "steam/steam_api.h"
#include "steam/steam_ugc.h"

#include <cstdint>

// the functions of Steam's library that the Workshop page works with.
namespace p2sr::workshop {
	// Steam's functions, as its library exports them. tests pass their own.
	struct steam_functions_t {
		// the interfaces: null without Steam.
		decltype( &sdk::SteamUGC )     m_ugc{ };
		decltype( &sdk::SteamUser )    m_user{ };
		decltype( &sdk::SteamFriends ) m_friends{ };

		// the player and the authors.
		decltype( &sdk::ISteamUser::BLoggedOn )                 m_logged_on{ };
		decltype( &sdk::ISteamUser::GetSteamID )                m_steam_id{ };
		decltype( &sdk::ISteamFriends::RequestUserInformation ) m_ask_name{ };
		decltype( &sdk::ISteamFriends::GetFriendPersonaName )   m_name{ };

		// asking for a page of a list.
		decltype( &sdk::ISteamUGC::CreateQueryUserUGCRequest )    m_query_player{ };
		decltype( &sdk::ISteamUGC::CreateQueryAllUGCRequestPage ) m_query_all{ };
		decltype( &sdk::ISteamUGC::CreateQueryUGCDetailsRequest ) m_query_items{ };
		decltype( &sdk::ISteamUGC::AddRequiredTag )               m_require_tag{ };
		decltype( &sdk::ISteamUGC::AddExcludedTag )               m_exclude_tag{ };
		decltype( &sdk::ISteamUGC::SetSearchText )                m_search{ };
		decltype( &sdk::ISteamUGC::SetRankedByTrendDays )         m_trend_days{ };
		decltype( &sdk::ISteamUGC::SetReturnLongDescription )     m_long_description{ };  // may be null
		decltype( &sdk::ISteamUGC::SendQueryUGCRequest )          m_send{ };

		// reading it.
		decltype( &sdk::ISteamUGC::GetQueryUGCResult )      m_read{ };
		decltype( &sdk::ISteamUGC::GetQueryUGCPreviewURL )  m_read_picture{ };
		decltype( &sdk::ISteamUGC::GetQueryUGCStatistic )   m_statistic{ };  // may be null
		decltype( &sdk::ISteamUGC::ReleaseQueryUGCRequest ) m_release{ };

		// the player's own account.
		decltype( &sdk::ISteamUGC::GetNumSubscribedItems ) m_subscribed_count{ };
		decltype( &sdk::ISteamUGC::GetSubscribedItems )    m_subscribed{ };
		decltype( &sdk::ISteamUGC::SubscribeItem )         m_subscribe{ };
		decltype( &sdk::ISteamUGC::UnsubscribeItem )       m_unsubscribe{ };
		decltype( &sdk::ISteamUGC::SetUserItemVote )       m_vote{ };
		decltype( &sdk::ISteamUGC::GetUserItemVote )       m_read_vote{ };

		// how the answers come.
		decltype( &sdk::SteamAPI_RegisterCallResult )   m_wait{ };
		decltype( &sdk::SteamAPI_UnregisterCallResult ) m_forget{ };
	};

	// null where Steam's library doesn't have one.
	steam_functions_t find_steam_functions( );

	// whether the ones are there that the page can't do without.
	bool found_all( const steam_functions_t& steam ) noexcept;

	// the question is over, and invalid from now on: Steam forgets what it had for it. nothing without one.
	void drop_query( const steam_functions_t& steam, std::uint64_t& query );

	// whether an answer about one item has it.
	bool found_item( const sdk::SteamUGCQueryCompleted_t* answer ) noexcept;
}
