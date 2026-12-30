#include "tests.h"

#include "callback.h"
#include "events.h"
#include "game_state.h"
#include "screen_input.h"
#include "test_support.h"
#include "text.h"
#include "ui.h"
#include "workshop/steam_details.h"
#include "workshop/steam_lists.h"
#include "workshop/workshop_screen.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// what the Workshop page asks of Steam, and what it makes of the answers, over a stand-in for Steam's library.
namespace p2sr::tests {
	namespace {
		using namespace workshop;

		// Steam's library, as far as the page uses it. it writes down each question, and answers when told to.
		struct fake_steam_t {
			bool m_logged_on{ true };
			bool m_takes_calls{ true };
			bool m_friends_available{ true };

			std::string                                                    m_log;
			std::vector< sdk::SteamUGCDetails_t >                          m_items;
			std::vector< std::uint64_t >                                   m_subscribed;
			std::vector< std::pair< sdk::CCallbackBase*, std::uint64_t > > m_waiting;
			std::string                                                    m_author;  // empty: not known yet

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

			// like Steam's own, it takes the entry off once its Run is over.
			template < typename answer_t >
			bool answer( answer_t answer, bool broken = false ) {
				for( std::size_t index = 0; index < m_waiting.size( ); ++index ) {
					const auto [ callback, call ] = m_waiting[ index ];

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

		fake_steam_t g_steam;

		// -- Steam's functions --

		// an interface only has to be there.
		template < typename interface_t >
		interface_t* fake_interface( ) {
			static int place;

			return reinterpret_cast< interface_t* >( &place );
		}

		std::uint64_t query_player( sdk::ISteamUGC*, std::uint32_t account, std::int32_t list, std::int32_t,
		                            std::int32_t, std::uint32_t, std::uint32_t app, std::uint32_t page ) {
			return g_steam.query( "player " + std::to_string( account ) + " list " + std::to_string( list ) + " app " +
			                      std::to_string( app ) + " page " + std::to_string( page ) );
		}

		std::uint64_t query_all( sdk::ISteamUGC*, std::int32_t order, std::int32_t, std::uint32_t, std::uint32_t app,
		                         std::uint32_t page ) {
			return g_steam.query( "all by " + std::to_string( order ) + " app " + std::to_string( app ) + " page " +
			                      std::to_string( page ) );
		}

		std::uint64_t query_items( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t count ) {
			std::string what = "items";

			for( std::uint32_t index = 0; index < count; ++index )
				what += " " + std::to_string( items[ index ] );

			return g_steam.query( what );
		}

		bool read_item( sdk::ISteamUGC*, std::uint64_t, std::uint32_t index, sdk::SteamUGCDetails_t* details ) {
			if( index >= g_steam.m_items.size( ) )
				return false;

			*details = g_steam.m_items[ index ];

			return true;
		}

		std::uint32_t read_subscribed( sdk::ISteamUGC*, std::uint64_t* items, std::uint32_t most ) {
			std::copy_n( g_steam.m_subscribed.begin( ), most, items );

			return most;
		}

		bool read_statistic( sdk::ISteamUGC*, std::uint64_t, std::uint32_t, std::int32_t statistic, std::uint64_t* value ) {
			*value = 4200;

			return statistic == sdk::k_EItemStatistic_NumSubscriptions;
		}

		steam_functions_t fake_functions( ) {
			steam_functions_t steam;

			// the interfaces, the player and the authors.
			steam.m_ugc       = &fake_interface< sdk::ISteamUGC >;
			steam.m_user      = &fake_interface< sdk::ISteamUser >;
			steam.m_friends   = []( ) { return g_steam.m_friends_available ? fake_interface< sdk::ISteamFriends >( ) : nullptr; };
			steam.m_logged_on = []( sdk::ISteamUser* ) { return g_steam.m_logged_on; };
			steam.m_steam_id  = []( sdk::ISteamUser* ) -> std::uint64_t { return 0x0110000100000007; };
			steam.m_name      = []( sdk::ISteamFriends*, std::uint64_t ) { return g_steam.m_author.c_str( ); };
			steam.m_ask_name  = []( sdk::ISteamFriends*, std::uint64_t author, bool ) { return g_steam.note( "name " + std::to_string( author ) ); };

			// the lists.
			steam.m_query_player = &query_player;
			steam.m_query_all    = &query_all;
			steam.m_query_items  = &query_items;
			steam.m_read         = &read_item;
			steam.m_require_tag  = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "with " ) + tag ); };
			steam.m_exclude_tag  = []( sdk::ISteamUGC*, std::uint64_t, const char* tag ) { return g_steam.note( std::string( "without " ) + tag ); };
			steam.m_search       = []( sdk::ISteamUGC*, std::uint64_t, const char* text ) { return g_steam.note( std::string( "text " ) + text ); };
			steam.m_trend_days   = []( sdk::ISteamUGC*, std::uint64_t, std::uint32_t days ) { return g_steam.note( "days " + std::to_string( days ) ); };
			steam.m_send         = []( sdk::ISteamUGC*, std::uint64_t ) { return g_steam.call( "send" ); };
			steam.m_read_picture = []( sdk::ISteamUGC*, std::uint64_t, std::uint32_t, char*, std::uint32_t ) {
				return false;
			};
			steam.m_statistic        = &read_statistic;
			steam.m_long_description = []( sdk::ISteamUGC*, std::uint64_t, bool whole ) {
				return g_steam.note( whole ? "whole description" : "short description" );
			};
			steam.m_release = []( sdk::ISteamUGC*, std::uint64_t ) { return --g_steam.m_open_queries >= 0; };

