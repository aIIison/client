#include "steam_lists.h"

#include "callback.h"
#include "client.h"
#include "local_maps.h"
#include "map_download.h"
#include "workshop_screen.h"

#include <algorithm>
#include <utility>

// the Workshop page's questions to Steam, and what becomes of the answers.
namespace p2sr::workshop {
	namespace {
		constexpr const char* single_player_tag{ "Singleplayer" };
		constexpr const char* coop_tag{ "Cooperative" };

		// Steam's results that mean its servers weren't reached: no connection, a timeout, not logged on, busy.
		bool unreachable( std::int32_t result ) noexcept {
			return result == sdk::k_EResultNone || result == sdk::k_EResultNoConnection ||
			       result == sdk::k_EResultTimeout || result == sdk::k_EResultServiceUnavailable ||
			       result == sdk::k_EResultNotLoggedOn || result == sdk::k_EResultConnectFailed;
		}

		// whether the tags, "Singleplayer,Puzzle", hold this one.
		bool tagged( const char* tags, const char* tag ) {
			const std::string all = std::string( "," ) + tags + ",";

			return all.find( std::string( "," ) + tag + "," ) != std::string::npos;
		}

		// a map that can be downloaded. not a collection, and nothing taken down.
		bool playable( const sdk::SteamUGCDetails_t& item ) {
			const bool there = item.m_eResult == sdk::k_EResultOK && !item.m_bBanned;
			const bool map   = item.m_eFileType == sdk::k_EWorkshopFileTypeCommunity &&
			                 item.m_nConsumerAppID == sdk::portal2_app;
			const bool has_file = item.m_hFile != 0 && item.m_hFile != sdk::k_UGCHandleInvalid;

			return there && map && has_file;
		}
	}

	// -- installing --

	SteamLists::SteamLists( ) : SelfAdding{ "workshop_lists", stage_t::menus } {
		after< LocalMaps >( );
		after< MapDownload >( );
	}

	// without them the page still shows the maps on this PC, and says that Steam can't be reached.
	void SteamLists::first_frame( ) {
		if( get< WorkshopScreen >( ).installed( ) )
			client( ).require( connect( find_steam_functions( ) ),
			                   "the Workshop page has no lists: Steam's library lacks a function" );
	}

	void SteamLists::remove( ) {
		stop( );
	}

	bool SteamLists::connect( const steam_functions_t& functions ) {
		stop( );
		m_connected = found_all( functions );

		if( !m_connected )
			return false;

		m_steam   = functions;
		m_details = std::make_unique< sdk::SteamUGCDetails_t >( );
		m_names.install( get< WorkshopScreen >( ), get< LocalMaps >( ), functions );

		m_list_call.connect( m_steam.m_wait, m_steam.m_forget );
		m_names_call.connect( m_steam.m_wait, m_steam.m_forget );
		m_subscribe_call.connect( m_steam.m_wait, m_steam.m_forget );
		m_unsubscribe_call.connect( m_steam.m_wait, m_steam.m_forget );
		m_vote_call.connect( m_steam.m_wait, m_steam.m_forget );
		m_own_vote_call.connect( m_steam.m_wait, m_steam.m_forget );

		return true;
	}

	const char* SteamLists::missing( ) const {
		const bool there = m_connected && m_steam.m_ugc( ) && m_steam.m_friends( ) && m_steam.m_user( );

		return there && m_steam.m_logged_on( m_steam.m_user( ) ) ? nullptr : "Steam can't be reached.";
	}

	void SteamLists::stop( ) {
		drop_query( );
		drop_names( true );
		m_names.stop( );

		// the next opening looks at everything anew.
		m_names_revision     = 0;
		m_names_failed       = false;
		m_subscriptions_read = false;

		m_subscribe_call.cancel( );
		m_unsubscribe_call.cancel( );
		m_vote_call.cancel( );
		m_own_vote_call.cancel( );
	}

	void SteamLists::tick( float seconds ) {
		if( !m_connected )
			return;

		watch_query( seconds );
		m_names.tick( seconds );
		name_local_maps( seconds );
		watch_press( seconds );
	}

	// -- asking for a page of a list --

	bool SteamLists::ask( const request_t& request ) {
		drop_query( );

		if( request.m_list == list_t::on_this_pc || missing( ) )
			return false;

		// what the player is subscribed to, as each list starts.
		if( request.m_page == 1 )
			read_subscriptions( );

		m_query       = make_query( request );
		m_number      = request.m_number;
		m_page_number = request.m_page;
		m_waited      = 0.0f;
		m_answered    = false;

		if( m_query == sdk::k_UGCQueryHandleInvalid )
			return false;

		const std::uint64_t call = m_steam.m_send( m_steam.m_ugc( ), m_query );
		const bool          sent = m_list_call.wait( call, member_callback< &SteamLists::on_list >, this );

		if( !sent )
			drop_query( );

		return sent;
	}

