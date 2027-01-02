#pragma once

#include "steam/steam_ugc.h"
#include "text.h"
#include "workshop/map_download.h"
#include "workshop/steam_lists.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

// Steam's library as far as the Workshop uses it: what is asked about maps, and the download of one.
namespace p2sr::tests {
	// an interface only has to be there.
	template < typename interface_t >
	interface_t* fake_interface( ) {
		static int place;

		return reinterpret_cast< interface_t* >( &place );
	}

	// -- the questions about maps --

	// it writes down each question, and answers when told to.
	struct fake_steam_t {
		bool m_logged_on{ true };
		bool m_takes_calls{ true };
		bool m_friends_available{ true };

		std::string                                                    m_log;
		std::vector< sdk::SteamUGCDetails_t >                          m_items;
		std::vector< std::uint64_t >                                   m_subscribed;
		std::vector< std::pair< sdk::CCallbackBase*, std::uint64_t > > m_waiting;
		std::string                                                    m_author;    // empty: not known yet
		std::map< std::uint64_t, std::string >                         m_pictures;  // their addresses, by the map's page

		int           m_lists_asked{ };  // pages of a list
		std::uint32_t m_page{ };         // the last one's number
		std::uint64_t m_queries{ };
		int           m_open_queries{ };
		std::uint64_t m_calls{ };

		bool note( const std::string& what ) {
			m_log += what + ";";

			return true;
		}

		std::uint64_t call( const std::string& what ) {
			note( what );

			return m_takes_calls ? ++m_calls : 0;
		}

		std::uint64_t query( const std::string& what ) {
			note( what );
			++m_open_queries;

			return ++m_queries;
		}

		std::uint64_t list_query( const std::string& what, std::uint32_t app, std::uint32_t page ) {
			++m_lists_asked;
			m_page = page;

			return query( what + " app " + std::to_string( app ) + " page " + std::to_string( page ) );
		}

		// to what was asked last. like Steam's own, it takes the entry off once its Run is over.
		template < typename answer_t >
		bool answer( answer_t answer, bool broken = false ) {
			for( std::size_t index = m_waiting.size( ); index > 0; --index ) {
				const auto [ callback, call ] = m_waiting[ index - 1 ];

				if( callback->m_iCallback != answer_t::k_iCallback )
					continue;

				callback->Run( &answer, broken, call );
				forget( callback, call );
				return true;
			}

			return false;
		}

		void forget( sdk::CCallbackBase* callback, std::uint64_t call ) {
			m_waiting.erase( std::remove( m_waiting.begin( ), m_waiting.end( ), std::make_pair( callback, call ) ),
			                 m_waiting.end( ) );
		}

		// a page of the items there are, of total ones.
		bool answer_list( std::uint32_t total, std::int32_t result = sdk::k_EResultOK ) {
			sdk::SteamUGCQueryCompleted_t list{ };
			list.m_eResult                = result;
			list.m_unNumResultsReturned   = static_cast< std::uint32_t >( m_items.size( ) );
			list.m_unTotalMatchingResults = total;

			return answer( list );
		}

		// what was asked since the last look.
		std::string log( ) {
			return std::exchange( m_log, { } );
		}
	};

	inline fake_steam_t g_steam;

	// what Steam is asked for a map's description and numbers.
	inline std::string details_of( std::uint64_t item ) {
		return "items " + std::to_string( item ) + ";whole description;send;";
	}

	inline std::uint64_t query_player( sdk::ISteamUGC*, std::uint32_t account, std::int32_t list, std::int32_t,
	                                   std::int32_t, std::uint32_t, std::uint32_t app, std::uint32_t page ) {
		return g_steam.list_query( "player " + std::to_string( account ) + " list " + std::to_string( list ), app, page );
	}

	inline std::uint64_t query_all( sdk::ISteamUGC*, std::int32_t order, std::int32_t, std::uint32_t, std::uint32_t app,
	                                std::uint32_t page ) {
		return g_steam.list_query( "all by " + std::to_string( order ), app, page );
	}