			// the player's own account.
			steam.m_subscribed_count = []( sdk::ISteamUGC* ) {
				return static_cast< std::uint32_t >( g_steam.m_subscribed.size( ) );
			};
			steam.m_subscribed = &read_subscribed;
			steam.m_subscribe  = []( sdk::ISteamUGC*, std::uint64_t item ) {
                return g_steam.call( "subscribe " + std::to_string( item ) );
			};
			steam.m_unsubscribe = []( sdk::ISteamUGC*, std::uint64_t item ) {
				return g_steam.call( "unsubscribe " + std::to_string( item ) );
			};
			steam.m_vote = []( sdk::ISteamUGC*, std::uint64_t item, bool up ) {
				return g_steam.call( ( up ? "up " : "down " ) + std::to_string( item ) );
			};
			steam.m_read_vote = []( sdk::ISteamUGC*, std::uint64_t item ) {
				return g_steam.call( "own vote " + std::to_string( item ) );
			};

			// how the answers come.
			steam.m_wait = []( sdk::CCallbackBase* callback, std::uint64_t call ) {
				g_steam.m_waiting.emplace_back( callback, call );
			};
			steam.m_forget = []( sdk::CCallbackBase* callback, std::uint64_t call ) { g_steam.forget( callback, call ); };

			return steam;
		}

		// -- the page over it --

		// a map for one player: its page's number, and its file's after it.
		sdk::SteamUGCDetails_t make_item( std::uint64_t item ) {
			sdk::SteamUGCDetails_t details{ };
			details.m_nPublishedFileId = item;
			details.m_eResult          = sdk::k_EResultOK;
			details.m_nConsumerAppID   = sdk::portal2_app;
			details.m_hFile            = item + 1000;
			details.m_ulSteamIDOwner   = 5;
			details.m_nFileSize        = 1024;
			copy_text( details.m_rgchTitle, "Map " + std::to_string( item ) );
			copy_text( details.m_rgchTags, "Singleplayer,Puzzle" );

			return details;
		}

		struct rig_t {
			Ui             m_ui;
			Events         m_events;
			game_state_t   m_state{ };
			LocalMaps      m_here;
			SteamLists     m_lists;
			WorkshopScreen m_screen;

