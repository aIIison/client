#include "steam_functions.h"

#include <cstdint>
#include <utility>

namespace p2sr::workshop {
	steam_functions_t find_steam_functions( ) {
		steam_functions_t steam;

		// the interfaces.
		steam.m_ugc     = &sdk::SteamUGC;
		steam.m_user    = &sdk::SteamUser;
		steam.m_friends = &sdk::SteamFriends;

		// the player and the authors.
		steam.m_logged_on = &sdk::ISteamUser::BLoggedOn;
		steam.m_steam_id  = &sdk::ISteamUser::GetSteamID;
		steam.m_ask_name  = &sdk::ISteamFriends::RequestUserInformation;
		steam.m_name      = &sdk::ISteamFriends::GetFriendPersonaName;

		// the lists.
		steam.m_query_player     = &sdk::ISteamUGC::CreateQueryUserUGCRequest;
		steam.m_query_all        = &sdk::ISteamUGC::CreateQueryAllUGCRequestPage;
		steam.m_query_items      = &sdk::ISteamUGC::CreateQueryUGCDetailsRequest;
		steam.m_require_tag      = &sdk::ISteamUGC::AddRequiredTag;
		steam.m_exclude_tag      = &sdk::ISteamUGC::AddExcludedTag;
		steam.m_search           = &sdk::ISteamUGC::SetSearchText;
		steam.m_trend_days       = &sdk::ISteamUGC::SetRankedByTrendDays;
		steam.m_long_description = &sdk::ISteamUGC::SetReturnLongDescription;
		steam.m_send             = &sdk::ISteamUGC::SendQueryUGCRequest;
		steam.m_read             = &sdk::ISteamUGC::GetQueryUGCResult;
		steam.m_read_picture     = &sdk::ISteamUGC::GetQueryUGCPreviewURL;
		steam.m_statistic        = &sdk::ISteamUGC::GetQueryUGCStatistic;
		steam.m_release          = &sdk::ISteamUGC::ReleaseQueryUGCRequest;

		// the player's own account.
		steam.m_subscribed_count = &sdk::ISteamUGC::GetNumSubscribedItems;
		steam.m_subscribed       = &sdk::ISteamUGC::GetSubscribedItems;
		steam.m_subscribe        = &sdk::ISteamUGC::SubscribeItem;
		steam.m_unsubscribe      = &sdk::ISteamUGC::UnsubscribeItem;
		steam.m_vote             = &sdk::ISteamUGC::SetUserItemVote;
		steam.m_read_vote        = &sdk::ISteamUGC::GetUserItemVote;

		// how the answers come.
		steam.m_wait   = &sdk::SteamAPI_RegisterCallResult;
		steam.m_forget = &sdk::SteamAPI_UnregisterCallResult;

		return steam;
	}

	bool found_all( const steam_functions_t& steam ) noexcept {
		const bool interfaces = steam.m_ugc && steam.m_user && steam.m_friends;
		const bool people     = steam.m_logged_on && steam.m_steam_id && steam.m_ask_name && steam.m_name;
		const bool queries    = steam.m_query_player && steam.m_query_all && steam.m_query_items && steam.m_require_tag &&
		                     steam.m_exclude_tag && steam.m_search && steam.m_trend_days && steam.m_send;
		const bool reading = steam.m_read && steam.m_read_picture && steam.m_release;
		const bool account = steam.m_subscribed_count && steam.m_subscribed && steam.m_subscribe &&
		                     steam.m_unsubscribe && steam.m_vote && steam.m_read_vote;

		return interfaces && people && queries && reading && account && steam.m_wait && steam.m_forget;
	}

	void drop_query( const steam_functions_t& steam, std::uint64_t& query ) {
		const std::uint64_t over = std::exchange( query, sdk::k_UGCQueryHandleInvalid );
		if( over == sdk::k_UGCQueryHandleInvalid )
			return;

		if( sdk::ISteamUGC* const ugc = steam.m_ugc( ) )
			steam.m_release( ugc, over );
	}

	bool found_item( const sdk::SteamUGCQueryCompleted_t* answer ) noexcept {
		return answer && answer->m_eResult == sdk::k_EResultOK && answer->m_unNumResultsReturned == 1;
	}
}