	std::uint64_t SteamLists::make_query( const request_t& request ) const {
		sdk::ISteamUGC* const ugc  = m_steam.m_ugc( );
		const auto            page = static_cast< std::uint32_t >( request.m_page );

		// the player's own subscriptions; the lower half of a SteamID is the account.
		if( request.m_list == list_t::subscribed ) {
			const auto account = static_cast< std::uint32_t >( m_steam.m_steam_id( m_steam.m_user( ) ) );

			return m_steam.m_query_player( ugc, account, sdk::k_EUserUGCList_Subscribed, sdk::k_EUGCMatchingUGCType_Items_ReadyToUse,
			                               sdk::k_EUserUGCListSortOrder_SubscriptionDateDesc, 0, sdk::portal2_app, page );
		}

		// everyone's maps: a search ranks them by how well they fit.
		const bool   searching = request.m_search[ 0 ] != '\0';
		std::int32_t order     = sdk::k_EUGCQuery_RankedByPublicationDate;

		if( searching )
			order = sdk::k_EUGCQuery_RankedByTextSearch;
		else if( request.m_list == list_t::popular )
			order = sdk::k_EUGCQuery_RankedByTrend;

		const std::uint64_t query = m_steam.m_query_all( ugc, order, sdk::k_EUGCMatchingUGCType_Items_ReadyToUse, 0,
		                                                 sdk::portal2_app, page );

		if( query == sdk::k_UGCQueryHandleInvalid )
			return query;

		// only for one player, or only for two.
		if( request.m_players == players_t::one ) {
			m_steam.m_require_tag( ugc, query, single_player_tag );
			m_steam.m_exclude_tag( ugc, query, coop_tag );
		}

		if( request.m_players == players_t::two )
			m_steam.m_require_tag( ugc, query, coop_tag );

		if( searching )
			m_steam.m_search( ugc, query, request.m_search );
		else if( request.m_list == list_t::popular )
			m_steam.m_trend_days( ugc, query, trend_days );

		return query;
	}

	// the question is over: its answer isn't wanted any more.
	void SteamLists::drop_query( ) {
		m_list_call.cancel( );
		workshop::drop_query( m_steam, m_query );
	}

	void SteamLists::read_subscriptions( ) {
		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		m_subscriptions.resize( m_steam.m_subscribed_count( ugc ) );

		const auto          most  = static_cast< std::uint32_t >( m_subscriptions.size( ) );
		const std::uint32_t count = m_steam.m_subscribed( ugc, m_subscriptions.data( ), most );

		m_subscriptions_read = true;
		m_subscriptions.resize( std::min( count, most ) );
		std::sort( m_subscriptions.begin( ), m_subscriptions.end( ) );
	}

	// -- its answer --

	void SteamLists::on_list( const list_answer_t* answer ) {
		m_answered = true;
		m_result   = answer ? answer->m_eResult : sdk::k_EResultNone;
		m_count    = answer ? answer->m_unNumResultsReturned : 0;
		m_total    = answer ? answer->m_unTotalMatchingResults : 0;
	}

	void SteamLists::watch_query( float seconds ) {
		if( m_query == sdk::k_UGCQueryHandleInvalid )
			return;

		if( m_answered ) {
			answer_page( );
			return;
		}

		m_waited += seconds;

		if( m_waited >= answer_seconds )
			fail_page( "Steam didn't answer." );
	}

	void SteamLists::answer_page( ) {
		if( unreachable( m_result ) ) {
			fail_page( "Steam can't be reached." );
			return;
		}

		if( m_result == sdk::k_EResultRateLimitExceeded ) {
			fail_page( "Steam got too many questions. Try again in a minute." );
			return;
		}

		if( m_result != sdk::k_EResultOK ) {
			fail_page( "Steam didn't give the list (error " + std::to_string( m_result ) + ")." );
			return;
		}

		answer_t answer;
		answer.m_number = m_number;
		read_page( answer.m_maps );

		const auto asked = static_cast< std::uint32_t >( m_page_number * page_size );
		answer.m_more    = m_count > 0 && asked < m_total && m_page_number < max_pages;

		drop_query( );
		get< WorkshopScreen >( ).show_answer( std::move( answer ) );
	}