			bool start( ) {
				g_steam          = { };
				g_steam.m_author = "Chell";
				g_steam.m_items  = { make_item( 1 ), make_item( 2 ), make_item( 3 ) };

				page_sources_t sources{ };
				sources.m_tick      = member_callback< &SteamLists::tick >;
				sources.m_stop      = member_callback< &SteamLists::stop >;
				sources.m_missing   = member_callback< &SteamLists::missing >;
				sources.m_ask       = member_callback< &SteamLists::ask >;
				sources.m_download  = []( void*, const map_t& ) { return false; };
				sources.m_subscribe = member_callback< &SteamLists::subscribe >;
				sources.m_vote      = member_callback< &SteamLists::vote >;
				sources.m_read_vote = member_callback< &SteamLists::read_vote >;
				sources.m_context   = &m_lists;
				m_screen.use( { &m_events, nullptr, nullptr, &m_ui } );
				return m_screen.install( sources ) && m_lists.connect( m_screen, m_here, fake_functions( ) );
			}

			// opened, with the subscribed maps there and the first one's vote asked for.
			bool open( ) {
				if( !start( ) || !m_screen.open( ) || !g_steam.answer_list( 3 ) )
					return false;

				frame( 1.0f );
				g_steam.log( );

				return m_screen.map_count( ) == 3;
			}

			void frame( float seconds = 0.01f ) {
				m_events.dispatch( frame_event_t{ 0, seconds, &m_state } );
			}
		};

		// each list asks for the right thing, and every question is given back.
		bool test_questions( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t check;
			check( g_steam.log( ) == "player 7 list 6 app 620 page 1;send;" );

			rig.m_screen.show_list( list_t::popular );
			check( g_steam.log( ) == "all by 3 app 620 page 1;days 7;send;" );
			check( g_steam.m_open_queries == 1 && g_steam.m_waiting.size( ) == 1 );

			rig.m_screen.show_list( list_t::newest );
			check( g_steam.log( ) == "all by 1 app 620 page 1;send;" );

			rig.m_screen.search( "relay" );
			rig.frame( 1.0f );
			check( g_steam.log( ) == "all by 11 app 620 page 1;text relay;send;" );

			// closed, nothing is open or waited for.
			rig.m_screen.close( );
			check( g_steam.m_open_queries == 0 && g_steam.m_waiting.empty( ) );

			return check.m_passed;
		}

		// only maps that can be downloaded, with the player's subscriptions marked.
		bool test_items( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			sdk::SteamUGCDetails_t coop = make_item( 4 );
			copy_text( coop.m_rgchTags, "Cooperative" );
			sdk::SteamUGCDetails_t banned     = make_item( 5 );
			banned.m_bBanned                  = true;
			sdk::SteamUGCDetails_t collection = make_item( 6 );
			collection.m_eFileType            = sdk::k_EWorkshopFileTypeCollection;
			sdk::SteamUGCDetails_t no_file    = make_item( 7 );
			no_file.m_hFile                   = sdk::k_UGCHandleInvalid;
			sdk::SteamUGCDetails_t other_game = make_item( 8 );
			other_game.m_nConsumerAppID       = 440;
			sdk::SteamUGCDetails_t deleted    = make_item( 9 );
			deleted.m_eResult                 = 9;

			g_steam.m_items      = { coop, banned, make_item( 1 ), collection, no_file, other_game, deleted, make_item( 2 ) };
			g_steam.m_subscribed = { 2 };
			rig.m_screen.open( );
			g_steam.answer_list( 8 );
			rig.frame( );

			const WorkshopScreen& screen = rig.m_screen;

			return screen.map_count( ) == 3 && screen.map( 0 )->m_coop && !screen.map( 1 )->m_coop &&
			       screen.map( 1 )->m_item == 1 && screen.map( 1 )->m_id == 1001 &&
			       !screen.map( 1 )->m_subscribed && screen.map( 2 )->m_subscribed &&
			       text_is( screen.row( 0 ).m_author, "Chell" ) && g_steam.m_open_queries == 0;
		}

