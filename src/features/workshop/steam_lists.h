#pragma once

#include "local_maps.h"
#include "steam/steam_ugc.h"
#include "steam_call.h"
#include "workshop_maps.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// the Workshop page's lists, votes and subscriptions, asked of Steam. a question goes out, its answer comes in a later
// frame, and the page is told then. It asks only for the open page, and votes and subscribes only when called to. Game
// thread only.
namespace p2sr::workshop {
	class WorkshopScreen;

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
		decltype( &sdk::ISteamUGC::SendQueryUGCRequest )          m_send{ };

		// reading it.
		decltype( &sdk::ISteamUGC::GetQueryUGCResult )      m_read{ };
		decltype( &sdk::ISteamUGC::GetQueryUGCPreviewURL )  m_read_picture{ };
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

	class SteamLists {
	public:
		static constexpr std::int32_t page_size{ 50 };
		static constexpr std::int32_t max_pages{ 100 };  // a longer list is one to search

		// Popular ranks by how the maps did in this many days.
		static constexpr std::uint32_t trend_days{ 7 };

		// after this long no answer comes any more.
		static constexpr float answer_seconds{ 20.0f };

		// an author's name is looked for this often, and this many times.
		static constexpr float        name_seconds{ 0.5f };
		static constexpr std::int32_t name_tries{ 20 };

		SteamLists( ) = default;
		~SteamLists( );
		SteamLists( const SteamLists& )            = delete;
		SteamLists& operator=( const SteamLists& ) = delete;

		// the page hears the answers, and the maps on this PC their names. false when a function is missing: then Steam
		// counts as out of reach.
		bool install( WorkshopScreen& page, LocalMaps& here, const steam_functions_t& functions );

		// -- what the page asks (page_sources_t) --

		// null while Steam can be asked.
		const char* missing( ) const;

		// false for a list that isn't Steam's, or when Steam doesn't take the question.
		bool ask( const request_t& request );

		// by what Steam has on this PC. no question goes out.
		bool subscribed( std::uint64_t item );

		// false while an earlier press waits for its answer.
		bool subscribe( std::uint64_t item, bool subscribe );
		bool vote( std::uint64_t item, vote_t vote );
		void read_vote( std::uint64_t item );

		void tick( float seconds );

		// nothing is waited for any more. a vote or a subscription on its way still happens.
		void stop( );

	private:
		using list_answer_t      = sdk::SteamUGCQueryCompleted_t;
		using subscribe_answer_t = sdk::RemoteStorageSubscribePublishedFileResult_t;
		using remove_answer_t    = sdk::RemoteStorageUnsubscribePublishedFileResult_t;
		using vote_answer_t      = sdk::SetUserItemVoteResult_t;
		using own_vote_answer_t  = sdk::GetUserItemVoteResult_t;

		// an author whose name Steam doesn't have yet.
		struct author_t {
			std::uint64_t m_id;
			std::int32_t  m_tries;
		};

		// a list.
		std::uint64_t make_query( const request_t& request ) const;
		void          drop_query( );
		void          read_subscriptions( );
		void          watch_query( float seconds );
		void          answer_page( );
		void          fail_page( std::string problem );
		void          read_page( std::vector< map_t >& maps );
		map_t         read_map( std::uint64_t query, std::uint32_t index );
		std::string   author_name( std::uint64_t author ) const;
		void          await_author( std::uint64_t author );
		void          watch_names( float seconds );

		// the names of the maps on this PC.
		void name_local_maps( float seconds );
		void await_local_authors( );
		void ask_names( );
		void read_names( );
		void drop_names( bool again );

		// the player's presses.
		bool pressing( ) const noexcept;
		void watch_press( float seconds );
		void finish_subscription( std::int32_t result, std::uint64_t item, bool subscribed );

		// Steam's answers. it is in the middle of its own list then, so a page is only noted.
		void on_list( const list_answer_t* answer );
		void on_names( const list_answer_t* answer );
		void on_subscribed( const subscribe_answer_t* answer );
		void on_unsubscribed( const remove_answer_t* answer );
		void on_voted( const vote_answer_t* answer );
		void on_own_vote( const own_vote_answer_t* answer );

		steam_functions_t m_steam{ };
		WorkshopScreen*   m_page{ };  // null while a function is missing
		LocalMaps*        m_here{ };

		// the question for a page that is open, and how it was answered.
		std::uint64_t              m_query{ sdk::no_ugc_handle };
		std::uint32_t              m_number{ };
		std::int32_t               m_page_number{ };
		float                      m_waited{ };
		bool                       m_answered{ };
		std::int32_t               m_result{ };  // 0: the call broke
		std::uint32_t              m_count{ };
		std::uint32_t              m_total{ };
		SteamCall< list_answer_t > m_list_call;

		// one item is nearly 10 KB, so it stays off the stack.
		std::unique_ptr< sdk::SteamUGCDetails_t > m_details;

		// the names of maps on this PC: the items asked about, and whether there may be more to ask for.
		std::uint64_t                m_names_query{ sdk::no_ugc_handle };
		std::vector< std::uint64_t > m_names_items;
		float                        m_names_waited{ };
		bool                         m_names_answered{ };
		std::uint32_t                m_names_count{ };
		std::uint32_t                m_names_revision{ };  // LocalMaps' when they were last looked through
		bool                         m_names_due{ };
		bool                         m_names_failed{ };  // not again until the page is opened again
		SteamCall< list_answer_t >   m_names_call;

		std::vector< std::uint64_t > m_subscriptions;  // sorted
		bool                         m_subscriptions_read{ };
		std::vector< author_t >      m_authors;
		float                        m_name_rest{ };

		// the player's press; one at a time.
		float                           m_press_waited{ };
		SteamCall< subscribe_answer_t > m_subscribe_call;
		SteamCall< remove_answer_t >    m_unsubscribe_call;
		SteamCall< vote_answer_t >      m_vote_call;
		SteamCall< own_vote_answer_t >  m_own_vote_call;
	};
}