	void SteamLists::fail_page( std::string problem ) {
		drop_query( );

		answer_t answer;
		answer.m_number  = m_number;
		answer.m_problem = std::move( problem );
		get< WorkshopScreen >( ).show_answer( std::move( answer ) );
	}

	void SteamLists::read_page( std::vector< map_t >& maps ) {
		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		if( !ugc )
			return;

		LocalMaps& here = get< LocalMaps >( );

		for( std::uint32_t index = 0; index < m_count; ++index ) {
			if( !m_steam.m_read( ugc, m_query, index, m_details.get( ) ) || !playable( *m_details ) )
				continue;

			map_t map        = read_map( m_query, index );
			map.m_subscribed = std::binary_search( m_subscriptions.begin( ), m_subscriptions.end( ), map.m_item );

			here.learn( map );
			maps.push_back( std::move( map ) );
		}

		m_names.await_first( maps );
	}

	// the item read last, as a row.
	map_t SteamLists::read_map( std::uint64_t query, std::uint32_t index ) {
		char picture[ 512 ]{ };
		m_steam.m_read_picture( m_steam.m_ugc( ), query, index, picture, sizeof( picture ) );

		map_t map;
		map.m_id        = m_details->m_hFile;
		map.m_item      = m_details->m_nPublishedFileId;
		map.m_author_id = m_details->m_ulSteamIDOwner;
		map.m_name      = m_details->m_rgchTitle;
		map.m_author    = m_names.name( map.m_author_id );
		map.m_picture   = picture;
		map.m_size      = m_details->m_nFileSize;
		map.m_coop      = tagged( m_details->m_rgchTags, coop_tag );

		if( query == m_names_query && map.m_author.empty( ) )
			m_names.await( map.m_author_id );

		return map;
	}

	// -- the names of the maps on this PC --

	void SteamLists::name_local_maps( float seconds ) {
		// a question that is out.
		if( m_names_query != sdk::k_UGCQueryHandleInvalid ) {
			m_names_waited += seconds;

			if( m_names_answered )
				read_names( );
			else if( m_names_waited >= answer_seconds )
				drop_names( true );

			return;
		}

		// looked through only when the maps changed, or some were left over.
		const std::uint32_t revision = get< LocalMaps >( ).revision( );
		const bool          changed  = m_names_revision != revision;

		if( m_names_failed || ( !changed && !m_names_due ) || missing( ) )
			return;

		m_names_revision = revision;
		m_names_due      = false;

		if( changed )
			await_local_authors( );

		ask_names( );
	}

	// maps that were named before their author's name came.
	void SteamLists::await_local_authors( ) {
		for( const workshop_map_t& map : get< LocalMaps >( ).maps( ) ) {
			if( map.m_author.empty( ) )
				m_names.await( map.m_author_id );
		}
	}

	void SteamLists::ask_names( ) {
		m_names_items = get< LocalMaps >( ).take_unnamed( page_size );
		if( m_names_items.empty( ) )
			return;

		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		m_names_query             = m_steam.m_query_items( ugc, m_names_items.data( ), static_cast< std::uint32_t >( m_names_items.size( ) ) );
		m_names_waited            = 0.0f;
		m_names_answered          = false;

		const bool made = m_names_query != sdk::k_UGCQueryHandleInvalid;

		if( !made || !m_names_call.wait( m_steam.m_send( ugc, m_names_query ), member_callback< &SteamLists::on_names >, this ) )
			drop_names( true );
	}

	void SteamLists::on_names( const list_answer_t* answer ) {
		const bool good = answer && answer->m_eResult == sdk::k_EResultOK;

		m_names_answered = true;
		m_names_failed   = !good;
		m_names_count    = good ? answer->m_unNumResultsReturned : 0;
	}

	void SteamLists::read_names( ) {
		sdk::ISteamUGC* const ugc  = m_steam.m_ugc( );
		LocalMaps&            here = get< LocalMaps >( );

		for( std::uint32_t index = 0; ugc && index < m_names_count; ++index ) {
			const bool read = m_steam.m_read( ugc, m_names_query, index, m_details.get( ) );

			if( read && m_details->m_eResult == sdk::k_EResultOK )
				here.learn( read_map( m_names_query, index ) );
		}

		// a map Steam has nothing of any more isn't asked for again.
		drop_names( m_names_failed );
		m_names_due = true;
	}

	// again: its maps are asked for once more, but not before the page is opened again.
	void SteamLists::drop_names( bool again ) {
		m_names_call.cancel( );

		if( again && !m_names_items.empty( ) ) {
			get< LocalMaps >( ).give_back( m_names_items );
			m_names_failed = true;
		}

		m_names_items.clear( );
		workshop::drop_query( m_steam, m_names_query );
	}