		// a list that came whole is filtered here, and Steam filters its own. Next map stays with as many players.
		bool test_players( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			sdk::SteamUGCDetails_t coop = make_item( 2 );
			copy_text( coop.m_rgchTags, "Cooperative" );
			g_steam.m_items = { make_item( 1 ), coop, make_item( 3 ) };

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;
			screen.open( );
			g_steam.answer_list( 3 );
			rig.frame( );
			check( screen.map_count( ) == 3 && !screen.row( 0 ).m_coop && screen.row( 1 ).m_coop && !screen.card( ).m_coop );

			// the filter goes round and round.
			g_steam.log( );
			screen.key( ui_key::p );
			check( screen.players( ) == players_t::one && screen.map_count( ) == 2 && screen.map( 1 )->m_item == 3 );
			screen.key( ui_key::p );
			check( screen.map_count( ) == 1 && screen.map( 0 )->m_item == 2 && screen.card( ).m_coop );
			check( g_steam.log( ).find( "send" ) == std::string::npos );

			// Steam's lists.
			screen.show_list( list_t::newest );
			check( g_steam.log( ) == "all by 1 app 620 page 1;with Cooperative;send;" );
			screen.show_players( players_t::one );
			check( g_steam.log( ) == "all by 1 app 620 page 1;with Singleplayer;without Cooperative;send;" );
			screen.show_players( players_t::any );
			check( g_steam.log( ) == "all by 1 app 620 page 1;send;" );

			return check.m_passed;
		}

		// the next page is asked for near the end, and not over and over when it fails.
		bool test_pages( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t check;
			g_steam.answer_list( 120 );
			rig.frame( );
			check( g_steam.log( ).find( "page 2" ) != std::string::npos );

			// it fails, and isn't asked for again until the player moves on.
			g_steam.answer_list( 0, sdk::k_EResultFail );
			rig.frame( );
			rig.frame( );
			check( g_steam.log( ).find( "page" ) == std::string::npos && rig.m_screen.map_count( ) == 3 );
			rig.m_screen.key( ui_key::end );
			rig.frame( );
			check( g_steam.log( ).find( "page 2" ) != std::string::npos );

			return check.m_passed;
		}

		// Steam that is away, silent or refuses: the page says so, and Retry asks again.
		bool test_failures( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			screen.open( );
			rig.frame( SteamLists::answer_seconds );
			check( text_is( screen.note( ), "Steam didn't answer." ) && g_steam.m_waiting.empty( ) );

			screen.key( ui_key::r );
			g_steam.answer_list( 0, sdk::k_EResultAccessDenied );
			rig.frame( );
			check( text_is( screen.note( ), "Steam didn't give the list (error 15)." ) );

			screen.key( ui_key::r );
			g_steam.answer_list( 0, sdk::k_EResultRateLimitExceeded );
			rig.frame( );
			check( text_is( screen.note( ), "Steam got too many questions. Try again in a minute." ) );

			// a call that broke.
			screen.key( ui_key::r );
			g_steam.answer( sdk::SteamUGCQueryCompleted_t{ }, true );
			rig.frame( );
			check( text_is( screen.note( ), "Steam can't be reached." ) && g_steam.m_open_queries == 0 );

			// not logged on: nothing is asked.
			screen.close( );
			g_steam.log( );
			g_steam.m_logged_on = false;
			screen.open( );
			screen.show_list( list_t::popular );
			check( g_steam.log( ).empty( ) && text_is( screen.note( ), "Steam can't be reached." ) );

			// a library without one of the functions.
			steam_functions_t old_library = fake_functions( );
			old_library.m_trend_days      = nullptr;
			check( !rig.m_lists.connect( screen, rig.m_here, old_library ) && rig.m_lists.missing( ) );

			return check.m_passed;
		}