	inline std::uint64_t query_items( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t count ) {
		std::string what = "items";

		for( std::uint32_t index = 0; index < count; ++index )
			what += " " + std::to_string( items[ index ] );

		return g_steam.query( what );
	}

	inline bool read_item( sdk::ISteamUGC*, std::uint64_t, std::uint32_t index, sdk::SteamUGCDetails_t* details ) {
		if( index >= g_steam.m_items.size( ) )
			return false;

		*details = g_steam.m_items[ index ];

		return true;
	}

	inline bool read_item_picture( sdk::ISteamUGC*, std::uint64_t, std::uint32_t index, char* address, std::uint32_t size ) {
		if( index >= g_steam.m_items.size( ) )
			return false;

		const auto picture = g_steam.m_pictures.find( g_steam.m_items[ index ].m_nPublishedFileId );
		if( picture == g_steam.m_pictures.end( ) )
			return false;

		copy_text( address, size, picture->second );
		return true;
	}

	inline std::uint32_t read_subscribed( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t most ) {
		std::copy_n( g_steam.m_subscribed.begin( ), most, items );

		return most;
	}

	inline bool read_statistic( sdk::ISteamUGC*, std::uint64_t, std::uint32_t, std::int32_t statistic, std::uint64_t* value ) {
		*value = 4200;

		return statistic == sdk::k_EItemStatistic_NumSubscriptions;
	}