	// -- the player's own account --

	bool SteamLists::subscribed( std::uint64_t item ) {
		if( missing( ) )
			return false;

		if( !m_subscriptions_read )
			read_subscriptions( );

		return std::binary_search( m_subscriptions.begin( ), m_subscriptions.end( ), item );
	}

	bool SteamLists::pressing( ) const noexcept {
		return m_subscribe_call.waiting( ) || m_unsubscribe_call.waiting( ) || m_vote_call.waiting( );
	}

	bool SteamLists::subscribe( std::uint64_t item, bool subscribe ) {
		if( pressing( ) || missing( ) )
			return false;

		sdk::ISteamUGC* const ugc = m_steam.m_ugc( );
		m_press_waited            = 0.0f;

		if( subscribe )
			return m_subscribe_call.wait( m_steam.m_subscribe( ugc, item ), member_callback< &SteamLists::on_subscribed >,
			                              this );

		return m_unsubscribe_call.wait( m_steam.m_unsubscribe( ugc, item ),
		                                member_callback< &SteamLists::on_unsubscribed >, this );
	}

	bool SteamLists::vote( std::uint64_t item, vote_t vote ) {
		if( pressing( ) || missing( ) || vote == vote_t::none )
			return false;

		// the vote from before doesn't matter any more.
		m_own_vote_call.cancel( );
		m_press_waited = 0.0f;

		const std::uint64_t call = m_steam.m_vote( m_steam.m_ugc( ), item, vote == vote_t::up );

		return m_vote_call.wait( call, member_callback< &SteamLists::on_voted >, this );
	}

	// a vote on its way tells more than the one from before.
	void SteamLists::read_vote( std::uint64_t item ) {
		if( m_vote_call.waiting( ) || missing( ) )
			return;

		const std::uint64_t call = m_steam.m_read_vote( m_steam.m_ugc( ), item );
		m_own_vote_call.wait( call, member_callback< &SteamLists::on_own_vote >, this );
	}

	void SteamLists::watch_press( float seconds ) {
		if( !pressing( ) )
			return;

		m_press_waited += seconds;
		if( m_press_waited < answer_seconds )
			return;

		m_subscribe_call.cancel( );
		m_unsubscribe_call.cancel( );
		m_vote_call.cancel( );
		get< WorkshopScreen >( ).warn( "Steam didn't answer" );
	}

	void SteamLists::on_subscribed( const subscribe_answer_t* answer ) {
		finish_subscription( answer ? answer->m_eResult : sdk::k_EResultNone, answer ? answer->m_nPublishedFileId : 0, true );
	}

	void SteamLists::on_unsubscribed( const remove_answer_t* answer ) {
		finish_subscription( answer ? answer->m_eResult : sdk::k_EResultNone, answer ? answer->m_nPublishedFileId : 0, false );
	}

	void SteamLists::finish_subscription( std::int32_t result, std::uint64_t item, bool subscribed ) {
		if( result != sdk::k_EResultOK ) {
			get< WorkshopScreen >( ).warn( "Steam didn't change your subscription" );
			return;
		}

		// for the pages of the list that are still to come.
		const auto place = std::lower_bound( m_subscriptions.begin( ), m_subscriptions.end( ), item );
		const bool known = place != m_subscriptions.end( ) && *place == item;

		if( subscribed && !known )
			m_subscriptions.insert( place, item );
		else if( !subscribed && known )
			m_subscriptions.erase( place );

		get< WorkshopScreen >( ).set_subscribed( item, subscribed );
	}

	void SteamLists::on_voted( const vote_answer_t* answer ) {
		if( answer && answer->m_eResult == sdk::k_EResultOK )
			get< WorkshopScreen >( ).set_vote( answer->m_nPublishedFileId, answer->m_bVoteUp ? vote_t::up : vote_t::down );
		else
			get< WorkshopScreen >( ).warn( "Steam didn't take your vote" );
	}

	// without a vote, or when Steam doesn't say, both thumbs stay off.
	void SteamLists::on_own_vote( const own_vote_answer_t* answer ) {
		if( !answer || answer->m_eResult != sdk::k_EResultOK )
			return;

		if( answer->m_bVotedUp )
			get< WorkshopScreen >( ).set_vote( answer->m_nPublishedFileId, vote_t::up );
		else if( answer->m_bVotedDown )
			get< WorkshopScreen >( ).set_vote( answer->m_nPublishedFileId, vote_t::down );
	}
}