		// opening, moving, searching and waiting send no vote and no subscription. a press sends one, one at a time, and
		// shows once Steam did it.
		bool test_presses( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t        check;
			WorkshopScreen& screen = rig.m_screen;

			for( int frame = 0; frame < 1000; ++frame ) {
				screen.key( frame % 2 == 0 ? ui_key::down : ui_key::up );
				screen.search( frame % 3 == 0 ? "map" : "" );
				rig.frame( );
			}

			check( g_steam.log( ).find_first_not_of( "own vote 123;" ) == std::string::npos );
			screen.key( ui_key::home );

			// subscribing.
			screen.key( ui_key::s );
			screen.key( ui_key::s );
			check( g_steam.log( ) == "subscribe 1;" && !screen.card( ).m_subscribed );
			g_steam.answer( sdk::RemoteStorageSubscribePublishedFileResult_t{ sdk::k_EResultOK, 1 } );
			check( screen.card( ).m_subscribed );

			// refused, it stays as it was.
			screen.key( ui_key::s );
			check( g_steam.log( ) == "unsubscribe 1;" );
			g_steam.answer( sdk::RemoteStorageUnsubscribePublishedFileResult_t{ 2, 1 } );
			check( screen.card( ).m_subscribed );

			// voting.
			screen.key( ui_key::t, true );
			check( g_steam.log( ) == "down 1;" && screen.card( ).m_vote == 0 );
			g_steam.answer( sdk::SetUserItemVoteResult_t{ 1, sdk::k_EResultOK, false } );
			check( screen.card( ).m_vote == static_cast< std::int32_t >( vote_t::down ) );

			// one that is never answered doesn't block the next.
			screen.key( ui_key::t );
			rig.frame( SteamLists::answer_seconds );
			g_steam.log( );
			screen.key( ui_key::t );
			check( g_steam.log( ) == "up 1;" );

			return check.m_passed;
		}

		// the vote the player gave before shows, and no vote at all is no fault.
		bool test_own_vote( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t check;
			g_steam.answer( sdk::GetUserItemVoteResult_t{ 1, sdk::k_EResultOK, true, false, false } );
			check( rig.m_screen.card( ).m_vote == static_cast< std::int32_t >( vote_t::up ) );

			rig.m_screen.key( ui_key::down );
			check( rig.m_screen.card( ).m_vote == 0 );
			rig.frame( 1.0f );
			check( g_steam.log( ) == "own vote 2;" );
			g_steam.answer( sdk::GetUserItemVoteResult_t{ 2, 9, false, false, false } );
			check( rig.m_screen.card( ).m_vote == 0 );

			return check.m_passed;
		}

		// a name Steam doesn't have yet is asked for once for each author, and shows when it comes.
		bool test_author_names( ) {
			rig_t rig;
			if( !rig.start( ) )
				return false;

			checks_t check;
			g_steam.m_author = "[unknown]";
			rig.m_screen.open( );
			g_steam.log( );
			g_steam.answer_list( 3 );
			rig.frame( );
			check( g_steam.log( ) == "name 5;" && text_is( rig.m_screen.row( 0 ).m_author, "" ) );

			g_steam.m_author = "Rattmann";
			rig.frame( SteamNames::look_seconds );
			check( text_is( rig.m_screen.row( 2 ).m_author, "Rattmann" ) );

			return check.m_passed;
		}

		// a list moves ahead of local maps, including a name already in line. a slow frame never catches up in a burst.
		bool test_author_order( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			checks_t    check;
			SteamNames& names = rig.m_lists.names( );
			g_steam.m_author.clear( );
			g_steam.log( );
			for( std::uint64_t player : { 1, 2, 3, 4, 5, 6 } )
				names.await( player );

			names.tick( 0.0f );
			check( g_steam.log( ) == "name 1;name 2;" );

			// one already asked for, one waiting and a new author.
			g_steam.m_items[ 0 ].m_ulSteamIDOwner = 2;
			g_steam.m_items[ 1 ].m_ulSteamIDOwner = 6;
			g_steam.m_items[ 2 ].m_ulSteamIDOwner = 7;
			g_steam.answer_list( 3 );
			rig.m_lists.tick( 0.29f );
			check( g_steam.log( ).empty( ) );

			names.tick( 0.02f );
			check( g_steam.log( ) == "name 6;name 7;" );
			names.tick( 2.0f );
			check( g_steam.log( ) == "name 3;name 4;" );

			// Steam can go away between the question and the next batch.
			g_steam.m_friends_available = false;
			names.tick( 0.3f );
			check( g_steam.log( ).empty( ) );
			g_steam.m_friends_available = true;
			names.tick( 0.3f );
			check( g_steam.log( ) == "name 5;" );

			// closing drops both kinds of wait and the delay before the next request.
			names.await( 8 );
			rig.m_screen.close( );
			rig.m_screen.open( );
			g_steam.log( );
			names.await( 5 );
			names.tick( 0.0f );
			check( g_steam.log( ) == "name 5;" );

			return check.m_passed;
		}