	inline workshop::steam_functions_t fake_steam_functions( ) {
		workshop::steam_functions_t steam;

		// the interfaces, the player and the authors.
		steam.m_ugc       = &fake_interface< sdk::ISteamUGC >;
		steam.m_user      = &fake_interface< sdk::ISteamUser >;
		steam.m_friends   = []( ) { return g_steam.m_friends_available ? fake_interface< sdk::ISteamFriends >( ) : nullptr; };
		steam.m_logged_on = []( sdk::ISteamUser* ) { return g_steam.m_logged_on; };
		steam.m_steam_id  = []( sdk::ISteamUser* ) -> std::uint64_t { return 0x0110000100000007; };
		steam.m_name      = []( sdk::ISteamFriends*, std::uint64_t ) { return g_steam.m_author.c_str( ); };
		steam.m_ask_name  = []( sdk::ISteamFriends*, std::uint64_t author, bool ) { return g_steam.note( "name " + std::to_string( author ) ); };

		// the lists.
		steam.m_query_player     = &query_player;
		steam.m_query_all        = &query_all;
		steam.m_query_items      = &query_items;
		steam.m_read             = &read_item;
		steam.m_read_picture     = &read_item_picture;
		steam.m_require_tag      = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "with " ) + tag ); };
		steam.m_exclude_tag      = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "without " ) + tag ); };
		steam.m_search           = []( sdk::ISteamUGC*, std::uint64_t, const char* text ) { return g_steam.note( std::string( "text " ) + text ); };
		steam.m_trend_days       = []( sdk::ISteamUGC*, std::uint64_t, std::uint32_t days ) { return g_steam.note( "days " + std::to_string( days ) ); };
		steam.m_send             = []( sdk::ISteamUGC*, std::uint64_t ) { return g_steam.call( "send" ); };
		steam.m_statistic        = &read_statistic;
		steam.m_long_description = []( sdk::ISteamUGC*, std::uint64_t, bool whole ) {
			return g_steam.note( whole ? "whole description" : "short description" );
		};
		steam.m_release = []( sdk::ISteamUGC*, std::uint64_t ) { return --g_steam.m_open_queries >= 0; };

		// the player's own account.
		steam.m_subscribed_count = []( sdk::ISteamUGC* ) { return static_cast< std::uint32_t >( g_steam.m_subscribed.size( ) ); };
		steam.m_subscribed       = &read_subscribed;
		steam.m_subscribe        = []( sdk::ISteamUGC*, std::uint64_t item ) { return g_steam.call( "subscribe " + std::to_string( item ) ); };
		steam.m_unsubscribe      = []( sdk::ISteamUGC*, std::uint64_t item ) { return g_steam.call( "unsubscribe " + std::to_string( item ) ); };
		steam.m_vote             = []( sdk::ISteamUGC*, std::uint64_t item, bool up ) { return g_steam.call( ( up ? "up " : "down " ) + std::to_string( item ) ); };
		steam.m_read_vote        = []( sdk::ISteamUGC*, std::uint64_t item ) { return g_steam.call( "own vote " + std::to_string( item ) ); };

		// how the answers come.
		steam.m_wait   = []( sdk::CCallbackBase* callback, std::uint64_t call ) { g_steam.m_waiting.emplace_back( callback, call ); };
		steam.m_forget = []( sdk::CCallbackBase* callback, std::uint64_t call ) { g_steam.forget( callback, call ); };

		return steam;
	}

	// -- the download of a map --

	// a map's file that is long enough for a download, in the engine's version or another one.
	inline std::string map_bytes( std::size_t size, char version = 21 ) {
		std::string bytes( size, 'x' );
		bytes.replace( 0, 8, std::string{ "VBSP" } + version + std::string( 3, '\0' ) );

		return bytes;
	}

	struct fake_storage_t {
		using answer_t = sdk::RemoteStorageDownloadUGCResult_t;

		sdk::CCallbackBase* m_waiting{ };
		std::uint64_t       m_call{ };
		std::string         m_place;
		std::string         m_log;
		std::int32_t        m_received{ };
		std::int32_t        m_total{ };
		bool                m_there{ true };

		// like Steam's own, it takes the entry off once its Run is over.
		void answer( std::int32_t result, std::int32_t size = 0, const char* name = "" ) {
			answer_t answer{ };
			answer.m_eResult      = result;
			answer.m_nSizeInBytes = size;
			copy_text( answer.m_pchFileName, name );

			if( m_waiting )
				m_waiting->Run( &answer, false, m_call );

			m_waiting = nullptr;
		}
	};

	inline fake_storage_t g_storage;

	inline sdk::ISteamRemoteStorage* find_storage( ) {
		return g_storage.m_there ? fake_interface< sdk::ISteamRemoteStorage >( ) : nullptr;
	}

	inline std::uint64_t fetch_map( sdk::ISteamRemoteStorage*, std::uint64_t, std::uint32_t ) {
		g_storage.m_log += "fetch;";

		return ++g_storage.m_call;
	}

	inline bool read_progress( sdk::ISteamRemoteStorage*, std::uint64_t, std::int32_t* received, std::int32_t* total ) {
		*received = g_storage.m_received;
		*total    = g_storage.m_total;

		return g_storage.m_total != 0;
	}

	inline std::uint64_t write_map( sdk::ISteamRemoteStorage*, std::uint64_t, const char* place, std::uint32_t ) {
		g_storage.m_log += "write;";
		g_storage.m_place = place;

		return ++g_storage.m_call;
	}

	inline std::int32_t read_map( sdk::ISteamRemoteStorage*, std::uint64_t, void*, std::int32_t size, std::uint32_t,
	                              std::int32_t action ) {
		g_storage.m_log += size == 0 && action == sdk::k_EUGCRead_Close ? "close;" : "read;";

		return 0;
	}

	inline workshop::download_functions_t fake_download_functions( ) {
		workshop::download_functions_t steam;
		steam.m_storage  = &find_storage;
		steam.m_fetch    = &fetch_map;
		steam.m_progress = &read_progress;
		steam.m_write    = &write_map;
		steam.m_read     = &read_map;
		steam.m_add      = []( sdk::CCallbackBase* callback, std::uint64_t ) { g_storage.m_waiting = callback; };
		steam.m_remove   = []( sdk::CCallbackBase*, std::uint64_t ) { g_storage.m_waiting = nullptr; };

		return steam;
	}
}