		// the last name on a full page can still arrive after the first one's last look.
		bool test_author_timeout( ) {
			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			SteamNames& names = rig.m_lists.names( );
			g_steam.m_author.clear( );
			g_steam.log( );
			for( int player = 1; player <= SteamLists::page_size; ++player )
				names.await( player );

			// ask for two per look. the first pair times out before the last pair is sent.
			for( int first = 1; first <= SteamLists::page_size; first += 2 ) {
				names.tick( SteamNames::look_seconds );
				const std::string expected = "name " + std::to_string( first ) + ";name " + std::to_string( first + 1 ) + ";";
				if( g_steam.log( ) != expected )
					return false;
			}

			// only the first needs asking for again.
			names.await( 1 );
			names.await( SteamLists::page_size );
			names.tick( SteamNames::look_seconds );

			return g_steam.log( ) == "name 1;";
		}

		// the maps on this PC get their names in one question. one that fails isn't asked again until the page is opened
		// again, and a map Steam has nothing of isn't at all.
		bool test_local_names( ) {
			const TempFolder folder{ "workshop_names" };

			for( const char* number : { "1001", "1002", "2003" } ) {
				const std::string path = folder.file( "maps/workshop/" ) + number;
				put_file( path + "/map.bsp", map_text( "{\n\"classname\" \"info_player_start\"\n}\n" ) );
				put_file( path + "/thumb" + ( number + 3 ) + ".jpg", "picture" );
			}

			rig_t rig;
			if( !rig.start( ) || !rig.m_screen.open( ) )
				return false;

			rig.m_here.connect( rig.m_screen, folder.path( ), folder.file( "data" ) );
			rig.m_here.refresh( );

			for( int tries = 0; tries < 5000 && rig.m_here.revision( ) == 0; ++tries ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				rig.m_here.tick( );
			}

			// the list names the first two; the third is asked for by itself.
			checks_t check;
			g_steam.m_items = { make_item( 1 ), make_item( 2 ) };
			g_steam.answer_list( 3 );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).find( "items 3;send;" ) != std::string::npos && rig.m_here.maps( )[ 0 ].m_name == "Map 1" );

			// a failure is left alone until the page is opened again.
			g_steam.answer_list( 0, sdk::k_EResultTimeout );
			rig.m_lists.tick( 0.0f );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).empty( ) && g_steam.m_open_queries == 0 );
			rig.m_lists.stop( );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ) == "items 3;send;" );

			// Steam names it, by its newer file too.
			g_steam.m_items = { make_item( 3 ) };
			g_steam.answer_list( 1 );
			rig.m_lists.tick( 0.0f );
			check( rig.m_here.maps( )[ 2 ].m_name == "Map 3" && rig.m_here.maps( )[ 2 ].m_author == "Chell" );
			rig.m_here.tick( );
			rig.m_lists.tick( 0.0f );
			check( g_steam.log( ).empty( ) && g_steam.m_open_queries == 0 );

			return check.m_passed;
		}

		// two people wrote under every map.
		os::http_response_t answer_comments( void*, const os::http_post_t& post ) {
			const std::string answer = R"({"response":{"comments":[{"steamid":"8","timestamp":1,"text":"nice"},)"
			                           R"({"steamid":"9","timestamp":1,"text":"[b]good[/b]"}],"total_count":2}})";
			post.m_request.m_sink( post.m_request.m_sink_context, answer.data( ), answer.size( ) );

			os::http_response_t response;
			response.m_status = os::http_status_t::ok;

			return response;
		}

		// one question for the marked map: its description and numbers first, then the comments and the names of who wrote
		// them. a library without the two newer functions only gives less.
		bool test_details( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t                 check;
			SteamDetails             details;
			const MapAbout::shown_t& about = rig.m_screen.about( );
			details.set_transport( &answer_comments, nullptr );
			details.connect( rig.m_screen, rig.m_lists, fake_functions( ) );
			rig.m_screen.key( ui_key::down );

			sdk::SteamUGCDetails_t item = make_item( 2 );
			item.m_unVotesUp            = 3;
			item.m_unVotesDown          = 1;
			copy_text( item.m_rgchDescription, "[h1]Hello[/h1]" );
			g_steam.m_items  = { item };
			g_steam.m_author = "[unknown]";

			// the comments take the next batch even with a cold list of authors waiting.
			SteamNames& names = rig.m_lists.names( );
			for( int player = 1; player <= 42; ++player )
				names.await( player );

			names.tick( 0.0f );
			check( g_steam.log( ) == "name 1;name 2;" );

			details.read( 2 );
			check( g_steam.log( ) == "items 2;whole description;send;" && g_steam.m_open_queries == 1 );
			g_steam.answer_list( 1 );
			details.tick( 0.0f );
			check( text_is( about.m_description, "Hello" ) && text_is( about.m_rating, "75%" ) && text_is( about.m_subscribers, "4,200" ) );
			check( g_steam.m_open_queries == 0 );

			for( int tries = 0; tries < 5000 && !about.m_commented; ++tries ) {
				std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
				details.tick( 0.0f );
			}

			names.tick( 0.3f );
			check( g_steam.log( ) == "name 8;name 9;" && about.m_row_count == 2 && text_is( about.m_rows[ 1 ].m_text, "good" ) );
			g_steam.m_author = "Rattmann";
			rig.frame( SteamNames::look_seconds );
			check( text_is( about.m_rows[ 0 ].m_author, "Rattmann" ) );

			// an older library.
			steam_functions_t old_library  = fake_functions( );
			old_library.m_long_description = nullptr;
			old_library.m_statistic        = nullptr;
			check( rig.m_lists.connect( rig.m_screen, rig.m_here, old_library ) );
			details.connect( rig.m_screen, rig.m_lists, old_library );
			rig.m_screen.key( ui_key::down );
			g_steam.m_items = { make_item( 3 ) };
			details.read( 3 );
			g_steam.answer_list( 1 );
			details.tick( 0.0f );
			check( text_is( about.m_votes, "0" ) && text_is( about.m_subscribers, "\xE2\x80\x94" ) );

			return check.m_passed;
		}

		// Steam that is silent, refuses or has nothing: the card says so, and nothing stays open.
		bool test_details_failures( ) {
			rig_t rig;
			if( !rig.open( ) )
				return false;

			checks_t                 check;
			SteamDetails             details;
			const MapAbout::shown_t& about = rig.m_screen.about( );
			details.set_transport( &answer_comments, nullptr );
			details.connect( rig.m_screen, rig.m_lists, fake_functions( ) );

			// silent.
			details.read( 1 );
			details.tick( 1.0f );
			check( about.m_waiting );
			details.tick( SteamLists::answer_seconds );
			check( !about.m_waiting && !about.m_described && g_steam.m_open_queries == 0 );

			// an answer to the question before doesn't come any more.
			rig.m_screen.key( ui_key::down );
			details.read( 1 );
			details.read( 2 );
			check( g_steam.m_open_queries == 1 );

			// refused.
			g_steam.answer_list( 1, 2 );
			details.tick( 0.0f );
			check( !about.m_waiting && !about.m_described && g_steam.m_open_queries == 0 );

			// closing the page.
			details.read( 2 );
			details.stop( );
			check( g_steam.m_open_queries == 0 );

			// a call Steam doesn't take.
			rig.m_screen.key( ui_key::down );
			g_steam.m_takes_calls = false;
			details.read( 3 );
			check( !about.m_waiting && g_steam.m_open_queries == 0 );

			return check.m_passed;
		}

		constexpr test_t tests[]{
		    { "workshop steam local names", test_local_names },
		    { "workshop steam questions", test_questions },
		    { "workshop steam items", test_items },
		    { "workshop steam players", test_players },
		    { "workshop steam pages", test_pages },
		    { "workshop steam failures", test_failures },
		    { "workshop steam presses", test_presses },
		    { "workshop steam own vote", test_own_vote },
		    { "workshop steam author names", test_author_names },
		    { "workshop steam author order", test_author_order },
		    { "workshop steam author timeout", test_author_timeout },
		    { "workshop steam details", test_details },
		    { "workshop steam details failures", test_details_failures },
		};
	}

	const add_tests_t add{ tests };
}
